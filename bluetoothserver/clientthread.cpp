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
 * client - thread - part (für jeden client ein thread)
 * 
 */
#include <stdio.h>
#include <stdlib.h>
#include <strings.h>
#include <string.h>
#include <assert.h>
#include <unistd.h>
#include "clientthread.h"
#include "lokdef.h"
#include "Hardware.h"
#include <stdexcept>
#include "config.h"
#include "CommProxy.h"

#include <errno.h>

#ifdef INCL_BT
#include "BTUtils.h"
#endif

#include "utils.h"

#include "CommProxy.h"

#define TAG "clientthread"

int ClientThread::numClients=0;

void ClientThread::setLokStatus(FBTCtlMessage &reply, lastStatus_t *lastStatus)
{
	// FBTCtlMessage test(messageTypeID("PING_REPLY"));
	int n=0;
	int i=0;
	reply["info"]=FBTCtlMessage(MessageLayout::ARRAY); // feld anlegen damits immer da ist
	while(lokdef[i].addr) {
	#warning: auf std:: iterator loop umbaun
	//for(const auto& lok : lokdef) {
		int func=0;
		for(int j=0; j < lokdef[i].nFunc; j++) {
			if(lokdef[i].func[j].ison)
				func |= 1 << j;
		}
		if((lokdef[i].currspeed != lastStatus[i].currspeed) || (func != lastStatus[i].func) || 
			(lokdef[i].currdir != lastStatus[i].dir)) {
			lastStatus[i].currspeed=lokdef[i].currspeed;
			lastStatus[i].func=func;
			lastStatus[i].dir=lokdef[i].currdir;
			reply["info"][n]["addr"]=lokdef[i].addr;
			int speed=lokdef[i].currspeed;
			int dir=lokdef[i].currdir;
			if(speed==0) {
				reply["info"][n]["speed"]=dir;
			} else {
				reply["info"][n]["speed"]=speed*dir;
			}
			reply["info"][n]["functions"]=func;
			n++;
		}
		i++;
	}
	commProxy.setLokStatus(reply);
}

void ClientThread::sendStatusReply(lastStatus_t *lastStatus)
{
	FBTCtlMessage reply(messageTypeID("STATUS_REPLY"));
	setLokStatus(reply,lastStatus);
	// reply.dump();
	this->protocol->sendMessage(reply);
}

/**
 * prog an ein handy senden
 *
 */
void ClientThread::sendClientUpdate(std::string target)
{
#ifdef INCL_BT
	std::string clientAddr = this->protocol->getRemoteAddr();
	if(target==NOT_SET) {
		target=clientAddr;
	}
	if(clientAddr == target) {
		DEBUGF("target == clientAddr, sleeping 10s");
		for(int i=0; i < 10; i++) {
			DEBUGF(".");
			sleep(1);
		}
	}
	BTUtils::BTPush(target);
#else
	ERRORF("ClientThread::sendClientUpdate ohne BT\n");
	abort();
#endif
}

/**
 * für jedes handy ein eigener thread...
 */
void ClientThread::run()
{
	// startupdata_t *startupdata=(startupdata_t *)data;

	utils::setThreadClientID(this->clientID);
	NOTICEF("%d:socket accepted sending welcome msg",this->clientID);
	hardware->clientConnected();
	this->protocol->handshake();
	try {

	int nLokdef=0;
	while(lokdef[nLokdef].addr) nLokdef++;
	lastStatus_t lastStatus[nLokdef+1];
	bzero(lastStatus, sizeof(lastStatus));
	for(int i=0; i <= nLokdef; i++) { lastStatus[i].func=-1; }
	bool changedAddrIndex[nLokdef+1];
	#warning: drüber nachdenken obs nicht einfacher wäre beim 1. connect den kompletten status zu schicken? dann bräuche der client nicht func/speed aus GETFUNCTIONS nehmen
	for(int i=0; i <= nLokdef; i++) { changedAddrIndex[i] = false; }


	NOTICEF("%d:hello done, enter main loop",this->clientID);
	// int speed=0;
	// int addr=3;
// int sleepTime=0; -> velleman platine test
	while(1) {
		// addr_index sollte immer gültig sin - sonst gibts an segv ....
/* velleman platine antwortet bei einem command abstand von < 1s immer brav, 1-2s wartets immer bis zur vollen sekunde, >2s passt meistens
if(sleepTime <= 0) {
	sleepTime= 3000000;
}
DEBUGF("sleep: %d\n",sleepTime);
usleep(sleepTime);
sleepTime-=90000;
platine->onebench();
continue;
*/

		bool emergencyStop=false;

		FBTCtlMessage cmd=this->protocol->readMessage();
		// long start=millis();
		if(cfg_debug) {
			DEBUGF("/%d: msg", this->protocol->msgNum);
			cmd.dump();
		} else {
			DEBUGF("/%d: msg %d=%s", this->protocol->msgNum, cmd.getType(), messageTypeName(cmd.getType()).c_str());
		}
		FBTCtlMessage proxyRet=commProxy.proxyMessage(cmd);
		/*
		int nr=0; // für die conrad platine
		int size;
		char buffer[256];
		if((size = read(startupdata->so, buffer, sizeof(buffer))) <= 0) {
			DEBUGF("%d:error reading message size=%d \"%.*s\"\n",startupdata->clientID,size,size >= 0 ? buffer : NULL);
			break;
		}
		buffer[size]='\0';
		DEBUGF("%.*s",size,buffer);
		char cmd[sizeof(buffer)]="";
		char param1[sizeof(buffer)]="";
		char param2[sizeof(buffer)]="";
		sscanf(buffer,"%d %s %s %s",&nr,&cmd, &param1, &param2);
		DEBUGF("%d:<- %s p1=%s p2=%s\n",startupdata->clientID,cmd,param1,param2);
		*/
		if(proxyRet.getType() == MessageLayout::UNDEF) {
			if(cmd.isType("PING")) {
				sendStatusReply(lastStatus);
			} else if(cmd.isType("ACC")) {
				int addr=cmd["addr"].getIntVal();
				int addr_index=getAddrIndex(addr);
				int newSpeed = lokdef[addr_index].currspeed+SPEED_STEP;
				if(newSpeed > 255)
					newSpeed=255;
				lokdef[addr_index].currspeed=newSpeed;
				sendStatusReply(lastStatus);
				changedAddrIndex[addr_index]=true;
			} else if(cmd.isType("BREAK")) {
				int addr=cmd["addr"].getIntVal();
				int addr_index=getAddrIndex(addr);
				int newSpeed = lokdef[addr_index].currspeed-SPEED_STEP;
				if(newSpeed < 0)
					newSpeed=0;
				lokdef[addr_index].currspeed=newSpeed;
				sendStatusReply(lastStatus);
				changedAddrIndex[addr_index]=true;
			} else if(cmd.isType("DIR")) {
				int addr=cmd["addr"].getIntVal();
				int addr_index=getAddrIndex(addr);
				int dir=cmd["dir"].getIntVal();
				if(dir != 1 && dir != -1) {
					throw std::runtime_error("invalid dir");
				}
				if(lokdef[addr_index].currspeed != 0) {
					throw std::runtime_error("speed != 0");
				}
				lokdef[addr_index].currdir=dir;
				sendStatusReply(lastStatus);
				changedAddrIndex[addr_index]=true;
			} else if(cmd.isType("STOP")) {
				int addr=cmd["addr"].getIntVal();
				int addr_index=getAddrIndex(addr);
				lokdef[addr_index].currspeed=0;
				sendStatusReply(lastStatus);
				changedAddrIndex[addr_index]=true;
				emergencyStop=true;
			} else if(cmd.isType("ACC_MULTI")) {
				int n=cmd["list"].getArraySize();
				int addr=cmd["list"][0]["addr"].getIntVal();
				int addr_index=getAddrIndex(addr);
				lokdef[addr_index].currspeed+=SPEED_STEP;
				DEBUGF("clientthread ACC_MULTI set master lokdef[%d] .addr=%d to speed=%d", addr_index, addr, lokdef[addr_index].currspeed);
				if(lokdef[addr_index].currspeed > 255)
					lokdef[addr_index].currspeed=255;
				changedAddrIndex[addr_index]=true;
				int speed=lokdef[addr_index].currspeed;
				for(int i=1; i < n; i++) {
					int addr=cmd["list"][i]["addr"].getIntVal();
					int addr_index=getAddrIndex(addr);
					lokdef[addr_index].currspeed=speed;
					changedAddrIndex[addr_index]=true;
					DEBUGF("clientthread ACC_MULTI set lokdef[%d] .addr=%d to speed=%d", addr_index, addr, speed);
				}
				sendStatusReply(lastStatus);
			} else if(cmd.isType("BREAK_MULTI")) {
				int n=cmd["list"].getArraySize();
				int addr=cmd["list"][0]["addr"].getIntVal();
				int addr_index=getAddrIndex(addr);
				lokdef[addr_index].currspeed-=SPEED_STEP;
				if(lokdef[addr_index].currspeed < 0)
					lokdef[addr_index].currspeed=0;
				changedAddrIndex[addr_index]=true;
				int speed=lokdef[addr_index].currspeed;
				for(int i=1; i < n; i++) {
					int addr=cmd["list"][i]["addr"].getIntVal();
					int addr_index=getAddrIndex(addr);
					lokdef[addr_index].currspeed=speed;
					changedAddrIndex[addr_index]=true;
				}
				sendStatusReply(lastStatus);
			} else if(cmd.isType("DIR_MULTI")) {
				// cmd.dump();
				int n=cmd["list"].getArraySize();
				int dir=cmd["dir"].getIntVal();
				for(int i=0; i < n; i++) {
					int addr=cmd["list"][i]["addr"].getIntVal();
					int addr_index=getAddrIndex(addr);
					lokdef[addr_index].currdir=dir;
					changedAddrIndex[addr_index]=true;
				}
				sendStatusReply(lastStatus);
			} else if(cmd.isType("STOP_MULTI")) {
				int n=cmd["list"].getArraySize();
				for(int i=0; i < n; i++) {
					int addr=cmd["list"][i]["addr"].getIntVal();
					int addr_index=getAddrIndex(addr);
					lokdef[addr_index].currspeed=0;
					changedAddrIndex[addr_index]=true;
				}
				sendStatusReply(lastStatus);
				emergencyStop=true;
			} else if(cmd.isType("SETFUNC")) {
				int addr=cmd["addr"].getIntVal();
				int addr_index=getAddrIndex(addr);
				int funcNr=cmd["funcnr"].getIntVal();
				int value=cmd["value"].getIntVal();
				if(funcNr >= 0 && funcNr < lokdef[addr_index].nFunc) {
					// if(cfg_debug)
					DEBUGF("/%d:set funcNr[%d]=%d", this->protocol->msgNum, funcNr, value);
					if(value)
						lokdef[addr_index].func[funcNr].ison = true;
					else
						lokdef[addr_index].func[funcNr].ison = false;
				} else {
					ERRORF("/%d:invalid funcNr out of bounds(%d)", this->protocol->msgNum, funcNr);
				}
				sendStatusReply(lastStatus);
				changedAddrIndex[addr_index]=true;

/*
			} else if(STREQ(cmd,"select")) { // ret = lokname
				int new_addr=atoi(param1);
				DEBUGF("%d:neue lok addr:%d\n",startupdata->clientID,new_addr);
				int new_addr_index=getAddrIndex(new_addr);
				if(new_addr_index >= 0) {
					addr=new_addr;
					addr_index=new_addr_index;
					snprintf(buffer,sizeof(buffer)," %s\n",lokdef[addr_index].name);
					sendToPhone(buffer);
				} else {
					sendToPhone(" invalid id\n");
				}
*/
			} else if(cmd.isType("GETLOCOS")) { // liste mit eingetragenen loks abrufen, format: <name>;<adresse>;...\n
				FBTCtlMessage reply(messageTypeID("GETLOCOS_REPLY"));
				int i=0;
				while(lokdef[i].addr) {
					reply["info"][i]["addr"]=lokdef[i].addr;
					reply["info"][i]["name"]=lokdef[i].name;
					reply["info"][i]["imgname"]=lokdef[i].imgname;
					if(lokdef[i].currspeed==0) {
						reply["info"][i]["speed"]=lokdef[i].currdir;
					} else {
						reply["info"][i]["speed"]=lokdef[i].currspeed * lokdef[i].currdir;
					}
					int func=0;
					for(int j=0; j < lokdef[i].nFunc; j++) {
						if(lokdef[i].func[j].ison)
							func |= 1 << j;
					}
					reply["info"][i]["functions"]=func;
					i++;
				}
				commProxy.addGetLocos(reply);
				// reply.dump();
				this->protocol->sendMessage(reply);
			} else if(cmd.isType("GETFUNCTIONS")) {
				int addr=cmd["addr"].getIntVal();
				int addr_index=getAddrIndex(addr);
				FBTCtlMessage reply(messageTypeID("GETFUNCTIONS_REPLY"));
				DEBUGF("/%d: funclist for addr %d", this->protocol->msgNum, addr);
				// char buffer[32];
				for(int i=0; i < lokdef[addr_index].nFunc; i++) {
					// snprintf(buffer,sizeof(buffer)," %d;%d;%s\n",j+1,lokdef[addr_index].func[j].ison,lokdef[addr_index].func[j].name);
					reply["info"][i]["name"]=lokdef[addr_index].func[i].name;
					reply["info"][i]["value"]=lokdef[addr_index].func[i].ison;
					reply["info"][i]["imgname"]="";
				}
				this->protocol->sendMessage(reply);
			} else if(cmd.isType("POWER")) { // special: value=-1   -> nix ändern, nur status liefern
// TODO: alle loks auf speed=0 setzten, dir=notaus
				int value=cmd["value"].getIntVal();
				if(value != -1) {
					if(value) hardware->pwrOn();
					else hardware->pwrOff();
				}
				FBTCtlMessage reply(messageTypeID("POWER_REPLY"));
				reply["value"]=hardware->getPowerState();
				this->protocol->sendMessage(reply);
			} else if(cmd.isType("POM")) {
				int addr=cmd["addr"].getIntVal();
				int addr_index=getAddrIndex(addr);
				int cv=cmd["cv"].getIntVal();
				int value=cmd["value"].getIntVal();
				FBTCtlMessage reply(messageTypeID("POM_REPLY"));
				reply["value"]=hardware->sendPOM(lokdef[addr_index].addr, cv, value);
				this->protocol->sendMessage(reply);
			} else if(cmd.isType("POMBIT")) {
				int addr=cmd["addr"].getIntVal();
				int addr_index=getAddrIndex(addr);
				int cv=cmd["cv"].getIntVal();
				int bitNr=cmd["bit"].getIntVal();
				int value=cmd["value"].getIntVal();
				FBTCtlMessage reply(messageTypeID("POMBIT_REPLY"));
				reply["value"]=hardware->sendPOMBit(lokdef[addr_index].addr, cv, bitNr, value);
				this->protocol->sendMessage(reply);
			} else if(cmd.isType("GETIMAGE")) {
				std::string imageName=cmd["imgname"].getStringVal();
				FBTCtlMessage reply(messageTypeID("GETIMAGE_REPLY"));
				if(imageName == "") {
					ERRORF("requesting null file");
					reply["img"]="";
				} else {
					reply["img"]=readFile("img/"+imageName);
				}
				this->protocol->sendMessage(reply);
			} else if(cmd.isType("HELO_ERR")) {
				ERRORF("/%d: client proto error", this->protocol->msgNum);
				int protohash=cmd["protohash"].getIntVal();
				int doupdate=cmd["doupdate"].getIntVal();
				ERRORF("hash=%d (me:%d), doupdate=%d",protohash,messageLayouts.protocolHash,doupdate);
				this->sendClientUpdate(NOT_SET);
			} else if(cmd.isType("BTSCAN")) { // liste mit eingetragenen loks abrufen, format: <name>;<adresse>;...\n
#ifdef INCL_BT
				if(this->protocol->client->getType() == TCPClient::BT || (cmd.hasKey("type") && cmd["type"].getIntVal() == MessageLayout::BTSCAN_TYPE_BT)) {
					FBTCtlMessage reply(messageTypeID("BTSCAN_REPLY"));
					BTUtils::BTScan(this->protocol->getRemoteAddr().c_str(), reply);
					// reply.dump();
					this->protocol->sendMessage(reply);
				} else
#endif
				if(cmd.hasKey("type") && cmd["type"].getIntVal() == MessageLayout::BTSCAN_TYPE_WIFI) {
					// const char *cmd="iw dev ap0 scan freq 2412 2417 2422 2427 2432 2437 2442 2447 2452 2457 2462 2467 2472 | grep -Po '^\\s*SSID: \\K.+'";
					const char *cmd="./wifi_scan.sh";
					std::vector<std::string> lines=execCommand(cmd);
					std::set<std::string> uniqueSsids(lines.begin(), lines.end());
					FBTCtlMessage reply(messageTypeID("BTSCAN_REPLY"));
					int n=0;
					reply["info"]=FBTCtlMessage(MessageLayout::ARRAY); // feld anlegen damits immer da ist
					for(const auto &ssid : uniqueSsids) {
						DEBUGF("SSID: %s", ssid.c_str());
						reply["info"][n]["addr"]=ssid;
						reply["info"][n]["name"]=ssid;
					}
					DEBUGF("returning");
					reply.dump();
					this->protocol->sendMessage(reply);
				} else
				if(cmd.hasKey("type") && cmd["type"].getIntVal() == MessageLayout::BTSCAN_TYPE_PROXY) {
					FBTCtlMessage reply = commProxy.getProxiedClients();
					DEBUGF("returning");
					reply.dump();
					this->protocol->sendMessage(reply);
				}
			} else if(cmd.isType("BTPUSH")) { // sendUpdate
#ifdef INCL_BT
				if(this->protocol->client->getType() == TCPClient::BT || (cmd.hasKey("type") && cmd["type"].getIntVal() == MessageLayout::BTSCAN_TYPE_BT)) {
					DEBUGF("BTPUSH ---------------------------------------------------");
					FBTCtlMessage reply(messageTypeID("BTPUSH_REPLY"));
					std::string addr=cmd["addr"].getStringVal();
					// TODO: ussppush oder gammu push 
					// int type=cmd["type"].getIntVal();
					this->sendClientUpdate(addr);

					// reply.dump();
					reply["rc"]=1;
					this->protocol->sendMessage(reply);
				} else
#endif
				{
					std::string wifi=cmd["addr"].getStringVal();
					std::string cmd="./wifi_connect.sh "+escapeShellArg(wifi);
					std::vector<std::string> lines=execCommand(cmd.c_str());
				}
			} else {
				ERRORF("/%d:----------------- invalid/unimplemented command (%d,%s)------------------------",
					this->protocol->msgNum, cmd.getType(), messageTypeName(cmd.getType()).c_str());
				cmd.dump();
			/*
			if(memcmp(cmd,"invalid_key",10)==0) {
				DEBUGF("%d:invalid key ! param1: %s\n",startupdata->clientID,param1);
				bool notaus=false;
				/ *
				int i=0;
				int row=-1;
				while(lokdef[i].addr) {
					if(lokdef[i].addr==addr) {
						row=i;
						break;
					}
					i++;
				}
				if(row >= 0) {
					if(strcmp(param1,"(49)")==0) {
						lokdef[i].func[0].ison = ! lokdef[i].func[0].ison;
					} else if(strcmp(param1,"(55)")==0) {
						lokdef[i].func[1].ison = ! lokdef[i].func[1].ison;
					} else if(strcmp(param1,"(51)")==0) {
						lokdef[i].func[2].ison = ! lokdef[i].func[2].ison;
					} else if(strcmp(param1,"(57)")==0) {
						lokdef[i].func[3].ison = ! lokdef[i].func[3].ison;
					} else {
						notaus=true;
					}
				} else {
					notaus=true;
				}
				* /
				if(notaus) {
					DEBUGF("notaus\n");
					lokdef[addr_index].currspeed=0;
					emergencyStop=true;
				}
				*/
			}
		} else {
			NOTICEF("message already processed by proxy, sending reply");
			proxyRet.dump();
			this->protocol->sendMessage(proxyRet);
		}

		/*
		// REPLY SENDEN -----------------
		int funcbits=0;
		for(int i=0; i < lokdef[addr_index].nFunc; i++) {
			if(lokdef[addr_index].func[i].ison) {
				funcbits |= (1 << i);
			}
		}
		snprintf(buffer,sizeof(buffer),"%d %d %d %04x\n",nr,
			lokdef[addr_index].addr,lokdef[addr_index].currspeed,funcbits);
		sendToPhone(buffer);
		*/

		// PLATINE ANSTEUERN ------------
		// erddcd/srcpd/dcc:
		// wegen X_MULTI könnten sich mehrere adressen geändert ham:
		for(int i=0; i <= nLokdef; i++) {
			if(changedAddrIndex[i]) {
				// DEBUGF("clientthread changed addr_index=%d time since message received: %ldms", i, millis()-start);
				changedAddrIndex[i]=false;
				int addr_index=i;
				lokdef[addr_index].lastClientID = this->clientID;
				hardware->sendLoco(addr_index, emergencyStop);
				emergencyStop=false;
			}
		}
		// DEBUGF("processing message done in %ldms", millis()-start);
		this->protocol->msgNum++;
	} // while
	} catch(std::exception &e) {
		if(this->protocol->client->isConnected()) {
			NOTICEF("ClientThread::run() exited with exception \"%s\" trying to send message to client", e.what());
			FBTCtlMessage error(messageTypeID("ERROR"));
			error["message"]=e.what();
			error["severity"]=1;
			error["code"]=1;
			this->protocol->sendMessage(error);
		}
	}
	NOTICEF("%d:client exit",this->clientID);
}

/**
 * destruktor, schaut ob er der letzte clientThread war, wenn ja dann alle loks notstoppen
 */
ClientThread::~ClientThread()
{
	ERRORF("ClientThread::~ClientThread numClientd=%d", this->numClients);
	try {
		if(--this->numClients == 0) {
			// letzter client => sound aus
			// letzter client => alles notstop
			hardware->fullstop(true, true);
			hardware->clientDisconnected(true);
			commProxy.stopAll();
		} else {
			// nicht letzter client => alle loks die von mir gesteuert wurden notstop
			NOTICEF("lastClient, stopping my Locos\n");
			hardware->fullstop(false, true);
			hardware->clientDisconnected(false);
			commProxy.stopAll();
		}
	} catch(std::exception &e) {
		NOTICEF("ClientThread::~ClientThread() exception occured %s", e.what());
	}
	delete(this->protocol);
	
	ERRORF("ClientThread::~ClientThread done");
}
