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
 * TCP - server
 */
#include <sys/select.h>

#include <sys/time.h>
#include <sys/types.h>
#include <unistd.h>

#include <sys/types.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <strings.h>
#include <stdio.h>
#include <unistd.h>
#include <stdlib.h>
#include <netdb.h>
#include <string.h>
#include <assert.h>
#include <errno.h>

#include <cxxabi.h>

#include "tcpclient.h"
#include "server.h"
#include "utils.h"
#include "clientthread.h"
#include "BTcommClient.h"
#ifdef HAVE_WEBSOCKET
#include "WScommClient.h"
#include "websocketclient.h"
#endif

#include <stdexcept>

bool Server::isrunning=false;
bool Server::exit=false;
std::map <int,pthread_t> Server::clients;

int Server::createListenSocket(int port)
{
	NOTICEF("Server::createListenSocket(port=%d)", port);
	int on=1;
	int rc;

	struct sockaddr_in address;
	bzero((char *)&address, sizeof(address));
	address.sin_family = AF_INET;
	address.sin_port = htons(port);
	int so = socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0);
	if(so < 0) {
		perror("Error in socket ");
		abort();
	}
	setsockopt(so, SOL_SOCKET, SO_REUSEADDR, (char *)&on, sizeof(on));

	// potentialy not threadsafe !
	// struct hostent *hp=gethostbyname("localhost");
	struct hostent *hp=gethostbyname("0.0.0.0");
	if(! hp) {
		perror("invalid IP");
		abort();
	}

	memcpy((char *)&address.sin_addr,(char *)hp->h_addr,(size_t)hp->h_length);

	rc = bind(so, (struct sockaddr *)&address, sizeof(address));

	if (rc!=0)
	{
		perror("bind error");
		abort();
	}
	rc = ::listen(so, 20);
	if (rc!=0)
	{
		perror("Error in Listen");
		abort();
	}
	return so;
}

Server::Server(int port, int wsPort)
:
#ifdef HAVE_WEBSOCKET
 ws_so(-1),
#endif
 clientID_counter(1)
{
	this->tcp_so = createListenSocket(port);
#ifdef HAVE_WEBSOCKET
	if(wsPort > 0) {
		this->ws_so = createListenSocket(wsPort);
	}
#endif
}
 
int Server::accept(bool &useWSProtocol, bool &isBluetooth)
{
	// assert(this->bt_so > 0); - keine BT hardware -> this->bt_so < 0
	assert(this->tcp_so > 0); // FD_SET mit -1 macht was hin

	fd_set fd;
	FD_ZERO(&fd);
#ifdef INCL_BT	
	if(this->bt_so > 0) {
		FD_SET(this->bt_so,&fd);
	}
#endif
	FD_SET(this->tcp_so,&fd);
#ifdef HAVE_WEBSOCKET
	if(this->ws_so > 0) {
		FD_SET(this->ws_so,&fd);
	}
#endif
	int rc=select(FD_SETSIZE, &fd, NULL, NULL, NULL);
	DEBUGF("Server::accept - select rc=%d",rc);
	if( rc < 0 ) {
		perror("select/accept error");
		return -1;
	}
#ifdef INCL_BT
	if(this->bt_so > 0 && FD_ISSET(this->bt_so,&fd)) {
		NOTICEF("bt connection");
		isBluetooth=true;
		return BTServer::acceptBT();
	} else
#endif
	isBluetooth=false;
	if(FD_ISSET(this->tcp_so,&fd)) {
		useWSProtocol=false;
		NOTICEF("tcp connection (%d)", this->tcp_so);

		struct sockaddr_in addr2;
		socklen_t siz;
		siz = (socklen_t)sizeof(addr2);
		int csock = ::accept(this->tcp_so, (struct sockaddr *)&addr2, &siz);
		if(csock < 0) {
			perror("so->accept error:");
			throw std::runtime_error("so->accept error");
		}
		DEBUGF("socket: %d",csock);
		return csock;
	}
#ifdef HAVE_WEBSOCKET
	else if(FD_ISSET(this->ws_so,&fd)) {
		useWSProtocol=true;
		NOTICEF("websocket connection (%d)", this->ws_so);

		struct sockaddr_in addr2;
		socklen_t siz;
		siz = (socklen_t)sizeof(addr2);
		int csock = ::accept(this->ws_so, (struct sockaddr *)&addr2, &siz);
		if(csock < 0) {
			perror("so->accept error:");
			throw std::runtime_error("so->accept error");
		}
		DEBUGF("socket: %d",csock);
		return csock;
	}
#endif
	else {
		ERRORF("Puit?");
		abort();
	}
	/*
	   struct linger ling;
	   ling.l_onoff=1;
	   ling.l_linger=10;
	   setsockopt(csock, SOL_SOCKET, SO_LINGER, (char *)&ling, sizeof(ling)); */

	perror("select/accept error");
	return -1;
}

/**
 * unregister handler
 */
static void unregisterPhoneClient(void *data)
{
	startupdata_t *startupData=(startupdata_t *)data;
	DEBUGF("%d:unregisterPhoneClient\n",startupData->clientID);
	Server::clientDone(startupData->clientID);
	free(startupData);
}

/**
 * je nach port: Browser (WebSocket + JSON) oder die "alten" Clients (binäres Protokoll)
 * Der WebSocket Handshake passiert im Konstruktor, also hier im Client Thread und nicht im accept Loop.
 */
static ProtocolClient *createProtocolClient(const startupdata_t *startupData)
{
#ifdef HAVE_WEBSOCKET
	if(startupData->ws) {
		WebSocketClient *ws=new WebSocketClient(startupData->so);
		if(!ws->isConnected()) { // handshake fehlgeschlagen (z.b. normaler http request)
			delete ws;
			throw std::runtime_error("websocket handshake failed");
		}
		return new WScommClient(cfg_tcpTimeout, ws, true);
	}
#endif
	return new BTcommClient(cfg_tcpTimeout, new TCPClient(startupData->so, startupData->isBluetooth? TCPClient::BT : TCPClient::TCP), true);
}

/**
 * für jedes handy ein eigener thread...
 */
static void *phoneClient(void *data)
{
	startupdata_t *startupData=(startupdata_t *)data;
	NOTICEF("%d:new client (so:%d)",startupData->clientID, startupData->so);
	pthread_cleanup_push(unregisterPhoneClient,data);

	try {
		{
# warning todo: phoneClient() auf thread.start() umstellen (das braucht dann aber ein array mit den threads)
			ClientThread client(startupData->clientID, createProtocolClient(startupData));
			// !!! kein start !!!
			client.run();
			NOTICEF("%d: client.run() done", startupData->clientID);
		}
/* alles auf throw exception... umgestellt
	} catch(const char *e) {
		ERRORF("%d: exception \"%s\" - client thread killed", startupData->clientID, e);
*/
	} catch(std::RuntimeExceptionWithBacktrace &e) {
		ERRORF("%d: Runtime Exception \"%s\" - client thread killed", startupData->clientID, e.what());
	} catch(std::exception &e) {
		ERRORF("%d: exception \"%s\" - client thread killed", startupData->clientID, e.what());
	} catch (abi::__forced_unwind&) { // http://gcc.gnu.org/bugzilla/show_bug.cgi?id=28145
		ERRORF("%d: client thread killed by pthread_cancel()", startupData->clientID);
		// copy &paste:
		// printf("%d:client exit\n",startupData->clientID);
		// pthread_cleanup_pop(true);
		throw; // rethrow exeption bis zum pthread_create, dort isses dann aus
	}
	DEBUGF("%d:client exit",startupData->clientID);

	pthread_cleanup_pop(true);
	return NULL;
}

void Server::run()
{
	assert(Server::isrunning==false); // darf nur einmal gestartet wern
	Server::isrunning=true;
	while(1) {
		bool useWSProtocol;
		bool isBluetooth;
		int nsk = this->accept(useWSProtocol, isBluetooth);
		if(nsk < 0) { // fehler, kann auch z.b. interrupted system call sein
			if(this->exit) {
				Server::isrunning=false;
				break;
			}
			continue;
		}
	// client thread vorbereiten + starten
		startupdata_t *startupData=(startupdata_t*) calloc(sizeof(startupdata_t),1);
		startupData->clientID=this->clientID_counter++;
		startupData->so=nsk;
		startupData->isBluetooth=isBluetooth;
		startupData->ws=useWSProtocol;
		pthread_t &newThread=Server::clients[startupData->clientID];
		bzero(&newThread,sizeof(newThread));
#ifdef NO_THREADS
		phoneClient((void *)startupData);
		DEBUGF("client func done: %lx",newThread);
#else
		if(int rc=pthread_create(&newThread, NULL, phoneClient, (void *)startupData) != 0) {
			ERRORF("error creating new thread rc=%d", rc);
			perror("error creating new thread ");
		}
		NOTICEF("new Thread: %lx",newThread);
		pthread_detach(newThread);
#endif
	}
}

/**
 * setzt nur das exit - flag!
 */
void Server::setExit() {
	DEBUGF("Server::setExit()");
	Server::exit=true;
	for (std::map<int,pthread_t>::iterator it=Server::clients.begin(); it!=Server::clients.end(); ++it) {
		if(pthread_cancel(it->second) != 0) {
			perror("error sending pthread cancel");
		}
	}
}

/**
 * wartet drauf dass alle threads weg sind:
 * mainThread geht nur weg wenna ein INTR bekommt (vom ctrl+c z.b.)
 */
void Server::waitExit() {
	DEBUGF("Server::waitExit() waiting for main thread exit"); 
	while(Server::isrunning){
		printf(".");
		sleep(1);
	}
	// lock ??
	DEBUGF("Server::waitExit() waiting for client threads");
	for(int i=0; i < 30; i++) {
		if(Server::clients.empty()) {
			break;
		}
		for (std::map<int,pthread_t>::iterator it=Server::clients.begin(); it!=Server::clients.end(); ++it) {
			DEBUGF("Server::waitExit() waiting for [%d] = %0lx",it->first,it->second);
		}
		sleep(1);
	}
	DEBUGF("Server::waitExit done");
}

void Server::clientDone(int clientID) {
#warning das is nicht threadsafe!
	Server::clients.erase(clientID);
}

void Server::close() {
	DEBUGF("Server::close()");
	if(Server::isrunning) {
		ERRORF("Server::close() main thread still running!"); // vorher waitExit aufrufen!!!
		abort();
	}
	DEBUGF("Server::close tcp_so:%d", this->tcp_so);
	::close(this->tcp_so);
#ifdef HAVE_WEBSOCKET
	DEBUGF("Server::close ws_so:%d", this->ws_so);
	::close(this->ws_so);
#endif
}
