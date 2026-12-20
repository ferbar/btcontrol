/*
 *  This file is part of btcontrol
 *
 *  FBTCtlMessage <-> JSON, siehe jsonmessage.h
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <limits.h>
#include <stdexcept>
#include <vector>

#include "jsonmessage.h"
#include "message_layout.h"
#include "base64.h"
#include "utils.h"

#define TAG "jsonmessage"


namespace jsonmessage {

// protokoll: array hat 1 byte als anzahl
#define MAX_ARRAY_ITEMS 255
// protokoll: string hat 2 byte länge
#define MAX_STRING_LEN 0xffff

namespace {

[[noreturn]] void fail(const std::string &msg)
{
	throw std::runtime_error(msg);
}

// ------------------------------------------------------------------------------------------------
// utf-8
// ------------------------------------------------------------------------------------------------
void appendUtf8(std::string &out, uint32_t cp)
{
	if(cp < 0x80) {
		out+=(char) cp;
	} else if(cp < 0x800) {
		out+=(char)(0xC0 | (cp >> 6));
		out+=(char)(0x80 | (cp & 0x3F));
	} else if(cp < 0x10000) {
		out+=(char)(0xE0 | (cp >> 12));
		out+=(char)(0x80 | ((cp >> 6) & 0x3F));
		out+=(char)(0x80 | (cp & 0x3F));
	} else {
		out+=(char)(0xF0 | (cp >> 18));
		out+=(char)(0x80 | ((cp >> 12) & 0x3F));
		out+=(char)(0x80 | ((cp >> 6) & 0x3F));
		out+=(char)(0x80 | (cp & 0x3F));
	}
}


// ------------------------------------------------------------------------------------------------
// utf-8
// ------------------------------------------------------------------------------------------------
// ------------------------------------------------------------------------------------------------
// json parser (nur soviel wie wir brauchen: kein float, keine exponenten die Sinn machen, ...)
// ------------------------------------------------------------------------------------------------
struct JsonValue {
	enum Type { Null, Bool, Number, String, Array, Object };
	Type type;
	bool isInt;        // Number: ganzzahl (max 15 zeichen)
	long ival;    // Number
	std::string str;   // String
	std::vector<JsonValue> items; // Array + Object (die werte)
	std::vector<std::string> keys; // Object: keys[i] gehört zu items[i]

	JsonValue() : type(Null), isInt(false), ival(0) {}

	const JsonValue *find(const std::string &key) const {
		for(size_t i=0; i < keys.size(); i++)
			if(keys[i] == key) return &items[i];
		return NULL;
	}
};

const char *typeName(JsonValue::Type t)
{
	switch(t) {
		case JsonValue::Null: return "null";
		case JsonValue::Bool: return "boolean";
		case JsonValue::Number: return "number";
		case JsonValue::String: return "string";
		case JsonValue::Array: return "array";
		case JsonValue::Object: return "object";
	}
	return "?";
}

class JsonParser {
public:
	JsonParser(const std::string &s) : s(s), pos(0) {}

	JsonValue parse() {
		this->skipWs();
		JsonValue v=this->parseValue(0);
		this->skipWs();
		if(this->pos != this->s.size()) this->error("unexpected data after json value");
		return v;
	}

private:
	// message -> array -> object = 3, ein bisschen luft
	static const int MAX_DEPTH=8;
	static const size_t MAX_ITEMS=256;

	const std::string &s;
	size_t pos;

	void error(const std::string &msg) {
		fail("invalid json: " + msg + " at position " + std::to_string(this->pos));
	}
	bool atEnd() { return this->pos >= this->s.size(); }
	char peek() { return this->atEnd() ? '\0' : this->s[this->pos]; }
	void skipWs() {
		while(!this->atEnd()) {
			char c=this->s[this->pos];
			if(c == ' ' || c == '\t' || c == '\n' || c == '\r') this->pos++; else break;
		}
	}
	void expect(char c) {
		if(this->peek() != c || this->atEnd()) this->error(std::string("expected '") + c + "'");
		this->pos++;
	}

	JsonValue parseValue(int depth) {
		if(depth > MAX_DEPTH) this->error("nesting too deep");
		if(this->atEnd()) this->error("unexpected end");
		char c=this->s[this->pos];
		JsonValue v;
		if(c == '{') {
			v.type=JsonValue::Object;
			this->pos++;
			this->skipWs();
			if(this->peek() == '}') { this->pos++; return v; }
			for(;;) {
				this->skipWs();
				if(this->peek() != '"') this->error("object key (string) expected");
				std::string key=this->parseString();
				for(size_t i=0; i < v.keys.size(); i++)
					if(v.keys[i] == key) this->error("duplicate key \"" + key + "\"");
				this->skipWs();
				this->expect(':');
				this->skipWs();
				JsonValue item=this->parseValue(depth+1);
				if(v.items.size() >= MAX_ITEMS) this->error("too many object members");
				v.keys.push_back(key);
				v.items.push_back(item);
				this->skipWs();
				if(this->peek() == ',') { this->pos++; continue; }
				this->expect('}');
				break;
			}
		} else if(c == '[') {
			v.type=JsonValue::Array;
			this->pos++;
			this->skipWs();
			if(this->peek() == ']') { this->pos++; return v; }
			for(;;) {
				this->skipWs();
				JsonValue item=this->parseValue(depth+1);
				if(v.items.size() >= MAX_ITEMS) this->error("too many array items");
				v.items.push_back(item);
				this->skipWs();
				if(this->peek() == ',') { this->pos++; continue; }
				this->expect(']');
				break;
			}
		} else if(c == '"') {
			v.type=JsonValue::String;
			v.str=this->parseString();
		} else if(c == '-' || (c >= '0' && c <= '9')) {
			this->parseNumber(v);
		} else if(this->s.compare(this->pos, 4, "true") == 0) {
			v.type=JsonValue::Bool; this->pos+=4;
		} else if(this->s.compare(this->pos, 5, "false") == 0) {
			v.type=JsonValue::Bool; this->pos+=5;
		} else if(this->s.compare(this->pos, 4, "null") == 0) {
			v.type=JsonValue::Null; this->pos+=4;
		} else {
			this->error("unexpected character");
		}
		return v;
	}

	void parseNumber(JsonValue &v) {
		v.type=JsonValue::Number;
		size_t start=this->pos;
		bool isInt=true;
		if(this->peek() == '-') this->pos++;
		if(this->peek() == '0') {
			this->pos++;
		} else if(this->peek() >= '1' && this->peek() <= '9') {
			while(this->peek() >= '0' && this->peek() <= '9') this->pos++;
		} else {
			this->error("invalid number");
		}
		if(this->peek() == '.') {
			isInt=false;
			this->pos++;
			if(!(this->peek() >= '0' && this->peek() <= '9')) this->error("invalid number");
			while(this->peek() >= '0' && this->peek() <= '9') this->pos++;
		}
		if(this->peek() == 'e' || this->peek() == 'E') {
			isInt=false;
			this->pos++;
			if(this->peek() == '+' || this->peek() == '-') this->pos++;
			if(!(this->peek() >= '0' && this->peek() <= '9')) this->error("invalid number");
			while(this->peek() >= '0' && this->peek() <= '9') this->pos++;
		}
		std::string tok=this->s.substr(start, this->pos - start);
		if(isInt && tok.size() <= 15) {
			v.isInt=true;
			v.ival=strtol(tok.c_str(), NULL, 10);
		}
	}

	unsigned parseHex4() {
		if(this->pos + 4 > this->s.size()) this->error("invalid \\u escape");
		unsigned v=0;
		for(int i=0; i < 4; i++) {
			char c=this->s[this->pos++];
			v<<=4;
			if(c >= '0' && c <= '9') v|=c-'0';
			else if(c >= 'a' && c <= 'f') v|=c-'a'+10;
			else if(c >= 'A' && c <= 'F') v|=c-'A'+10;
			else this->error("invalid \\u escape");
		}
		return v;
	}

	std::string parseString() {
		this->expect('"');
		std::string out;
		for(;;) {
			if(this->atEnd()) this->error("unterminated string");
			unsigned char c=this->s[this->pos++];
			if(c == '"') break;
			if(c < 0x20) { this->pos--; this->error("control character in string"); }
			if(c != '\\') { out+=(char) c; continue; }
			if(this->atEnd()) this->error("unterminated string");
			char e=this->s[this->pos++];
			switch(e) {
				case '"': out+='"'; break;
				case '\\': out+='\\'; break;
				case '/': out+='/'; break;
				case 'b': out+='\b'; break;
				case 'f': out+='\f'; break;
				case 'n': out+='\n'; break;
				case 'r': out+='\r'; break;
				case 't': out+='\t'; break;
				case 'u': {
					uint32_t cp=this->parseHex4();
					if(cp >= 0xD800 && cp <= 0xDBFF) { // high surrogate -> es muss ein low surrogate folgen
						if(this->s.compare(this->pos, 2, "\\u") != 0) this->error("lone surrogate");
						this->pos+=2;
						uint32_t lo=this->parseHex4();
						if(lo < 0xDC00 || lo > 0xDFFF) this->error("invalid surrogate pair");
						cp=0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
					} else if(cp >= 0xDC00 && cp <= 0xDFFF) {
						this->error("lone surrogate");
					}
					appendUtf8(out, cp);
					break; }
				default:
					this->pos--;
					this->error("invalid escape");
			}
		}
		return out;
	}
};


// ------------------------------------------------------------------------------------------------
// FBTCtlMessage -> json
// ------------------------------------------------------------------------------------------------
// ------------------------------------------------------------------------------------------------
// FBTCtlMessage -> json
// ------------------------------------------------------------------------------------------------
void appendQuoted(std::string &out, const std::string &s)
{
	static const char *hex="0123456789abcdef";
	out+='"';
	for(size_t i=0; i < s.size(); i++) {
		unsigned char c=s[i];
		switch(c) {
			case '"': out+="\\\""; break;
			case '\\': out+="\\\\"; break;
			case '\n': out+="\\n"; break;
			case '\r': out+="\\r"; break;
			case '\t': out+="\\t"; break;
			case '\b': out+="\\b"; break;
			case '\f': out+="\\f"; break;
			default:
				if(c < 0x20) {
					out+="\\u00";
					out+=hex[c >> 4];
					out+=hex[c & 15];
				} else {
					out+=(char) c;
				}
		}
	}
	out+='"';
}

/**
 * schreibt die felder von layout (message oder array-element) als "name":wert,...
 * msg ist ein struct (message oder array element)
 */
void appendFields(std::string &out, const FBTCtlMessage &msg, const std::vector<MessageLayout> &children,
	const std::string &messageName, const std::string &path, bool &first)
{
	for(std::vector<MessageLayout>::const_iterator it=children.begin(); it != children.end(); ++it) {
		const FBTCtlMessage &value=msg[it->name];
		if(value.getType() != it->type) {
			// UNDEF = nie gesetzt
			fail(path + "." + it->name + ": " + (value.getType() == MessageLayout::UNDEF ? "field not set" : "invalid type"));
		}
		if(!first) out+=',';
		first=false;
		appendQuoted(out, it->name);
		out+=':';
		switch(it->type) {
			case MessageLayout::INT:
				out+=std::to_string(value.getIntVal());
				break;
			case MessageLayout::STRING: {
				std::string s=value.getStringVal();
				if(s.size() > MAX_STRING_LEN) fail(path + "." + it->name + ": string too big");
				if(isBinaryField(messageName, it->name)) {
					out+='"';
					out+=base64Encode(s.data(), s.size());
					out+='"';
				} else {
					appendQuoted(out, s);
				}
				break; }
			case MessageLayout::ARRAY: {
				int n=value.getArraySize();
				if(n > MAX_ARRAY_ITEMS) fail(path + "." + it->name + ": array too big");
				out+='[';
				for(int i=0; i < n; i++) {
					if(i) out+=',';
					out+='{';
					bool firstEl=true;
					appendFields(out, value[i], it->childLayouts, messageName,
						path + "." + it->name + "[" + std::to_string(i) + "]", firstEl);
					out+='}';
				}
				out+=']';
				break; }
			default:
				fail(path + "." + it->name + ": unsupported layout type");
		}
	}
}


// ------------------------------------------------------------------------------------------------
// json -> FBTCtlMessage
// ------------------------------------------------------------------------------------------------
void fillStruct(FBTCtlMessage &dst, const std::vector<MessageLayout> &children, const JsonValue &obj,
	const std::string &messageName, const std::string &path, bool topLevel)
{
	if(obj.type != JsonValue::Object) fail(path + ": object expected, got " + typeName(obj.type));
	// unbekannte felder werden ignoriert (neuerer client / aelterer server), aber immer geloggt. fehlende felder sind weiter ein fehler (siehe unten)
	for(size_t i=0; i < obj.keys.size(); i++) {
		if(topLevel && obj.keys[i] == "_type") continue;
		bool known=false;
		for(std::vector<MessageLayout>::const_iterator it=children.begin(); it != children.end(); ++it)
			if(it->name == obj.keys[i]) { known=true; break; }
		if(!known) NOTICEF("ignoring unknown field %s.%s", path.c_str(), obj.keys[i].c_str());
	}
	for(std::vector<MessageLayout>::const_iterator it=children.begin(); it != children.end(); ++it) {
		const std::string fpath=path + "." + it->name;
		const JsonValue *v=obj.find(it->name);
		if(!v) fail(fpath + ": field missing");
		switch(it->type) {
			case MessageLayout::INT:
				if(v->type != JsonValue::Number) fail(fpath + ": number expected, got " + typeName(v->type));
				if(!v->isInt || v->ival < INT_MIN || v->ival > INT_MAX) fail(fpath + ": not a 32 bit integer");
				dst[it->name]=FBTCtlMessage((int) v->ival);
				break;
			case MessageLayout::STRING: {
				if(v->type != JsonValue::String) fail(fpath + ": string expected, got " + typeName(v->type));
				std::string s=v->str;
				if(isBinaryField(messageName, it->name)) {
					std::string raw;
					if(!base64Decode(v->str, raw)) fail(fpath + ": invalid base64");
					s=raw;
				}
				if(s.size() > MAX_STRING_LEN) fail(fpath + ": string too long");
				dst[it->name]=FBTCtlMessage(s);
				break; }
			case MessageLayout::ARRAY: {
				if(v->type != JsonValue::Array) fail(fpath + ": array expected, got " + typeName(v->type));
				if(v->items.size() > MAX_ARRAY_ITEMS) fail(fpath + ": array too long");
				FBTCtlMessage array(MessageLayout::ARRAY);
				for(size_t i=0; i < v->items.size(); i++) {
					FBTCtlMessage element(MessageLayout::STRUCT);
					fillStruct(element, it->childLayouts, v->items[i], messageName, fpath + "[" + std::to_string(i) + "]", false);
					array[(int) i]=std::move(element);
				}
				dst[it->name]=std::move(array);
				break; }
			default:
				fail(fpath + ": unsupported layout type");
		}
	}
}

} // namespace

// ------------------------------------------------------------------------------------------------
// public
// ------------------------------------------------------------------------------------------------
bool isBinaryField(const std::string &messageName, const std::string &fieldName)
{
	return messageName == "GETIMAGE_REPLY" && fieldName == "img";
}

std::string toJson(const FBTCtlMessage &msg)
{
	std::string name;
	const MessageLayout &layout=getMessageLayout(msg.getType(), &name);
	std::string out="{\"_type\":";
	appendQuoted(out, name);
	bool first=false; // "_type" steht schon drin
	appendFields(out, msg, layout.childLayouts, name, name, first);
	out+='}';
	return out;
}

FBTCtlMessage fromJson(const std::string &json)
{
	JsonParser parser(json);
	JsonValue root=parser.parse();
	if(root.type != JsonValue::Object) fail(std::string("message must be a json object, got ") + typeName(root.type));
	const JsonValue *type=root.find("_type");
	if(!type || type->type != JsonValue::String) fail("field \"_type\" (string) missing");

	const MessageLayout &layout=getMessageLayoutByName(type->str);
	FBTCtlMessage msg(layout.type);
	fillStruct(msg, layout.childLayouts, root, type->str, type->str, true);
	return msg;
}

} // namespace jsonmessage
