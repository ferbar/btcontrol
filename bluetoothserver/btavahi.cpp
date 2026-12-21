/*
 *  This file is part of btcontrol
 *
 *  Hilfsprogramm für den btserver (Hub): sucht per Avahi/zeroconf andere btcontrol Loks und meldet sie
 *  über die Pipe /run/user/1000/btserverregister_client (siehe CommProxy.cpp, AvahiPollThread):
 *      +ip:port    Lok ist aufgetaucht -> der Hub verbindet sich
 *      -ip:port    Lok ist verschwunden -> der Hub verbindet sich nicht mehr
 *  Der btserver selbst braucht dadurch kein Avahi (läuft auch auf dem ESP32 / ohne libavahi).
 *
 *  build: g++ -o btavahi btavahi.cpp -lavahi-client -lavahi-common     (debian: libavahi-client-dev)
 *  run:   ./btavahi [-p pipe] [-t service type] [-r sekunden] [-l] [-n]
 *     -p  Pipe (default /run/user/1000/btserverregister_client)
 *     -t  service type (default _btcontrol._tcp)
 *     -r  alle n Sekunden alle bekannten Loks nochmal melden (default 30, 0=aus). Der Server ignoriert doppelte "+",
 *         so findet er die Loks auch nach einem Neustart wieder (der Inhalt der Pipe geht dabei verloren).
 *     -l  auch Dienste von diesem Rechner melden (default: nicht, sonst verbindet sich der Hub mit sich selbst)
 *     -n  Testmodus: Zeilen auf stdout statt in die Pipe schreiben
 *
 *  Es wird die IPv4 Adresse gemeldet (nicht der Hostname): kein mDNS-Lookup im Server nötig. Für "-" merken wir uns welche
 *  Zeile wir zu einem Dienst geschickt haben (beim Remove kennt avahi nur den Namen). Gleicher Dienst über mehrere
 *  Interfaces (wlan + eth, verschiedene IPs) wird nur einmal gemeldet. Ein "-" kommt nur bei goodbye/TTL-Ablauf, bricht eine Lok einfach
 *  ab dauert das -> die Verbindung (PING) im Hub entscheidet, das "-" ist nur ein Hinweis.
 *
 *  Alle Callbacks laufen im main thread (AvahiSimplePoll), kein locking nötig. Der Daemon kann jederzeit verschwinden/neu
 *  starten (AVAHI_CLIENT_NO_FAIL + neuer client).
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <signal.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <time.h>
#include <sys/stat.h>
#include <string>
#include <map>
#include <utility>

#include <avahi-client/client.h>
#include <avahi-client/lookup.h>
#include <avahi-common/simple-watch.h>
#include <avahi-common/malloc.h>
#include <avahi-common/error.h>

#include "CommProxy.h"

static AvahiSimplePoll *simplePoll=NULL;
static AvahiClient *client=NULL;
static AvahiServiceBrowser *browser=NULL;
static const char *serviceType="_btcontrol._tcp";
static const char *pipePath=getBTServerRegisterPath();
static int refreshSeconds=30;
static bool includeLocal=false;
static bool dryRun=false;
static volatile sig_atomic_t quit=0;
static bool restartClient=false;   // daemon weg -> client neu anlegen (nicht direkt im callback)

typedef std::pair<std::string, AvahiIfIndex> ServiceKey;      // avahi service name + interface
static std::map<ServiceKey, std::string> services;            // alles was avahi kennt: key -> "ip:port"
static std::map<std::string, std::string> active;             // service name -> "ip:port" das wir dem Server gemeldet haben

static int pipeFd=-1;

/// schreibt eine Zeile in die Pipe. Fehler (Pipe/Verzeichnis fehlt) sind nicht fatal: beim nächsten Mal nochmal probieren
static void emit(char sign, const std::string &target)
{
	fprintf(stderr, "emit %s\n", target.c_str());
	std::string line=std::string(1, sign) + target + "\n";
	if(dryRun) {
		fputs(line.c_str(), stdout);
		return;
	}
	if(pipeFd == -1) {
		mkfifo(pipePath, 0666);   // wie der Server, falls wir vor ihm da sind (EEXIST ist ok)
		// O_RDWR: öffnen blockiert nicht und wir bekommen nie EPIPE, auch wenn der Server (noch) nicht liest
		pipeFd=open(pipePath, O_RDWR | O_NONBLOCK);
		if(pipeFd == -1) {
			fprintf(stderr, "open %s: %s (%s verworfen)\n", pipePath, strerror(errno), line.substr(0, line.size()-1).c_str());
			return;
		}
	}
	// eine Zeile < PIPE_BUF wird atomar geschrieben
	if(write(pipeFd, line.data(), line.size()) != (ssize_t) line.size()) {
		fprintf(stderr, "write %s: %s (%s verworfen)\n", pipePath, strerror(errno), line.substr(0, line.size()-1).c_str());
	}
}

/// Eine Lok ist evtl. über mehrere Interfaces (wlan + eth) mit verschiedenen IPs erreichbar. Gemeldet wird pro Dienstname
/// genau eine Adresse (die vom niedrigsten Interface), sonst würde sich der Hub mehrfach mit derselben Lok verbinden.
static void reconcile(const std::string &name)
{
	std::string want;
	// services ist nach (name, interface) sortiert -> erster Treffer = niedrigstes interface
	auto it=services.lower_bound(ServiceKey(name, 0));
	if(it != services.end() && it->first.first == name) {
		want=it->second;
	}
	auto cur=active.find(name);
	if(cur != active.end()) {
		if(cur->second == want) {
			return;   // unverändert
		}
		emit('-', cur->second);
		active.erase(cur);
	}
	if(!want.empty()) {
		active[name]=want;
		emit('+', want);
	}
}

static void resolveCallback(AvahiServiceResolver *r, AvahiIfIndex interface, AvahiProtocol protocol, AvahiResolverEvent event,
	const char *name, const char *type, const char *domain, const char *host_name, const AvahiAddress *address,
	uint16_t port, AvahiStringList *txt, AvahiLookupResultFlags flags, void *userdata)
{
	switch(event) {
		case AVAHI_RESOLVER_FAILURE:
			fprintf(stderr, "resolve '%s' failed: %s\n", name, avahi_strerror(avahi_client_errno(avahi_service_resolver_get_client(r))));
			break;
		case AVAHI_RESOLVER_FOUND: {
			fprintf(stderr, "found '%s'\n", name);
			// LOCAL = vom avahi-daemon auf diesem Rechner veröffentlicht -> das sind wir selbst
			if((flags & AVAHI_LOOKUP_RESULT_LOCAL) && !includeLocal) {
				fprintf(stderr, "skipping lokal\n");
				break;
			}
			char addr[AVAHI_ADDRESS_STR_MAX];
			avahi_address_snprint(addr, sizeof(addr), address);
			services[ServiceKey(name, interface)]=std::string(addr) + ":" + std::to_string(port);
			reconcile(name);
			break;
		}
	}
	avahi_service_resolver_free(r);   // einmaliges resolve, danach freigeben
}

static void browseCallback(AvahiServiceBrowser *b, AvahiIfIndex interface, AvahiProtocol protocol, AvahiBrowserEvent event,
	const char *name, const char *type, const char *domain, AvahiLookupResultFlags flags, void *userdata)
{
	switch(event) {
		case AVAHI_BROWSER_NEW:
			// der resolver gehört dem client, wird im resolveCallback freigegeben
			if(!avahi_service_resolver_new(client, interface, protocol, name, type, domain, AVAHI_PROTO_INET, (AvahiLookupFlags) 0, resolveCallback, NULL)) {
				fprintf(stderr, "resolver_new '%s': %s\n", name, avahi_strerror(avahi_client_errno(client)));
			}
			break;
		case AVAHI_BROWSER_REMOVE:
			services.erase(ServiceKey(name, interface));
			reconcile(name);
			break;
		case AVAHI_BROWSER_FAILURE:
			fprintf(stderr, "browser failure: %s\n", avahi_strerror(avahi_client_errno(avahi_service_browser_get_client(b))));
			break;
		case AVAHI_BROWSER_CACHE_EXHAUSTED:
		case AVAHI_BROWSER_ALL_FOR_NOW:
			break;
	}
}

static void clientCallback(AvahiClient *c, AvahiClientState state, void *userdata)
{
	switch(state) {
		case AVAHI_CLIENT_S_RUNNING:
			fprintf(stderr, "avahi-daemon läuft, suche '%s'\n", serviceType);
			if(!browser) {
				browser=avahi_service_browser_new(c, AVAHI_IF_UNSPEC, AVAHI_PROTO_INET, serviceType, NULL, (AvahiLookupFlags) 0, browseCallback, NULL);
				if(!browser) fprintf(stderr, "browser_new: %s\n", avahi_strerror(avahi_client_errno(c)));
			}
			break;
		case AVAHI_CLIENT_FAILURE:
			// z.B. daemon beendet (AVAHI_ERR_DISCONNECTED): client + browser wegwerfen und neu anlegen
			fprintf(stderr, "client failure: %s\n", avahi_strerror(avahi_client_errno(c)));
			restartClient=true;
			break;
		case AVAHI_CLIENT_S_REGISTERING:
		case AVAHI_CLIENT_S_COLLISION:
			break;
		case AVAHI_CLIENT_CONNECTING:
			fprintf(stderr, "warte auf avahi-daemon ...\n");
			break;
	}
}

static void startClient()
{
	if(browser) { avahi_service_browser_free(browser); browser=NULL; }
	if(client) { avahi_client_free(client); client=NULL; }
	// Merkliste verwerfen ohne "-" zu schicken: der Daemon war nur kurz weg, die Loks sind (vermutlich) noch da und
	// der Browser meldet sie gleich wieder neu (der Server ignoriert doppelte "+"). Ob wirklich eine weg ist merkt der Hub per PING.
	services.clear();
	active.clear();
	int err=0;
	// NO_FAIL: auch ohne laufenden daemon anlegen, es kommt dann CONNECTING -> S_RUNNING sobald er da ist
	client=avahi_client_new(avahi_simple_poll_get(simplePoll), AVAHI_CLIENT_NO_FAIL, clientCallback, NULL, &err);
	if(!client) fprintf(stderr, "client_new: %s\n", avahi_strerror(err));
}

static void usage(const char *prog)
{
	fprintf(stderr, "usage: %s [-p pipe] [-t service type] [-r sekunden] [-l] [-n]\n"
		"  -p pipe     default %s\n  -t type     default %s\n"
		"  -r sek      alle bekannten Loks erneut melden (default %d, 0=aus)\n"
		"  -l          auch Dienste dieses Rechners melden\n  -n          Zeilen auf stdout statt in die Pipe\n",
		prog, pipePath, serviceType, refreshSeconds);
}

int main(int argc, char **argv)
{
	int c;
	while((c=getopt(argc, argv, "p:t:r:lnh")) != -1) {
		switch(c) {
			case 'p': pipePath=optarg; break;
			case 't': serviceType=optarg; break;
			case 'r': refreshSeconds=atoi(optarg); break;
			case 'l': includeLocal=true; break;
			case 'n': dryRun=true; break;
			default: usage(argv[0]); return c == 'h' ? 0 : 1;
		}
	}
	setvbuf(stdout, NULL, _IOLBF, 0);   // zeilenweise ausgeben, auch in Pipe/Datei
	signal(SIGINT, [](int) { quit=1; });
	signal(SIGTERM, [](int) { quit=1; });
	signal(SIGPIPE, SIG_IGN);

	simplePoll=avahi_simple_poll_new();
	if(!simplePoll) { fprintf(stderr, "simple_poll_new failed\n"); return 1; }
	startClient();

	time_t nextRefresh=time(NULL) + refreshSeconds;
	while(!quit) {
		if(avahi_simple_poll_iterate(simplePoll, 500) != 0) break;   // timeout damit quit/restartClient/refresh geprüft werden
		if(restartClient) {
			restartClient=false;
			startClient();
		}
		if(refreshSeconds > 0 && time(NULL) >= nextRefresh) {
			nextRefresh=time(NULL) + refreshSeconds;
			for(auto &a : active) {
				emit('+', a.second);
			}
		}
	}

	if(browser) avahi_service_browser_free(browser);
	if(client) avahi_client_free(client);
	avahi_simple_poll_free(simplePoll);
	if(pipeFd != -1) close(pipeFd);
	return 0;
}
