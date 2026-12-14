#ifndef COMMTHREAD_H
#define COMMTHREAD_H

#include "Thread.h"
#include "BTcommClient.h"


struct lastStatus_t {
	int currspeed;
	int func;
	int dir;
};


class ClientThread : public Thread {
public:
	ClientThread(int clientID, ProtocolClient *protocol) : clientID(clientID), protocol(protocol) {
		numClients++; // sollte atomic sein
	};

	virtual ~ClientThread();
	virtual void run();
	void setLokStatus(FBTCtlMessage &reply, lastStatus_t *lastStatus);
	void sendStatusReply(lastStatus_t *lastStatus);

	void sendClientUpdate(std::string target);

	// ID vom client
	int clientID;

	// anzahl clients die gerade laufen
	static int numClients;

	ProtocolClient *protocol=NULL;
	/// mit einem bt gerät verbunden
	bool isBluetooth();
};

#endif
