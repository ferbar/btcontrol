// Unit test für jsonmessage.cpp. Bauen+starten im Verzeichnis bluetoothserver (dort liegt protocol.dat):
//   g++ -std=gnu++11 -DHAVE_EXECINFO -I. ../control-web/test/test_jsonmessage.cpp jsonmessage.cpp fbtctl_message.cpp message_layout.cpp utils.cpp Thread.cpp -lpthread -o /tmp/test_json && /tmp/test_json
#include <stdio.h>
#include <string.h>
#include <stdexcept>
#include "jsonmessage.h"
#include "base64.h"
#include "message_layout.h"

static int fails=0;
#define CHECK(c) do { if(!(c)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); fails++; } } while(0)

static bool bad(const std::string &json) {
	try { jsonmessage::fromJson(json); } catch(std::runtime_error &) { return true; }
	return false;
}
static std::string rt(const std::string &json) { return jsonmessage::toJson(jsonmessage::fromJson(json)); }

int cfg_debug=0;

int main()
{
	CHECK(messageLayouts.load() >= 0);
	size_t n=messageLayouts.size();

	// roundtrip
	const char *ok[]={
		"{\"type\":\"PING\"}",
		"{\"type\":\"ACC\",\"addr\":3}",
		"{\"type\":\"DIR\",\"addr\":3,\"dir\":-1}",
		"{\"type\":\"STATUS_REPLY\",\"info\":[{\"addr\":3,\"speed\":-5,\"functions\":9},{\"addr\":4,\"speed\":0,\"functions\":0}]}",
		"{\"type\":\"STATUS_REPLY\",\"info\":[]}",
		"{\"type\":\"HELO\",\"protohash\":60178,\"name\":\"a\\\"b\\\\c\\n\\u00e4\\u20ac\\ud83d\\ude00\",\"version\":\"1\"}",
		"{\"type\":\"GETIMAGE_REPLY\",\"img\":\"AAECAw==\"}",
	};
	for(size_t i=0; i < sizeof(ok)/sizeof(*ok); i++) {
		std::string out=rt(ok[i]);
		// whitespace/escapes können abweichen -> nochmal durch: stabil
		CHECK(rt(out) == out);
		if(strstr(ok[i], "u00e4") == NULL) CHECK(out == ok[i]);
	}
	// reihenfolge der felder egal, whitespace ok
	CHECK(rt(" { \"addr\" : 3 , \"type\" : \"ACC\" } ") == "{\"type\":\"ACC\",\"addr\":3}");

	// doppelte keys: boost::json nimmt den letzten
	CHECK(rt("{\"type\":\"ACC\",\"addr\":1,\"addr\":3}") == "{\"type\":\"ACC\",\"addr\":3}");

	// base64: strikt
	std::string raw;
	CHECK(base64Decode("AAECAw==", raw) && raw == std::string("\0\1\2\3", 4));
	CHECK(base64Decode("", raw) && raw.empty());
	CHECK(!base64Decode("AAECAw=", raw) && !base64Decode("AA=A", raw) && !base64Decode("AA ECAw==", raw) && !base64Decode("A===", raw) && !base64Decode("AAECAw=x", raw));

	// fehler
	const char *errs[]={
		"", "kein json", "[]", "{}", "{\"type\":1}", "{\"type\":\"NOPE\"}", "{\"type\":\"(STRUCT)\"}", "{\"type\":\"\"}",
		"{\"type\":\"ACC\"}", "{\"type\":\"ACC\",\"addr\":\"3\"}", "{\"type\":\"ACC\",\"addr\":3.5}", "{\"type\":\"ACC\",\"addr\":1e3}",
		"{\"type\":\"ACC\",\"addr\":2147483648}", "{\"type\":\"ACC\",\"addr\":3,\"extra\":1}",
		"{\"type\":\"ACC\",\"addr\":3} x",
		"{\"type\":\"STATUS_REPLY\",\"info\":{}}", "{\"type\":\"STATUS_REPLY\",\"info\":[1]}",
		"{\"type\":\"STATUS_REPLY\",\"info\":[{\"addr\":3}]}",
		"{\"type\":\"GETIMAGE_REPLY\",\"img\":\"***\"}",
		"{\"type\":\"HELO\",\"protohash\":1,\"name\":\"\\ud800\",\"version\":\"1\"}",
		"{\"type\":\"ACC\",\"addr\":[[[[[[[[[[[[1]]]]]]]]]]]]}",
	};
	for(size_t i=0; i < sizeof(errs)/sizeof(*errs); i++) { if(!bad(errs[i])) { printf("not rejected: %s\n", errs[i]); fails++; } }
	// array zu groß
	std::string big="{\"type\":\"STATUS_REPLY\",\"info\":[";
	for(int i=0; i < 300; i++) big+=std::string(i ? "," : "") + "{\"addr\":1,\"speed\":1,\"functions\":1}";
	CHECK(bad(big+"]}"));

	// unbekannte typen dürfen die globale map nicht vergrößern
	CHECK(messageLayouts.size() == n);

	// utf-8
	CHECK(jsonmessage::isValidUtf8("\xc3\xa4"));
	CHECK(!jsonmessage::isValidUtf8("\xe4"));

	// server -> browser: ungültiges utf-8 (z.b. latin-1 in der lokdef.csv) -> Fehler statt kaputtem json
	{
		FBTCtlMessage helo(messageTypeID("HELO"));
		helo["protohash"]=1; helo["version"]="1";
		helo["name"]="R\xc3\xbc" "cklicht"; // utf-8 ok
		CHECK(jsonmessage::toJson(helo) == "{\"type\":\"HELO\",\"protohash\":1,\"name\":\"R\xc3\xbc" "cklicht\",\"version\":\"1\"}");
		helo["name"]="R\xfc" "cklicht"; // latin-1
		bool thrown=false;
		try { jsonmessage::toJson(helo); } catch(std::runtime_error &e) { thrown=strstr(e.what(), "utf-8") != NULL; }
		CHECK(thrown);
	}

	printf(fails ? "%d FAILED\n" : "ALLES OK\n", fails);
	return fails != 0;
}
