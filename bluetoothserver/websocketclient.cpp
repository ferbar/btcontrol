/*
 *  This file is part of btcontrol
 *
 *  WebSocket (RFC 6455) Transport für den Browser Client, siehe websocketclient.h
 */
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include <stdexcept>
#include <algorithm>

#include "websocketclient.h"
#include <boost/beast/core/detail/sha1.hpp>
#include "base64.h"
#include "utils.h"

#define TAG "WebSocketClient"

// max. größe von einem frame bzw. einer (zusammengesetzten) message die wir vom client annehmen
#define WS_MAX_MESSAGE 65536
#define WS_MAX_HEADER 8192


std::string WebSocketClient::acceptKey(const std::string &clientKey)
{
	boost::beast::detail::sha1_context sha;
	boost::beast::detail::init(sha);
	std::string tmp=clientKey + "258EAFA5-E914-47DA-95CA-C5AB0DC85B11";
	boost::beast::detail::update(sha, tmp.data(), tmp.size());
	uint8_t digest[boost::beast::detail::sha1_context::digest_size];
	boost::beast::detail::finish(sha, digest);
	return base64Encode(digest, sizeof(digest));
}

WebSocketClient::WebSocketClient(int so) : TCPClient(so, TCPClient::TCP)
{

}

/**
 * TCPClient::read (myRead) hat kein timeout -> vorher mit TCPClient::readSelect auf daten warten
 */
void WebSocketClient::rawRead(void *buf, size_t n)
{
	TCPClient::readSelect(cfg_tcpTimeout);
	TCPClient::read(buf, n);
}

void WebSocketClient::rawWrite(const void *buf, size_t n)
{
	const char *p=(const char *) buf;
	while(n > 0) {
		ssize_t rc=TCPClient::write(p, n);
		if(rc <= 0) {
			this->close();
			throw std::runtime_error("error writing data");
		}
		p+=rc;
		n-=rc;
	}
}

void WebSocketClient::handshake()
{
	DEBUGF("WebSocketClient::handshake() done");
	// request bis zur leerzeile lesen (byteweise, damit nichts von dem was danach kommt verschluckt wird)
	std::string req;
	while(req.size() < 4 || req.compare(req.size()-4, 4, "\r\n\r\n") != 0) {
		if(req.size() > WS_MAX_HEADER) throw std::runtime_error("http header too big");
		char c;
		this->rawRead(&c, 1);
		req+=c;
	}

	std::string key, origin, host;
	bool upgrade=false, connUpgrade=false, version13=false;
	size_t pos=req.find("\r\n");
	std::string requestLine=req.substr(0, pos);
	if(requestLine.compare(0, 4, "GET ") != 0) throw std::runtime_error("not a GET request");
	while(pos != std::string::npos && pos+2 < req.size()) {
		size_t end=req.find("\r\n", pos+2);
		std::string line=req.substr(pos+2, end-pos-2);
		pos=end;
		size_t colon=line.find(':');
		if(colon == std::string::npos) continue;
		std::string name=utils::lower(utils::trim(line.substr(0, colon)));
		std::string value=utils::trim(line.substr(colon+1));
		if(name == "sec-websocket-key") key=value;
		else if(name == "upgrade") upgrade=(utils::lower(value) == "websocket");
		else if(name == "connection") connUpgrade=(utils::lower(value).find("upgrade") != std::string::npos);
		else if(name == "sec-websocket-version") version13=(value == "13");
		else if(name == "origin") origin=value;
		else if(name == "host") host=value;
	}

	if(!upgrade || !connUpgrade || key.empty()) {
		const char *resp="HTTP/1.1 426 Upgrade Required\r\nUpgrade: websocket\r\nConnection: close\r\nContent-Length: 0\r\n\r\n";
		this->rawWrite(resp, strlen(resp));
		throw std::runtime_error("426 Upgrade Required");
	}
	if(!version13) {
		const char *resp="HTTP/1.1 400 Bad Request\r\nSec-WebSocket-Version: 13\r\nConnection: close\r\nContent-Length: 0\r\n\r\n";
		this->rawWrite(resp, strlen(resp));
		throw std::runtime_error("HTTP/1.1 400 Bad Request");
	}
	// Schutz gegen Cross-Site-WebSocket-Hijacking: jede x-beliebige Webseite im Browser könnte sonst
	// ws://<lok>:port öffnen und die Lok steuern. Origin (falls vorhanden) muss der Host sein der
	// auch die Seite ausgeliefert hat. (Native Apps schicken keinen Origin.)
	if(!origin.empty()) {
		std::string o=origin;
		size_t scheme=o.find("://");
		if(scheme != std::string::npos) o=o.substr(scheme+3);
		size_t slash=o.find('/');
		if(slash != std::string::npos) o=o.substr(0, slash);
		auto stripPort=[](const std::string &h) { size_t c=h.rfind(':'); return (c != std::string::npos && h.find(']') == std::string::npos) ? h.substr(0,c) : h; };
		if(utils::lower(stripPort(o)) != utils::lower(stripPort(host))) {
			const char *resp="HTTP/1.1 403 Forbidden\r\nConnection: close\r\nContent-Length: 0\r\n\r\n";
			this->rawWrite(resp, strlen(resp));
			throw std::runtime_error(utils::format("websocket: origin \"%s\" != host \"%s\" -> rejected", origin.c_str(), host.c_str()));
		}
	}
	std::string resp="HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Accept: "
		+ acceptKey(key) + "\r\n\r\n";
	this->rawWrite(resp.data(), resp.size());
	DEBUGF("WebSocketClient::handshake() done");
}

void WebSocketClient::sendFrame(unsigned char opcode, const char *data, size_t len)
{
	unsigned char header[10];
	size_t hlen=0;
	header[hlen++]=0x80 | opcode; // FIN, nicht fragmentiert; server->client nie maskiert
	if(len < 126) {
		header[hlen++]=len;
	} else if(len <= 0xffff) {
		header[hlen++]=126;
		header[hlen++]=len >> 8;
		header[hlen++]=len & 0xff;
	} else {
		header[hlen++]=127;
		for(int i=7; i >= 0; i--) header[hlen++]=(uint64_t)len >> (8*i);
	}
	// header + payload in einem write() damit kein extra tcp segment fürs header rausgeht
	std::string frame((char *) header, hlen);
	frame.append(data, len);
	this->rawWrite(frame.data(), frame.size());
}

/**
 * liest EIN frame (client -> server frames sind immer maskiert)
 */
void WebSocketClient::readFrame(Frame &frame)
{
	unsigned char h[2];
	this->rawRead(h, 2);
	frame.fin=h[0] & 0x80;
	frame.opcode=h[0] & 0x0f;
	if(h[0] & 0x70) throw std::runtime_error("websocket: RSV bits set (extensions not negotiated)");
	bool masked=h[1] & 0x80;
	uint64_t len=h[1] & 0x7f;
	if(len == 126) {
		unsigned char e[2];
		this->rawRead(e, 2);
		len=(e[0] << 8) | e[1];
	} else if(len == 127) {
		unsigned char e[8];
		this->rawRead(e, 8);
		len=0;
		for(int i=0; i < 8; i++) len=(len << 8) | e[i];
	}
	if(!masked) throw std::runtime_error("websocket: client frame not masked");
	if(len > WS_MAX_MESSAGE) {
		this->sendWSClose(1009, "message too big");
		throw std::runtime_error("websocket: frame too big");
	}
	unsigned char mask[4];
	this->rawRead(mask, 4);
	frame.payload.resize(len);
	if(len) this->rawRead(&frame.payload[0], len);
	for(size_t i=0; i < len; i++) frame.payload[i]^=mask[i & 3];
}

std::string WebSocketClient::readWSMessage(bool *isText)
{
	std::string msg;
	bool started=false, text=false;
	try {
		for(;;) {
			Frame f;
			this->readFrame(f);
			switch(f.opcode) {
				case 0x0: // continuation
					if(!started) throw std::runtime_error("websocket: unexpected continuation");
					break;
				case 0x1: // text
				case 0x2: // binary
					if(started) throw std::runtime_error("websocket: new message in fragmented message");
					started=true;
					text=(f.opcode == 0x1);
					break;
				case 0x8: // close: close frame zurück (status code echo) + zu
					try {
						this->sendFrame(0x8, f.payload.data(), std::min<size_t>(f.payload.size(), 2));
					} catch(...) {}
					this->close();
					throw std::runtime_error("websocket closed by peer");
				case 0x9: // ping -> pong mit selben daten (control frames sind nie fragmentiert, max 125 byte)
					if(f.payload.size() > 125 || !f.fin) throw std::runtime_error("websocket: invalid ping");
					this->sendFrame(0xA, f.payload.data(), f.payload.size());
					continue;
				case 0xA: // pong - ignorieren
					continue;
				default:
					throw std::runtime_error("websocket: invalid opcode");
			}
			msg+=f.payload;
			if(msg.size() > WS_MAX_MESSAGE) {
				this->sendWSClose(1009, "message too big");
				throw std::runtime_error("websocket: message too big");
			}
			if(f.fin) {
				if(isText) *isText=text;
				return msg;
			}
		}
	} catch(...) {
		this->close(); // schon zu -> harmlos
		throw;
	}
}

void WebSocketClient::sendWSText(const std::string &text)
{
	this->sendFrame(0x1, text.data(), text.size());
}

void WebSocketClient::sendWSClose(unsigned short code, const std::string &reason)
{
	if(!this->isConnected()) return;
	// reason: max 123 byte, muss utf-8 sein -> nur druckbares ascii
	std::string payload;
	payload+=(char)(code >> 8);
	payload+=(char)(code & 0xff);
	for(size_t i=0; i < reason.size() && payload.size() < 125; i++) {
		unsigned char c=reason[i];
		payload+=(c >= 0x20 && c < 0x7f) ? (char) c : '?';
	}
	this->sendFrame(0x8, payload.data(), payload.size());
	// nach sendWSClose wird eh immer exception geworfen
}
