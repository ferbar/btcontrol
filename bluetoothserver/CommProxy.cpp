#include <atomic>
#include <assert.h>

// für mkfifo
#include <sys/types.h>
#include <sys/stat.h>
// für unlink
#include <unistd.h>
#include <fcntl.h>
#include <sys/stat.h>

#include <cxxabi.h>

#include "CommProxy.h"
#include "Hardware.h"
#include "utils.h"
#include "clientthread.h"

#define TAG "CommProxy"

#ifdef BTAVAHI
extern std::atomic<int> activeClients;
#else
CommProxy commProxy;
std::atomic<int> activeClients{0};
#endif

/**
 * zuerst schaun obs /run/btcontrol/ gibt dann dort, sonst im /tmp
 */
const char *getBTServerRegisterPath()
{
	const char *cf="/run/btcontrol/";
	struct stat buf;
	if(stat(cf, &buf) == 0) {
		return "/run/btcontrol/btserverregister_client";
	}
	return "/tmp/btserverregister_client";
}

class ProxyClientThread : public ControlClientThread {
public:

	ProxyClientThread(const std::string &host, int port, int attempt) : ControlClientThread(true), host(host), port(port), attempt(attempt) {
		activeClients++;
	};

	// die ProxyClient Lok ist rausgeflogen. Wird nur vom Thread selber aufgerufen
	~ProxyClientThread() {
		DEBUGF("ProxyClientThread::~ProxyClientThread()");
		activeClients--;
	};

	void run() {
		try {
			try {
				TCPClient *client=new TCPClient(this->host.c_str(), this->port);
				this->protocol.begin(client, true );
				this->updateLocos(); // schreibt das GETLOCOS in die queue, machts wenn verbunden
				ControlClientThread::run();
			} catch(std::runtime_error &e) {
				DEBUGF("ProxyClientThread::[%0x] runtime_error \"%s\"", this->getId(), e.what());
				commProxy.threadEnded(this); // restart thread
			}
// es sollte nur vom CommProxy ein pthread_cancel kommen und der macht selbst ein stop auf alle loks, das __forced_unwind kann aus ControlClientThread::run() oder threadEnded kommen
		} catch (abi::__forced_unwind&) {
			DEBUGF("ProxyClientThread::[%0x] force_unwind (pthread_cancel)", this->getId());
			this->initialized=false; // damit das threadEnd nix mehr tut ausser löschen
			commProxy.threadEnded(this);
			throw;
		}
	}

	void updateLocos() {
		DEBUGF("ProxyClientThread::updateLocos()");
		FBTCtlMessage cmd(messageTypeID("GETLOCOS"));
		this->query(cmd,[this](FBTCtlMessage &reply) {
			DEBUGF("updateLocos() GETLOCOS_REPLY");
			if(reply.isType("GETLOCOS_REPLY")) {
				this->initLokdef(reply);
			} else {
				ERRORF("invalid reply received");
				abort();
			}
			this->initialized=true;
			DEBUGF("ProxyClientThread::updateLocos() initialized");
		}
		);
	};
	bool isInitialized() { return this->initialized; };
	std::atomic<bool> initialized{false};
	int getNextAttempt() { return this->attempt+1; };
private:
	std::string host;
	int port;
	int attempt;
};

CommProxy::CommProxy() {
}

void CommProxy::enable() {
	this->enabled = true;
	avahiPollThread.start();
}

CommProxy::~CommProxy() {
	DEBUGF("CommProxy::~CommProxy()");
	Lock lock(this->mutex); // warten bis *this nimma benötigt wird
	this->wanted.clear();
	// cleanup: eigentlich isses unnedich aber fürs valgrind ....
	if(avahiPollThread.isRunning()) {
		avahiPollThread.cancel(true);
	}
	this->stopAllnoLock();

	DEBUGF("CommProxy::~CommProxy() sending pthread_cancel");
	bool sentCancel=false;
	for(auto item : this->running) {
		ProxyClientThread *t=item.second;
		t->cancel(false); // die sind detached, wir warten nicht
		sentCancel=true;
	}
	lock.unlock();
	if(sentCancel) {
		for(int i=0; i < 10 && activeClients > 0 ; i++) {
			DEBUGF("CommProxy::~CommProxy() waiting for proxyClient threads to terminate (active: %d, waiting: %d)", activeClients.load(), i);
			sleep(1);
		}
	}
}

void CommProxy::stopAll()
{
	Lock lock(this->mutex); // warten bis *this nimma benötigt wird
	this->stopAllnoLock();
}

void CommProxy::stopAllnoLock()
{
	for(auto item : this->running) {
		ProxyClientThread *t=item.second;
		if(t->isInitialized() && t->lokdef[0].currspeed > 0 && t->protocol.client->isConnected()) {
			DEBUGF("CommProxy::~CommProxy() stopping & waiting for addr: %d", t->lokdef[0].addr);
			FBTCtlMessage stopCmd(messageTypeID("STOP"));
			stopCmd["addr"]=t->lokdef[0].addr;
			t->queryWaitReply(stopCmd, 1);
			// wird über status_reply auf 0 gesetzt: t->lokdef[0].currspeed=0; endThread kommt dann auch nicht auf die idee nocheinmal stop zu senden
		}
	}
}

/**
 * !!! es gibt keinen check ob einer nur eine lok steuert und ein anderer mit MULTI mehrere loks !!!
 * wenn die message an eine remote lok weitergeproxied werden kommt die geschwindigkeit nur verzögert zurück
 * wenn MULTI ohne lokale lok gestartet wird funktioniert die geschwindigkeit nicht (das macht aber auch ned viel sinn)
 */
FBTCtlMessage CommProxy::proxyMessage(FBTCtlMessage &cmd)
{
	if(!this->enabled) {
		return FBTCtlMessage();
	}
	// einzelne lok ACC BREAK STOP DIR GETLOCOS GETFUNCTIONS POM POMBIT 
	DEBUGF("CommProxy::proxyMessage");
	cmd.dump();
	if(cmd.isType("PING")) {
		// ping macht der ControlClientThread von alleine
		//DEBUGF("skipping PING");
	} else if(cmd.isType("GETIMAGE")) {
		// ignorieren, nix tun bilder nur von lokal laden
		DEBUGF("skipping GETIMAGE");
	} else if(cmd.isType("GETLOCOS")) {
		// im clientthread wird bei GETLOCOS proxy.addGetLocos aufgerufen
		DEBUGF("skipping GETLOCOS");
#warning todo: BT* brauch ma im proxy a ned
	} else if(cmd.hasKey("addr") && cmd["addr"].getType() == MessageLayout::INT) { // BTPUSH hat auch "addr" aber nicht int
		int addr=cmd["addr"].getIntVal();
		Lock lock(this->mutex);
		if(cmd.isType("GETFUNCTIONS") || cmd.isType("POM") ) { // die commands sollen nicht MULTI abschalten
		} else {
			this->proxiedAddr.clear();
		}
		for(auto it=this->running.begin(); it != this->running.end(); ++it) {
			ProxyClientThread *t=it->second;
			if(!t->initialized) continue;
			if(t->lokdef[0].addr == addr) {
				DEBUGF("asking %p", (void*) t);
				// lock.unlock(); !!!!!!!!!!!! solang wir auf die antwort warten ist running und wanted gelockt!
				// 1 == timeout
				FBTCtlMessage reply = t->queryWaitReply(cmd, 1);
				if(cmd.isType("GETFUNCTIONS")) {
					// erstes init beim connect:
					t->lokdef[0].nFunc=reply["info"].getArraySize();
				} else if(cmd.isType("POM") ) {
				} else {
					this->controlling_MULTI=false; //sollte nur bei ACC BREAK STROP DIR gesetzt werden
					this->proxiedAddr[addr]=it->first;
				}
				return reply;

			}
		}
		// message weitergeleitet, lokal nix mehr tun
	} else if(cmd.hasKey("list")) {
		this->controlling_MULTI=true;
		this->proxiedAddr.clear();
		FBTCtlMessage &list=cmd["list"];
		this->forEachLocked([this, &list, &cmd](const std::string &host_port, ProxyClientThread *t) {
			for(auto it=list.begin(); it != list.end(); ++it) {
				if(t->lokdef[0].addr == it->operator[]("addr").getIntVal()) {
					this->proxiedAddr[t->lokdef[0].addr]=host_port;
					FBTCtlMessage proxiedCmd=cmd.deepCopy();
					FBTCtlMessage newAddrList;
					newAddrList[0]["addr"]=t->lokdef[0].addr;
					proxiedCmd["list"]=newAddrList;
					DEBUGF("sending MULTI command to %p (addr:%d)", t, t->lokdef[0].addr);
					proxiedCmd.dump();
					t->query(proxiedCmd);
					list.erase(it);
					break;                 // eine Lok pro Thread, danach ist *it* ungültig
				}
			}
		});
		if(list.getArraySize() > 0) {
			this->leadAddr=list[0]["addr"].getIntVal();
		} else {
			// TODO: vielleicht richten wir das irgendwann mal ...
			throw std::runtime_error("Error: bei mehrfachsteuerung muss die lokale lok immer dabei sein");
		}
	}
	return FBTCtlMessage();
}

/**
 * wird beim verarbeiten der commands beim GETLOCOS vorm senden aufgerufen
 */
void CommProxy::addGetLocos(FBTCtlMessage &reply)
{
	if(!this->enabled) {
		return;
	}
	int i=reply["info"].getArraySize();
	this->forEachLocked([&i,&reply](const std::string &host_port, ProxyClientThread *t) {
		int j=0;
		reply["info"][i]["addr"]=t->lokdef[j].addr;
		reply["info"][i]["name"]=t->lokdef[j].name;
		reply["info"][i]["imgname"]=t->lokdef[j].imgname;
		if(t->lokdef[j].currspeed==0) {
			reply["info"][i]["speed"]=t->lokdef[j].currdir;
		} else {
			reply["info"][i]["speed"]=t->lokdef[j].currspeed * t->lokdef[j].currdir;
		}
		int func=0;
		for(int f=0; f < t->lokdef[j].nFunc; f++) {
			if(t->lokdef[j].func[f].ison)
				func |= 1 << f;
		}
		reply["info"][i]["functions"]=func;
		i++;
		j++;
	});

}

/// i ... read from
void setLokStatus1(FBTCtlMessage &reply, int addPosition, int addr, const std::vector<lokdef_t> lokdef, int i, lokdef_t *funcLokdef)
{
	int func=0;
	for(int j=0; j < funcLokdef->nFunc; j++) {
		if(funcLokdef->func[j].ison)
			func |= 1 << j;
	}

/*
	lastStatus[i].currspeed=lokdef[i].currspeed;
	lastStatus[i].func=func;
	lastStatus[i].dir=lokdef[i].currdir;
*/
	int n=addPosition;
	reply["info"][n]["addr"]=addr;
	int speed=lokdef[i].currspeed;
	int dir=lokdef[i].currdir;
	if(speed==0) {
		reply["info"][n]["speed"]=dir;
	} else {
		reply["info"][n]["speed"]=speed*dir;
	}
	//NOTICEF("setLokStatus1 speed=%d dir=%d nFunc=%d func=%#0x", speed, dir, funcLokdef->nFunc, func);
	reply["info"][n]["functions"]=func;
}

void CommProxy::setLokStatus(FBTCtlMessage &reply)
{
	if(!this->enabled) {
		return;
	}

	int n=reply["info"].getArraySize();

#warning TODO: beim 1. mal alle senden, sonst nur änderungen

	// wenn xxx_MULTI gesendet wird dann antworten wir mit der geschwindigkeit von der lokalen lok
	if(this->controlling_MULTI) {
		Lock lock_proxiedAddr(this->mutex);
		for(const auto &pair : this->proxiedAddr) {
			// check ob die nicht schon ausgeflogen sind, nur zur sicherheit ...
			int addr=pair.first;
			const std::string &host_port=pair.second;
			auto it = this->running.find(host_port);
			if(it != this->running.end()) {
				ProxyClientThread *t=it->second;
				DEBUGF("setLokStatus1 setting [%d] addr=%d leadAddr=%d", n, addr, this->leadAddr);
				setLokStatus1(reply, n, addr, ::lokdef, /*addrindex im lokdef*/ getAddrIndex(this->leadAddr), /* lokdef*/ &t->lokdef[0]);
				n++;
			}
		}
	} else { // einzelne lok steuern
		// welcher thread isses? wenn die lokale lok gesteuert wird dann ist proxiedAddr eh leer
		Lock lock_proxiedAddr(this->mutex);
		if(this->proxiedAddr.size() == 0) {
			//DEBUGF("CommProxy::setLokStatus keine geproxiete lok");
		} else if(this->proxiedAddr.size() == 1) {
			int addr=this->proxiedAddr.begin()->first;
			ProxyClientThread *t=this->running.at(this->proxiedAddr.begin()->second);
			//DEBUGF("setLokStatus1 addr=%d, host=%s, t=%p", addr , this->proxiedAddr.begin()->second.c_str(), t);
			//DEBUGF("              initialized=%d",  t->isInitialized());
			if(t && t->isInitialized()) {
				setLokStatus1(reply, n, addr, t->lokdef, 0, &t->lokdef[0]);
			} else {
				DEBUGF("proxy %s null / not initialized", this->proxiedAddr.begin()->second.c_str());
			}
		} else {
			ERRORF("CommProxy::setLokStatus controlling single and this->proxiedAddr.size() > 1");
		}
	}
}

AvahiPollThread::AvahiPollThread() : pipePath(getBTServerRegisterPath())
{
	DEBUGF("AvahiPollThread::AvahiPollThread() path=%s", this->pipePath);
}

AvahiPollThread::~AvahiPollThread()
{
	DEBUGF("AvahiPollThread::~AvahiPollThread()");
	free(buffer);
	if(pipeStream) {
	    fclose(pipeStream);
    	unlink(pipePath);
		pipeStream=NULL;
	}
}

// drauf warten dass sich im avahi neue _btcontrol._tcp loks auftauchen
void AvahiPollThread::run() {
	mkfifo(this->pipePath, 0666);
	int fd = open(this->pipePath, O_RDWR);
	if(fd == -1) {
        throw std::runtime_error("Error opening pipe!");
    }
	pipeStream = fdopen(fd, "r");
	size_t len = 0;
	// buffer is malloced und wird im ~ gelöscht
	while (getline(&buffer, &len, pipeStream) != -1) { // exit via pthread_cancel
		std::string host = buffer;
		if(!host.empty() && host.back() == '\n') { // \n am ende löschen
            host.pop_back();
        }
		try {
			if(host.size() > 1) {
				if(host[0]=='+') {
					commProxy.add(host.substr(1));
				} else if(host[0]=='-') {
					commProxy.remove(host.substr(1));
				} else {
					DEBUGF("AvahiPollThread::run: invalid line [%s]", host.c_str());
				}
			} else {
				DEBUGF("AvahiPollThread::run: empty line");
			}
		} catch(std::exception &e) {
	        ERRORF("AvahiPollThread::run() exception \"%s\" - add proxy client [%s] aborted", e.what(), host.c_str());
		}
	}
}

void CommProxy::add(const std::string &host_port)
{
	DEBUGF("CommProxy::add(%s)", host_port.c_str());
	Lock lock(this->mutex);
	if(this->wanted.count(host_port) > 0) {
		DEBUGF("CommProxy::add key schon vorhanden");
		return;
	}
	this->wanted.insert(host_port);
	if(this->running.count(host_port) == 0) {
		this->startThread(host_port, 0);
	}
}

void CommProxy::remove(const std::string &host_port)
{
	DEBUGF("CommProxy::remove(%s)", host_port.c_str());
	Lock lock(this->mutex);
	this->wanted.erase(host_port);
	/* für den fall dass es noch einen verbundenen client gibt löschen wir den nicht raus. client bricht sowieso mit connection error ab. wenn der host nicht mehr im wanted steht wird er nicht neu gestartet.
	auto it=this->running.find(host_port);
	if(it != this->running.end()) {
		// autodelete thread -> nicht joinen. ~ProxyClientThread -> threadEnded() startet nicht neu weil host nicht mehr wanted
		it->second->cancel(false);
	}
	*/
}

/**
 * wird nur aus dem thread destructor heraus aufgerufen -> kein delete!
 */
void CommProxy::threadEnded(ProxyClientThread *t)
{
	DEBUGF("CommProxy::threadEnded(%0x)", t->getId());
	Lock lock(this->mutex);
	// thread in der liste suchen
	for(auto it=this->running.begin(); it != this->running.end(); ++it) {
		if(it->second != t) continue;
		const std::string host_port=it->first; // Kopie: nach erase() ist der Key weg
		this->running.erase(it);
		// wenn t.isconnected dann auch lokal das stop schicken
		// wenn t schon initialisiert ist speed > 0 dann lokale lok und alle anderen loks stoppen
		if(t->isInitialized() && t->lokdef[0].currspeed > 0) {
			t->initialized=false;
			if(this->controlling_MULTI && this->leadAddr) {
				DEBUGF("CommProxy::threadEnded stopping local addr %d", this->leadAddr);
				lokdef[getAddrIndex(this->leadAddr)].currspeed=0;
				hardware->sendLoco(getAddrIndex(this->leadAddr), false);
			}
			for(auto item : this->running) {
				ProxyClientThread *p=item.second;
				if(p == t) continue;
				if(!p->isInitialized()) continue;
				DEBUGF("CommProxy::threadEnded stopping addr: %d", p->lokdef[0].addr);
				FBTCtlMessage stopCmd(messageTypeID("STOP"));
				stopCmd["addr"]=p->lokdef[0].addr;
				p->query(stopCmd);
			}
		}
		if(this->wanted.count(host_port)) {
			NOTICEF("restarting thread %s, sleep: %d", host_port.c_str(), MIN(t->getNextAttempt(),20));
			this->running["deleted-"+host_port]=t; // thread als nicht initialisiert noch zwischenspeichern damit der beim beenden das pthread_cancel krigt

			lock.unlock(); // vorm sleep sollt das nicht gelockt sein...
			sleep(MIN(t->getNextAttempt(), 20));
			lock.lock();
			try {
				this->startThread(host_port, t->getNextAttempt());
			} catch(const std::exception &e) { // kommt aus einem destruktor -> darf nichts werfen (std::terminate)
				ERRORF("restart of proxy client %s failed: %s", host_port.c_str(), e.what());
			}
			this->running.erase(std::string("deleted-")+host_port); // jetzt wirklich aus der liste löschen
		}
		// erst wenn der thead fertig ist aus der liste löschen
		return;
	}
}

void CommProxy::forEachLocked(const std::function<void(const std::string&, ProxyClientThread *)> &f)
{
	Lock lock(this->mutex);
	for(auto &e : this->running) {
		if(!e.second->isInitialized()) continue; // lokdef noch nicht geladen
		f(e.first, e.second);
	}
}

void CommProxy::startThread(const std::string &host_port, int attempt)
{
	int port;
	std::string host;
	std::tie(host, port) = splitHostPort(host_port);
	DEBUGF("CommProxy::startThread(%s, %d, %d)", host.c_str(), port, attempt);
	assert(this->mutex.isLocked());
	ProxyClientThread *t=new ProxyClientThread(host, port, attempt); // ControlClientThread(true) = autodelete
	this->running[host_port]=t;
	try {
		t->start();
	} catch(...) { // pthread_create fehlgeschlagen (zuwenig speicher ...)
		ERRORF("CommProxy::startThread failed");
		this->running.erase(host);
		delete t; // der thread ist nie gelaufen -> ~ProxyClientThread darf threadEnded() nicht aufrufen (deadlock), siehe "started"
		throw;
	}
}

FBTCtlMessage CommProxy::getProxiedClients()
{
	FBTCtlMessage reply(messageTypeID("BTSCAN_REPLY"));
	int n=0;
	reply["info"]=FBTCtlMessage(MessageLayout::ARRAY); // feld anlegen damits immer da ist
	this->forEachLocked([&n, &reply](const std::string &host_port, ProxyClientThread *t) {
		reply["info"][n]["addr"]=host_port;
		reply["info"][n]["name"]=host_port;
		n++;
	} );
	return reply;
}
