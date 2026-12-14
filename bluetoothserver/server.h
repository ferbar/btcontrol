#ifndef SERVER_H
#define SERVER_H

#include <pthread.h>
#include <map>
#include <string>
#ifdef INCL_BT
#include "btserver.h"
#endif

class Server
#ifdef INCL_BT
 : public BTServer
#endif
 {
public:
	/// @param wsPort port für Browser Clients (WebSocket + JSON), 0 = aus
	Server(int port, int wsPort=0);
	virtual ~Server() {this->close(); };
	virtual int accept(bool &useWSProtocol, bool &isBluetooth);
	void run();
	static void setExit();
	static void waitExit();
	static void clientDone(int clientID);
	void close();
private:
	int tcp_so;
#ifdef HAVE_WEBSOCKET
	int ws_so; // -1: kein websocket port
#endif
	// accept() hat zuletzt eine verbindung am websocket port angenommen
	static int createListenSocket(int port);
	// für IDs
	int clientID_counter;
	// mapping clientID => pthreadID
	static bool isrunning;
	static bool exit;
	static std::map<int,pthread_t> clients;
};

struct startupdata_t {
	int clientID;
	int so;
	bool ws; // verbindung kam am websocket port -> WScommClient (json) statt BTcommClient
	bool isBluetooth;
};

#endif
