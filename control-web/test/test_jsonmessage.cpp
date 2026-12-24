// Unit test für jsonmessage.cpp. Bauen+starten im Verzeichnis bluetoothserver (dort liegt protocol.dat):
//   g++ -std=gnu++11 -g -fsanitize=address -DHAVE_EXECINFO -I. ../control-web/test/test_jsonmessage.cpp jsonmessage.cpp fbtctl_message.cpp message_layout.cpp utils.cpp backtrace.cpp Thread.cpp -lpthread -ldl -o test_json && ./test_json
// (das Programm muss im Verzeichnis bluetoothserver liegen, protocol.dat wird relativ zur ausführbaren Datei gesucht)
#include <stdio.h>
#include <string.h>
#include <stdexcept>
#include "jsonmessage.h"
#include "base64.h"
#include "message_layout.h"

static int fails=0;
#define CHECK(c) do { if(!(c)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); fails++; } } while(0)

static bool bad(const std::string &json) {
	try { jsonmessage::fromJson(json); } catch(std::exception &) { return true; } // runtime_error, bei unbekanntem typ out_of_range
	return false;
}
static std::string rt(const std::string &json) { return jsonmessage::toJson(jsonmessage::fromJson(json)); }

int cfg_debug=0;

int main()
{
	CHECK(messageLayouts.load() >= 0);

	// roundtrip
	const char *ok[]={
		"{\"_type\":\"PING\"}",
		"{\"_type\":\"ACC\",\"addr\":3}",
		"{\"_type\":\"DIR\",\"addr\":3,\"dir\":-1}",
		"{\"_type\":\"STATUS_REPLY\",\"info\":[{\"addr\":3,\"speed\":-5,\"functions\":9},{\"addr\":4,\"speed\":0,\"functions\":0}]}",
		"{\"_type\":\"STATUS_REPLY\",\"info\":[]}",
		"{\"_type\":\"HELO\",\"protohash\":60178,\"name\":\"a\\\"b\\\\c\\n\\u00e4\\u20ac\\ud83d\\ude00\",\"version\":\"1\"}",
		"{\"_type\":\"GETIMAGE_REPLY\",\"img\":\"AAECAw==\"}",
	};
	for(size_t i=0; i < sizeof(ok)/sizeof(*ok); i++) {
		std::string out=rt(ok[i]);
		// whitespace/escapes können abweichen -> nochmal durch: stabil
		CHECK(rt(out) == out);
		if(strstr(ok[i], "u00e4") == NULL) CHECK(out == ok[i]);
	}
	// reihenfolge der felder egal, whitespace ok
	CHECK(rt(" { \"addr\" : 3 , \"_type\" : \"ACC\" } ") == "{\"_type\":\"ACC\",\"addr\":3}");
	// BTPUSH hat in protocol.dat ein Layout-Feld "type" (int): kollidiert nicht mehr, der Nachrichtentyp heisst "_type"
	{
		FBTCtlMessage m=jsonmessage::fromJson("{\"_type\":\"BTPUSH\",\"addr\":\"127.0.0.1\",\"type\":0}");
		CHECK(m.isType("BTPUSH"));
		CHECK(m["type"].getIntVal() == 0);
		CHECK(rt("{\"_type\":\"BTPUSH\",\"addr\":\"x\",\"type\":2}") == "{\"_type\":\"BTPUSH\",\"addr\":\"x\",\"type\":2}");
		CHECK(m["addr"].getStringVal() == "127.0.0.1");
	}

	// doppelte keys -> fehler
	CHECK(bad("{\"_type\":\"ACC\",\"addr\":1,\"addr\":3}"));

	// base64: strikt
	std::string raw;
	CHECK(base64Decode("AAECAw==", raw) && raw == std::string("\0\1\2\3", 4));
	CHECK(base64Decode("", raw) && raw.empty());
	CHECK(!base64Decode("AAECAw=", raw) && !base64Decode("AA=A", raw) && !base64Decode("AA ECAw==", raw) && !base64Decode("A===", raw) && !base64Decode("AAECAw=x", raw));

	// fehler
	const char *errs[]={
		"", "kein json", "[]", "{}", "{\"_type\":1}", "{\"_type\":\"NOPE\"}", "{\"_type\":\"(STRUCT)\"}", "{\"_type\":\"\"}",
		"{\"_type\":\"ACC\"}", "{\"_type\":\"ACC\",\"addr\":\"3\"}", "{\"_type\":\"ACC\",\"addr\":3.5}", "{\"_type\":\"ACC\",\"addr\":1e3}",
		"{\"_type\":\"ACC\",\"addr\":2147483648}", "{\"_type\":\"ACC\",\"addr\":3,\"extra\":1}",
		"{\"_type\":\"ACC\",\"addr\":3} x",
		"{\"_type\":\"STATUS_REPLY\",\"info\":{}}", "{\"_type\":\"STATUS_REPLY\",\"info\":[1]}",
		"{\"_type\":\"STATUS_REPLY\",\"info\":[{\"addr\":3}]}",
		"{\"_type\":\"GETIMAGE_REPLY\",\"img\":\"***\"}",
		"{\"_type\":\"HELO\",\"protohash\":1,\"name\":\"\\ud800\",\"version\":\"1\"}",
		"{\"_type\":\"ACC\",\"addr\":[[[[[[[[[[[[1]]]]]]]]]]]]}",
	};
	for(size_t i=0; i < sizeof(errs)/sizeof(*errs); i++) { if(!bad(errs[i])) { printf("not rejected: %s\n", errs[i]); fails++; } }
	// array zu groß
	std::string big="{\"_type\":\"STATUS_REPLY\",\"info\":[";
	for(int i=0; i < 300; i++) big+=std::string(i ? "," : "") + "{\"addr\":1,\"speed\":1,\"functions\":1}";
	CHECK(bad(big+"]}"));

	// unbekannte typen: exception (die layouts sind read-only, es wird nichts angelegt)
	{
		bool thrown=false;
		try { messageTypeID("NOPE_NOT_A_MESSAGE"); } catch(std::exception &) { thrown=true; }
		CHECK(thrown);
		CHECK(bad("{\"_type\":\"NOPE_NOT_A_MESSAGE\"}"));
	}

	// server -> browser: utf-8 (umlaute) kommen unverändert durch (ungültiges utf-8 wird nicht geprüft)
	{
		FBTCtlMessage helo(messageTypeID("HELO"));
		helo["protohash"]=1; helo["version"]="1";
		helo["name"]="R\xc3\xbc" "cklicht"; // utf-8 ok
		CHECK(jsonmessage::toJson(helo) == "{\"_type\":\"HELO\",\"protohash\":1,\"name\":\"R\xc3\xbc" "cklicht\",\"version\":\"1\"}");
	}

	printf(fails ? "%d FAILED\n" : "ALLES OK\n", fails);
	return fails != 0;
}
