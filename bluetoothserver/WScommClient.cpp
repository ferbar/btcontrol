/*
 *  This file is part of btcontrol
 *
 *  WScomm client: FBTCtlMessage als JSON über WebSocket, siehe WScommClient.h
 */
#include <stdio.h>
#include <stdexcept>

#include "WScommClient.h"
#include "jsonmessage.h"

#define NODEBUG
#include "utils.h"

#define TAG "WScommClient"

WebSocketClient *WScommClient::ws()
{
	if(!this->client) {
		throw std::runtime_error("no client");
	}
	WebSocketClient *ret=dynamic_cast<WebSocketClient *>(this->client);
	if(!ret) {
		throw std::runtime_error("WScommClient needs a WebSocketClient");
	}
	if(!ret->isConnected()) {
		throw std::runtime_error("client not connected");
	}
	return ret;
}

void WScommClient::handshake()
{
	WebSocketClient *ws=this->ws();
	ws->handshake();

	FBTCtlMessage heloReply(messageTypeID("HELO"));
	heloReply["name"]="my bt server (websocket)";
	heloReply["version"]="0.9";
	heloReply["protohash"]=messageLayouts.protocolHash;
	this->sendMessage(heloReply);
}

void WScommClient::sendMessage(const FBTCtlMessage &msg)
{
	WebSocketClient *ws=this->ws();
	std::string json=jsonmessage::toJson(msg);
	DEBUGF("/%d: sendMessage json: %s", this->msgNum, json.size() > 200 ? (json.substr(0,200)+"...").c_str() : json.c_str());
	ws->sendWSText(json);
}

FBTCtlMessage WScommClient::readMessage()
{
	WebSocketClient *ws=this->ws();
	this->readSelect(); // auf daten warten, macht exception wenn innerhalb vom timeout nix kommt
	bool isText=false;
	std::string json=ws->readWSMessage(&isText);
	try {
		if(!isText) {
			throw std::runtime_error("binary frames not supported - text frame with json expected");
		}
		DEBUGF("/%d: readMessage json: %s", this->msgNum, json.c_str());
		return jsonmessage::fromJson(json);
	} catch(std::exception &e) {
		// dem browser sagen warum (e.reason im onclose), dann wird der client thread über die exception beendet
		ERRORF("/%d: invalid message from %s: %s", this->msgNum, ws->getRemoteAddr().c_str(), e.what());
		ws->sendWSClose(1007, e.what());
		ws->close();
		throw;
	}
}
