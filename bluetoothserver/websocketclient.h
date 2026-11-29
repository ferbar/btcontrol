#ifndef WEBSOCKETCLIENT_H
#define WEBSOCKETCLIENT_H

#include <string>
#include "tcpclient.h"

/**
 * WebSocket (RFC 6455) Server-Seite, aufgesetzt auf den TCPClient (der macht socket, close, select, rohes read/write).
 *
 * Macht den HTTP-Upgrade Handshake und liefert/schickt dann ganze WebSocket-Nachrichten
 * (WScommClient macht daraus FBTCtlMessages).
 *
 * Gelesen wird immer genau ein Frame (kein read-ahead) => TCPClient::readSelect() sagt zuverlässig ob was da ist.
 */
class WebSocketClient : public TCPClient {
public:
	/// macht den HTTP-Upgrade Handshake, bei Fehler: isConnected() == false (socket ist dann geschlossen)
	WebSocketClient(int so);

	/**
	 * liest die nächste komplette text/binary Nachricht (fragmente werden zusammengesetzt, ping/pong
	 * passieren intern, close beendet die Verbindung mit exception)
	 * @param isText wird gesetzt: text frame oder binary frame
	 */
	std::string readWSMessage(bool *isText=NULL);
	/// schickt einen text frame (muss gültiges utf-8 sein)
	void sendWSText(const std::string &text);
	/// close frame mit status code + (kurzer) begründung. Danach nix mehr schicken
	void sendWSClose(unsigned short code, const std::string &reason);

	// für die Tests
	static std::string acceptKey(const std::string &clientKey);
	void handshake();

private:
	struct Frame {
		bool fin;
		unsigned char opcode;
		std::string payload;
	};
	// rohes lesen/schreiben vom socket (= TCPClient::read/write) mit timeout
	void rawRead(void *buf, size_t n);
	void rawWrite(const void *buf, size_t n);
	void sendFrame(unsigned char opcode, const char *data, size_t len);
	void readFrame(Frame &frame);
};

#endif
