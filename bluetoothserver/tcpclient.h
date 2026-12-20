#ifndef TCPCLIENT_H
#define TCPCLIENT_H

#include <string>
#include "ClientStream.h"

class TCPClient : public ClientStream {
public:
	TCPClient(const char *host, int port);
	TCPClient(int so, Type type);
	// Kopieren verbieten:
	TCPClient(const TCPClient&) = delete;
	TCPClient& operator=(const TCPClient&) = delete;
	virtual ~TCPClient();
	virtual void connect(const char *hostr, int port);
	virtual void close();
	virtual void readSelect(int timeout);
	virtual void prepareMessage();
	virtual void flushMessage();
	virtual std::string getRemoteAddr();

	virtual ssize_t read(void *buf, size_t count);
	virtual ssize_t write(const void *buf, size_t count);

	virtual bool isConnected() { return this->so >= 0; } ;

	virtual Type getType() { return this->type; }
private:
	int so;
	Type type;
};

#endif
