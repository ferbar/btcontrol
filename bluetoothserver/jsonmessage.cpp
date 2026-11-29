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

#include <boost/json.hpp>
#include <boost/json/src.hpp> // header-only: kein -lboost_json nötig (nur in dieser einen .cpp!)
#include "jsonmessage.h"
#include "message_layout.h"
#include "base64.h"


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
// ------------------------------------------------------------------------------------------------
// json parser (nur soviel wie wir brauchen: kein float, keine exponenten die Sinn machen, ...)
// ------------------------------------------------------------------------------------------------
struct JsonValue {
	enum Type { Null, Bool, Number, String, Array, Object };
	Type type;
	bool isInt;        // Number: ganzzahl (max 15 zeichen)
	long long ival;    // Number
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

// boost::json parst, wir kopieren in unseren (einfachen) JsonValue baum und prüfen dabei die Grenzen
class JsonParser {
public:
	JsonParser(const std::string &s) : s(s) {}

	JsonValue parse() {
		boost::json::parse_options opt;
		opt.max_depth=MAX_DEPTH;
		boost::json::error_code ec;
		boost::json::value jv=boost::json::parse(boost::json::string_view(this->s.data(), this->s.size()), ec, boost::json::storage_ptr(), opt);
		if(ec) fail("invalid json: " + ec.message());
		JsonValue v;
		this->convert(jv, v, 0);
		return v;
	}

private:
	// message -> array -> object = 3, ein bisschen luft
	static const int MAX_DEPTH=8;
	static const size_t MAX_ITEMS=256;

	const std::string &s;

	void convert(const boost::json::value &jv, JsonValue &v, int depth) {
		if(depth > MAX_DEPTH) fail("invalid json: nested too deep");
		switch(jv.kind()) {
			case boost::json::kind::null:
				v.type=JsonValue::Null;
				break;
			case boost::json::kind::bool_:
				v.type=JsonValue::Bool;
				break;
			case boost::json::kind::int64:
				v.type=JsonValue::Number;
				v.isInt=true;
				v.ival=jv.get_int64();
				break;
			case boost::json::kind::uint64: // > INT64_MAX
			case boost::json::kind::double_:
				v.type=JsonValue::Number; // isInt=false: kein 32 bit integer
				break;
			case boost::json::kind::string:
				v.type=JsonValue::String;
				v.str.assign(jv.get_string().data(), jv.get_string().size());
				break;
			case boost::json::kind::array: {
				const boost::json::array &arr=jv.get_array();
				if(arr.size() > MAX_ITEMS) fail("invalid json: too many array items");
				v.type=JsonValue::Array;
				v.items.resize(arr.size());
				for(size_t i=0; i < arr.size(); i++) this->convert(arr[i], v.items[i], depth+1);
				break;
			}
			case boost::json::kind::object: {
				const boost::json::object &obj=jv.get_object();
				if(obj.size() > MAX_ITEMS) fail("invalid json: too many object members");
				v.type=JsonValue::Object;
				v.items.resize(obj.size());
				size_t i=0;
				for(boost::json::object::const_iterator it=obj.begin(); it != obj.end(); ++it, i++) {
					v.keys.push_back(std::string(it->key().data(), it->key().size()));
					this->convert(it->value(), v.items[i], depth+1);
				}
				break;
			}
		}
	}
};

// ------------------------------------------------------------------------------------------------
// FBTCtlMessage -> json
// ------------------------------------------------------------------------------------------------
/**
 * füllt obj mit den feldern von layout (message oder array-element), msg ist ein struct (message oder array element)
 */
void fillObject(boost::json::object &obj, FBTCtlMessage &msg, const std::vector<MessageLayout> &children,
	const std::string &messageName, const std::string &path)
{
	for(std::vector<MessageLayout>::const_iterator it=children.begin(); it != children.end(); ++it) {
		FBTCtlMessage &value=msg[it->name];
		if(value.getType() != it->type) {
			// UNDEF = nie gesetzt
			fail(path + "." + it->name + ": " + (value.getType() == MessageLayout::UNDEF ? "field not set" : "invalid type"));
		}
		switch(it->type) {
			case MessageLayout::INT:
				obj[it->name]=(int) value.getIntVal();
				break;
			case MessageLayout::STRING: {
				std::string s=value.getStringVal();
				if(s.size() > MAX_STRING_LEN) fail(path + "." + it->name + ": string too big");
				if(isBinaryField(messageName, it->name)) {
					obj[it->name]=base64Encode(s.data(), s.size());
				} else {
					// boost::json::serialize prüft kein utf-8, der browser schließt aber bei ungültigem utf-8 still die verbindung
					obj[it->name]=s;
				}
				break; }
			case MessageLayout::ARRAY: {
				int n=value.getArraySize();
				if(n > MAX_ARRAY_ITEMS) fail(path + "." + it->name + ": array too big");
				boost::json::array arr;
				for(int i=0; i < n; i++) {
					boost::json::object el;
					fillObject(el, value[i], it->childLayouts, messageName,
						path + "." + it->name + "[" + std::to_string(i) + "]");
					arr.push_back(std::move(el));
				}
				obj[it->name]=std::move(arr);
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
	// unbekannte felder -> fehler (tippfehler sofort sichtbar)
	for(size_t i=0; i < obj.keys.size(); i++) {
		if(topLevel && obj.keys[i] == "type") continue;
		bool known=false;
		for(std::vector<MessageLayout>::const_iterator it=children.begin(); it != children.end(); ++it)
			if(it->name == obj.keys[i]) { known=true; break; }
		if(!known) fail(path + ": unknown field \"" + obj.keys[i] + "\"");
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
					array[(int) i]=element;
				}
				dst[it->name]=array;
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
	FBTCtlMessage m=msg; // die getter sind nicht const, kopie teilt sich die daten
	std::string name;
	const MessageLayout &layout=getMessageLayout(m.getType(), &name);
	boost::json::object obj;
	obj["type"]=name;
	fillObject(obj, m, layout.childLayouts, name, name);
	return boost::json::serialize(obj);
}

FBTCtlMessage fromJson(const std::string &json)
{
	JsonParser parser(json);
	JsonValue root=parser.parse();
	if(root.type != JsonValue::Object) fail(std::string("message must be a json object, got ") + typeName(root.type));
	const JsonValue *type=root.find("type");
	if(!type || type->type != JsonValue::String) fail("field \"type\" (string) missing");

	const MessageLayout &layout=getMessageLayoutByName(type->str);
	FBTCtlMessage msg(layout.type);
	fillStruct(msg, layout.childLayouts, root, type->str, type->str, true);
	return msg;
}

} // namespace jsonmessage
