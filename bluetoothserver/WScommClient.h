#ifndef WScommClient_H
#define WScommClient_H

#include "BTcommClient.h"
#include "websocketclient.h"

/**
 * Protokoll für Browser Clients: dieselben FBTCtlMessages wie beim BTcommClient (binär),
 * aber als JSON in WebSocket text frames - 1 Nachricht == 1 text frame, kein Längenheader.
 * Mapping siehe jsonmessage.h
 *
 * client muss ein WebSocketClient sein
 */
class WScommClient : public ProtocolClient {
public:
	using ProtocolClient::ProtocolClient; // constructor vererben
	void sendMessage(const FBTCtlMessage &msg);
	FBTCtlMessage readMessage();
	virtual void handshake();

private:
	WebSocketClient *ws();
};

#endif
