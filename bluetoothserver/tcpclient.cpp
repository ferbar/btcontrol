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
#include <stdexcept>

// für setsockopt
#include <sys/types.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <unistd.h>

// für gethostbyname
#include <netdb.h>

// für getpeername
#include <arpa/inet.h>

#include <errno.h>

#include "utils.h"
#include "server.h"
#include "tcpclient.h"
#include "BTUtils.h"

#define TAG "TCPClient"

TCPClient::TCPClient(int so, Type type) : so(so), type(type) {
	NOTICEF("TCPClient::TCPClient(so: %d), remote addr: %s", this->so, this->getRemoteAddr().c_str());
}

TCPClient::TCPClient(const char *host, int port) : so(0), type(TCP) {
	NOTICEF("TCPClient::TCPClient(%s, %d)", host, port);
	this->connect(host, port);
}

void TCPClient::prepareMessage()
{
	int flag = 1;
	setsockopt(this->so, IPPROTO_TCP, TCP_CORK, (char *)&flag, sizeof(flag) ); // prepare message, stopsel rein
}

void TCPClient::flushMessage()
{
	int flag=0;
	setsockopt(this->so, IPPROTO_TCP, TCP_CORK, (char *)&flag, sizeof(flag) ); // message fertig, senden
}

/**
 * wartet bis daten daherkommen, macht exception wenn keine innerhalb von timeout gekommen sind
 */
void TCPClient::readSelect(int timeout)
{
	struct timeval t;
	fd_set set;
	t.tv_sec=timeout; t.tv_usec=0;
	FD_ZERO(&set); FD_SET(this->so,&set);
	int rc;
	if((rc=select(this->so+1, &set, NULL, NULL, &t)) <= 0) {
		if(rc != 0) {
			ERRORF("TCPClient::readSelect error in select(%d)=%d %s", this->so, rc, strerror(errno));
			throw std::runtime_error("error select");
		}
		ERRORF("TCPClient::readSelect timeout in select(%d)=%d timeout=%ds", this->so, rc, timeout);
		throw std::runtime_error("timeout reading cmd");
	}
}


/**
 * destruktor
 */
TCPClient::~TCPClient()
{
	ERRORF("TCPClient::~TCPClient so:%d",this->so);
	this->close();
}

void TCPClient::connect(const char *host, int port)
{
	DEBUGF("TCPClient::connect(%s:%d)", host, port);
	this->type=TCP;
	struct hostent *ServerHost;
	struct sockaddr_in socketAddr;
	bzero(&socketAddr,sizeof(socketAddr));

	ServerHost=gethostbyname(host);
	if(ServerHost == NULL) {
		throw std::runtime_error(utils::format("error resolving [%s]", host));
	}
	socketAddr.sin_family=ServerHost->h_addrtype;
	memcpy(&socketAddr.sin_addr,ServerHost->h_addr_list[0],sizeof(socketAddr.sin_addr)); 
	socketAddr.sin_port= htons(port);
	if ((so = socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0 )) == -1) {
		perror("socket()");
		throw std::runtime_error(utils::format("error creating socket (%s)", strerror(errno)));
	}
	if ( ::connect(so,  (struct sockaddr *)&socketAddr, sizeof(socketAddr))<0  ) {
		throw std::runtime_error(utils::format("error connecting to %s:%d.", host, port));
	}
}

void TCPClient::close() {
	DEBUGF("TCPClient::close so:%d",this->so);
	// wenn read einen fehler liefert wird der socket gleich zu gemacht
	if(this->so != -1) {
		::close(this->so);
		this->so=-1;
	}
}

std::string TCPClient::getRemoteAddr() {
	struct sockaddr_in addr;
	socklen_t addrlen=sizeof(addr);
	if(getsockname(this->so, (sockaddr*) &addr, &addrlen) == 0) {
		if(addr.sin_family == AF_INET) {
			struct sockaddr_in peeraddr;
			socklen_t peeraddrlen = sizeof(peeraddr);
			getpeername(this->so, (sockaddr*) &peeraddr, &peeraddrlen);
			std::string ret;
			ret.resize(INET_ADDRSTRLEN+1);
			inet_ntop(AF_INET, &(peeraddr.sin_addr), (char *) ret.c_str(), INET_ADDRSTRLEN);
			return ret;
#ifdef INCL_BT
		} else if(addr.sin_family == AF_BLUETOOTH) {
			return BTUtils::getRemoteAddr(this->so);
#endif
		} else {
			ERRORF("TCPClient::getRemoteAddr unknown family:%d", addr.sin_family);
			return "unknown";
		}
	}
	ERRORF("TCPClient::getRemoteAddr getsockname failed");
	return "";
}

ssize_t TCPClient::read(void *buf, size_t count) {
	try {
		return ::myRead(this->so, buf, count);
	} catch(...) {
		this->close();
		throw;
	}
}

ssize_t TCPClient::write(const void *buf, size_t count) {
	// return ::write(this->so, buf, count); << das macht SIGPIPE und beendet das programm wenn die gegenseite weg ist
	ssize_t rc = send(this->so, buf, count, MSG_NOSIGNAL);
	if(rc == -1) {
		int err = errno;
		if(err == EINTR) {
			ERRORF("TCPClient::write TODO: restart send");
		}
		this->close();
		// throw std::runtime_error(utils::format("TCPClient::write error: %d (%s)", err, strerror(err)));
		throw std::system_error(err, std::generic_category(), "TCPClient::write");
	}
	if(count != (size_t) rc) {
		this->close();
		throw std::runtime_error(utils::format("TCPClient::write TODO: retry send"));
	}
	return rc;
}
