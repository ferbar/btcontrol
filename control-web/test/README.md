# Tests für control-web

Alle Tests brauchen Node >= 22 (globales `WebSocket`), die Browser-Tests zusätzlich Playwright
(`NODE_PATH=$(npm root -g)`, Chromium).

## Unit-Test JSON <-> FBTCtlMessage (ohne Server)

    cd bluetoothserver
    g++ -std=gnu++11 -g -fsanitize=address -DHAVE_EXECINFO -I. ../control-web/test/test_jsonmessage.cpp \
        jsonmessage.cpp fbtctl_message.cpp message_layout.cpp utils.cpp Thread.cpp -lpthread -o /tmp/test_json && /tmp/test_json

Ausgabe: `ALLES OK`

## Integrationstests (laufender btserver)

Vorbereitung (Verzeichnis zum Beispiel `/tmp/run`, mit `conf/`, `img/` und `protocol.dat` aus `bluetoothserver/`,
`conf/lokdef.csv` = `lokdef.csv.sample`, das hat 21 Loks):

    python3 control-web/test/fake_srcp.py &                 # SRCP-Mock, Port 4303
    (cd control-web && python3 -m http.server 8080) &       # nur für die Browser-Tests
    cd /tmp/run && ./btserver -s localhost:4303 &           # WebSocket auf 3031

| Test | prüft |
|---|---|
| `node test_btserver.mjs` | Protokoll über WebSocket (HELO, GETLOCOS, ACC, STOP, DIR, ungültige Nachrichten) |
| `node multi_test.cjs <screenshot-dir>` | Lokliste, Mehrfachsteuerung, Funktionen pro Lok (Tipp aufs Bild), Notstop |
| `node push_test.cjs` | Menü "Mit anderer Lok verbinden" (BTSCAN/BTPUSH, Antworten werden im Test simuliert) |
| `node reconnect_test.cjs` | Wiederverbinden: hängender Verbindungsversuch (Timeout), Zustand zurückgesetzt, "online"-Event (ohne btserver, Server wird gemockt, nur Webserver 8080) |
| `node bat_test.cjs <screenshot-dir>` | Akku-Icon, Tipp aufs Icon (Spannung/Strom, nur dann Abfragen), Lok-Einstellungen |
| `node ui_test.cjs <screenshot-dir>` | allgemeine UI, Reconnect (braucht eine Lok-Konfiguration mit genau 5 Funktionen, `conf/lokdef.csv.sample-raspi`) |
