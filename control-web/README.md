# control-web

Browser-Steuerung für den btserver (bluetoothserver). Der Browser redet mit dem Server über **WebSocket + JSON**
(Port 3031). Die alten Clients (Android, ...) bleiben unverändert auf dem binären TCP-Protokoll (Port 3030).

Eine WebSocket-Nachricht ist ein JSON text frame mit denselben Messages/Feldern wie in `bluetoothserver/protocol.dat`:

    -> {"_type":"ACC","addr":3}
    <- {"_type":"STATUS_REPLY","info":[{"addr":3,"speed":5,"functions":9}]}

`I` = Zahl, `S` = String (utf-8), `A{..}` = Array von Objekten, `GETIMAGE_REPLY.img` ist base64. Der Server schickt als
erstes `HELO`, danach genau eine Antwort pro Command. Bei einer ungültigen Nachricht schließt der Server mit Code 1007
und der Fehlermeldung als Begründung. Neue Messages in `protocol.dat` brauchen keine Änderung (weder am Server noch hier).

| Datei | |
|---|---|
| `index.html` | die Steuerung: verbindet automatisch, PING 1x/s, schneller/langsamer (gedrückt halten wiederholt), Richtung, Notstop, Functions |
| `btsocket.js` | WebSocket/JSON-Transport (`connect()`, `request()`, `send()`) |
| `test/test_jsonmessage.cpp` | Unit Test für `bluetoothserver/jsonmessage.cpp` (Kommando in der Datei) |
| `test/test_btserver.mjs` | Test gegen laufenden btserver inkl. Fehlerfälle und altem Port 3030 (Node >= 22) |
| `test/ui_test.cjs` | Playwright/Chromium Test der Oberfläche (Seite auf `http://127.0.0.1:8080/`) |

## Deployment (z.B. lighttpd am Raspberry Pi)

`index.html` und `btsocket.js` in ein Verzeichnis des Webservers kopieren und per **http** öffnen
(ES-Module gehen nicht über `file://`). Die Seite verbindet sich beim Laden automatisch mit `ws://<hostname der seite>:3031/` (zum Testen überschreibbar mit `?ws=ws://host:port/`). Bei Verbindungsverlust
wird alle 3 s neu verbunden, die zuletzt gewählte Lok wird im Browser (localStorage) gemerkt. Der Notstop-Button erscheint nur bei bestehender Verbindung.

Der btserver prüft beim WebSocket-Handshake den `Origin` Header: die Seite muss vom selben Host kommen wie der
WebSocket (sonst 403), damit nicht jede beliebige Webseite im Browser die Lok steuern kann.

