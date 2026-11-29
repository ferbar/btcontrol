/*
 *  This file is part of btcontrol
 *
 *  Copyright (C) Christian Ferbar
 *
 *  btcontrol is free software: you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation, either version 3 of the License, or
 *  (at your option) any later version.
 *
 *  btcontrol is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 *
 *  You should have received a copy of the GNU General Public License
 *  along with btcontrol.  If not, see <http://www.gnu.org/licenses/>.
 *
 *
 * BTcomm client für jeden client ein thread
 * 
 */
#include "BTcommClient.h"
#include <stdexcept>

#ifdef INCL_BT
#include "BTUtils.h"
#endif

// #define DUMPMESSAGE
#define NODEBUG

#include "utils.h"

#define TAG "BTcommClient"


void BTcommClient::sendMessage(const FBTCtlMessage &msg)
{
	if(!this->client) {
		throw std::runtime_error("no client");
	}
	if(!this->client->isConnected()) {
		throw std::runtime_error("client not connected");
	}
	std::string binMsg=msg.getBinaryMessage();
	int msgsize=binMsg.size();
	DEBUGF("/%d: sendMessage size: %zu+4 %d=%s", this->msgNum, binMsg.size(), msg.getType(), messageTypeName(msg.getType()).c_str());
#ifdef DUMPMESSAGE
	msg.dump();
#endif
	client->prepareMessage();
	client->write(&msgsize, 4);
	client->write(binMsg.data(), binMsg.size());
	client->flushMessage();
}

FBTCtlMessage BTcommClient::readMessage()
{
	DEBUGF("BTcommClient::readMessage()");
	if(!this->client) {
		throw std::runtime_error("no client");
	}
	if(!this->client->isConnected()) {
		throw std::runtime_error("client not connected");
	}
	int msgsize=0;
	int rc;
	/*
	struct timeval t,t0;
	gettimeofday(&t0, NULL);
	*/
	this->readSelect(); // auf daten warten, macht exception wenn innerhalb vom timeout nix kommt
	if((rc=this->client->read(&msgsize, 4)) != 4) {
		throw std::runtime_error(utils::format("error reading cmd: %d", rc));
	}
	/*
	gettimeofday(&t, NULL);
	int us=(t.tv_sec - t0.tv_sec) * 1000000 + t.tv_usec - t0.tv_usec;
	DEBUGF("select + read in %dµs",us);
	*/
	// DEBUGF("%d:reading msg.size: %d bytes",this->clientID,msgsize);
	if(msgsize < 0 || msgsize > MAX_MESSAGE_SIZE) {
		throw std::runtime_error("invalid size msgsize 2big");
	}
	char buffer[msgsize];
	DEBUGF("readMessage: messagesize: %d buffer=%p", msgsize, buffer);
	this->readSelect();
	if((rc=this->client->read(buffer, msgsize)) != msgsize) {
		throw std::runtime_error(utils::format("error reading cmd.data: %d", rc));
	}
	// DEBUGF("%d:main loop - reader", this->clientID);
	InputReader in(buffer,msgsize);
	// DEBUGF("%d:parsing msg",this->clientID);
	FBTCtlMessage cmd;
	cmd.readMessage(in);
#ifdef DUMPMESSAGE
	cmd.dump();
#endif
	return cmd;
}

void BTcommClient::handshake()
{
	FBTCtlMessage heloReply(messageTypeID("HELO"));
#ifdef ESP32
	heloReply["name"]="esp32 server";
#else
	heloReply["name"]="my bt server";
#endif
	heloReply["version"]="0.9";
	heloReply["protohash"]=messageLayouts.protocolHash;
	// heloReply.dump();
	this->sendMessage(heloReply);
}

void ProtocolClient::readSelect()
{
	if(!this->client) {
		throw std::runtime_error("no client");
	}
	this->client->readSelect(this->timeout);
}

void ProtocolClient::close()
{
	if(!this->client) {
		throw std::runtime_error("no client");
	}
	this->client->close();
}

std::string ProtocolClient::getRemoteAddr() {
	if(!this->client) {
		throw std::runtime_error("no client");
	}
	return this->client->getRemoteAddr();
}

/**
 * destruktor
 */
ProtocolClient::~ProtocolClient()
{
	ERRORF(":~BTcommClient (client:%p)", this->client);
	if(this->doDelete && this->client)
		delete(this->client);
}
