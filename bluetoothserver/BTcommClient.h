#ifndef BTcommClient_H
#define BTcommClient_H

#include "fbtctl_message.h"
#include "tcpclient.h"

#define MAX_MESSAGE_SIZE 10000

class ProtocolClient {
public:
	ProtocolClient(int defaultTimeout) : timeout(defaultTimeout) {};
	ProtocolClient(int defaultTimeout, ClientStream *client, bool doDelete) : timeout(defaultTimeout) {
	   begin(client, doDelete);
	}
	// Kopieren verbieten, damit nicht aus Versehen zweimal gelöscht wird!
    ProtocolClient(const ProtocolClient&) = delete;
    ProtocolClient& operator=(const ProtocolClient&) = delete;

	virtual void begin(ClientStream *client, bool doDelete) {
		if(this->client != NULL && this->doDelete) delete(this->client);
		this->client=client; this->doDelete = doDelete; this->msgNum=0;
	};
	virtual ~ProtocolClient();

	virtual void sendMessage(const FBTCtlMessage &msg)=0;
    virtual FBTCtlMessage readMessage()=0;

    virtual void handshake()=0;

    virtual void readSelect();

    virtual void close();

	virtual std::string getRemoteAddr();

	bool doDelete=false;

	int msgNum=0;


    ClientStream *client=NULL;

private:
	int timeout=0;
};

class BTcommClient : public ProtocolClient {
public:
	using ProtocolClient::ProtocolClient; // constructor vererben
	void sendMessage(const FBTCtlMessage &msg);
	FBTCtlMessage readMessage();
    virtual void handshake();
};

#endif
