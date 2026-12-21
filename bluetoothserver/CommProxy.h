#ifndef CommProxy_H
#define CommProxy_H

#include <string>
#include <map>
#include <set>
#include "Thread.h"
#include "ControlClientThread.h"

class ProxyClientThread;
struct lastStatus_t;

class AvahiPollThread : public Thread {
public:
	AvahiPollThread();
	~AvahiPollThread();
	void run();
	const char* which() { return "AvahiPollThread" ; };
private:
	std::string getLine();
	FILE* pipeStream=NULL;
	const char *pipePath=NULL;
	char *buffer = NULL;
};

const char *getBTServerRegisterPath();

/**
 * welche Loks (Hosts) sollen geproxied werden ("wanted") und welche ProxyClientThreads laufen gerade.
 * Alles hinter einem Mutex. Die ProxyClientThreads sind autodelete: sie löschen sich selbst und melden das
 * im Destruktor mit threadEnded() - dort wird bei Bedarf (host noch wanted) ein neuer Thread gestartet (= retry).
 */
class CommProxy {
public:
	CommProxy();
	~CommProxy();
	void enable();

	/// Commands an die angehängten Loks weiterleiten
	FBTCtlMessage proxyMessage(FBTCtlMessage &cmd);
	/// GETlOCOS von den geproxieten Loks:
	void addGetLocos(FBTCtlMessage &reply);

	void setLokStatus(FBTCtlMessage &reply);

	void stopAll();
	void stopAllnoLock();

	/// '+host': host merken, Thread starten falls keiner läuft
	void add(const std::string &host);
	/// '-host': host vergessen, laufenden Thread beenden (kein Neustart mehr)
	void remove(const std::string &host);
	/// nur vom ~ProxyClientThread aufrufen: austragen, und neu starten wenn der host noch wanted ist
	void threadEnded(ProxyClientThread *t);

	/**
	 * für jeden laufenden Thread aufrufen, dessen lokdef schon geladen ist (isInitialized()).
	 * Der Lock wird die ganze Zeit gehalten: der Zeiger ist nur innerhalb von f gültig (nicht merken!)
	 * und f darf keine ProxyRegistry Methode aufrufen (Deadlock).
	 */
	void forEachLocked(const std::function<void(const std::string &host_port, ProxyClientThread *)> &f);

	FBTCtlMessage getProxiedClients();
	
private:
	void startThread(const std::string &host_port, int attempt); // mutex muss gehalten werden
	// mutex für running und wanted
	Mutex mutex;
	/// laufende threads
	std::map<std::string, ProxyClientThread *> running;
	/// welche threads sollten laufen (werden über die pipe reingeschrieben und wieder rausgelöscht)
	std::set<std::string> wanted;
	/// war das letzte command ein _MULTI command?
	bool controlling_MULTI=false;
	int leadAddr=0;
	/// address -> host mapping nachdem commands (single oder multi gesendet wurden)
	std::map<int,std::string> proxiedAddr;
	/// der lauscht auf der pipe und wartet auf +/-hostname:port
	AvahiPollThread avahiPollThread;

	bool enabled=false;
};

extern CommProxy commProxy;

#endif
