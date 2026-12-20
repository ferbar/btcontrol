#include <stdio.h>
#ifdef ESP_PLATFORM
// am ESP32 geht das std::stoi sonst ned: - muss vorm utils.h includet sein
#define _GLIBCXX_USE_C99 1
#endif
//#include <stdexcept>
//#include <sstream>
#include <assert.h>
#include <iostream>
#include <memory>
#include <stdarg.h>
#include <cctype>
#include <algorithm>
#include <string.h>

#include "Thread.h"
#include "utils.h"

#ifdef HAVE_EXECINFO
// fürs backtrace:
#include <execinfo.h>
// fürs demangle:
#include <cxxabi.h>
#endif

#include <sys/types.h>
#include <sys/stat.h>
#include <unistd.h>

// dirname
#include <libgen.h>

// intptr_t
#include <inttypes.h>

#ifdef ESP_PLATFORM
// fürs Serial
#include <Arduino.h>
#include "config.h"
#endif

#ifdef SYSLOG_SERVER
#include <Syslog.h>
#include <WiFiUdp.h>
#if not defined SYSLOG_PORT
#define SYSLOG_PORT 514
#endif
WiFiUDP udpClient;
Syslog syslog(udpClient, SYSLOG_PROTO_IETF);
#endif

#define TAG "utils"

namespace utils {
	utils::Log log;
};

const std::string NOT_SET="__NOT_SET";

Config config;

Config::Config() {

}

void Config::init(const std::string &confFilename) {
	std::string data=readFile(confFilename);
	std::istringstream f(data);
	std::string line;    
	while (std::getline(f, line)) {
		std::string key, value;
		size_t komma=line.find_first_of('=');
		if(komma != std::string::npos) {
			key=line.substr(0,komma);
			value=line.substr(komma+1);
			key=utils::trim(key);
			value=utils::trim(value);
		} else {
			key=line;
			value="";
		}
		this->data.insert( std::pair<std::string, std::string>(key, value) );
	}
}

const std::string Config::get(const std::string key) {
	try {
		std::multimap<std::string, std::string>::const_iterator it = this->data.find(key);
		if(it == this->end()) { // raspi 20161004 macht keine exception wenn nicht gefunden
			return NOT_SET;
		}
		return it->second;
	} catch(std::out_of_range &e) {
		throw std::out_of_range("key " + key + " not found");
	}
}

int utils::stoi(const std::string &in)	{
	if(in == NOT_SET) {
		throw std::runtime_error("NOT SET");
	}
#if __cplusplus > 199711L
	size_t end=0;
	int ret=std::stoi(in, &end, 0);
	if(end != in.length()) {
#else
	char *endp=NULL;
	int ret=::strtol(in.c_str(), &endp, 0);
	if(endp != NULL) {
#endif
		throw std::runtime_error("error converting number");
	}
	return ret;
}

bool utils::startsWith(const std::string &str, const std::string &with) {
	return str.find(with) == 0;
}

bool utils::startsWith(const std::string &str, const char *with) {
	size_t len=strlen(with);
	// if(str.length() < len) return false;
	return str.compare(0, len, with) == 0;
}

bool utils::endsWith(const std::string &str, const char *with) {
	return str.rfind(with) == str.length()-strlen(with);
}

/**
 * tut spaces am ende weg
 */
void strtrim(char *s)
{
	char *pos=s+strlen(s);
	while(pos > s) {
		pos--;
		if(isspace(*pos)) {
			*pos='\0';
		} else
			break;
	}
}

// nur für die klasse das original runtime_error verwenden. wenn das nicht geht dann klasse ans ende verschieben
#pragma push_macro("runtime_error")
#undef runtime_error
std::RuntimeExceptionWithBacktrace::RuntimeExceptionWithBacktrace(const std::string &what) throw()
	: std::runtime_error(what)
{
	printf("Error: %s\n", what.c_str());
	utils::dumpBacktrace();
}
#pragma pop_macro("runtime_error")

std::RuntimeExceptionWithBacktrace::~RuntimeExceptionWithBacktrace() throw ()
{

}

/**
 * liest eine komplette Datei, wenn nicht gefunden dann relativ zum bin dir
 * @param filename - das was eingelesen wird
 */
#if not defined ESP_PLATFORM
std::string readFile(const std::string &filename)
{
	assert(filename.length() > 0);
	std::string ret;
	const char *cf=filename.c_str();
	std::string filename2;
	if(filename[0] == '/') {
		// absoluter dateiname
	} else {
		// relativer dateiname
		char execpath[MAXPATHLEN];
		ssize_t len = readlink("/proc/self/exe", execpath, sizeof(execpath)-1);
		if(len <= 0) {
			printf("error reading /proc/self/exe\n");
			abort();
		}
		execpath[len]='\0'; // vorsicht: readlink hängt kein \0 ans ende!
		// DEBUGF("readFile: MAXPATHLEN: %d execpath: %s", MAXPATHLEN, execpath);
		char *linkpath=dirname(execpath);
		filename2 = std::string(linkpath) + '/' + filename ;
		cf=filename2.c_str();
	}
	struct stat buf;
	if(stat(cf, &buf) != 0) {
		throw std::runtime_error(utils::format("error stat file %s",cf));
	}
	FILE *f=fopen(cf,"r");
	if(!f) {
		throw std::runtime_error(utils::format("error reading file %s (%s)",filename.c_str(), strerror(errno)));
	} else {
		size_t filelen=buf.st_size;
		// spezialbehandlung für /proc fs dateien ...
		if(utils::startsWith(filename, "/proc/")) {
			filelen=0;
			while(true) {
				DEBUGF("----reading %s %zu bytes",filename.c_str(),filelen);
				ret.resize(filelen+1024,'\0');
				const char *data=ret.data()+filelen; // mutig ...
				size_t readBytes=fread((void*)data,1,1024,f);
				if(readBytes != 1024) {
					filelen+=readBytes;
					break;
				}
				filelen+=1024;
			}
			DEBUGF("file contents=%s\nsize=%zu", ret.c_str(),filelen);
		} else {
			ret.resize(buf.st_size,'\0');
			const char *data=ret.data(); // mutig ...
			fread((void*)data,1,buf.st_size,f);
		}
		fclose(f);
		DEBUGF("reading %s %zu bytes",filename.c_str(),filelen);
	}
	return ret;
}

void writeFile(const std::string &filename, const std::string &data) {
	FILE *f=fopen(filename.c_str(),"w");
	if(!f) {
		throw std::runtime_error(utils::format("error writing file %s",filename.c_str()));
	} else {
		fwrite((void*)data.data(), 1, data.size(), f);
		fclose(f);
		DEBUGF("written @%s %zd bytes", filename.c_str(), data.size());
	}
}
#endif

/* is template im utils.h
std::string utils::format(const char *fmt, ...) {
	size_t size = 0;
	va_list ap;
	char *buf=NULL;
	va_start(ap, fmt);
	size=vasprintf(&buf, fmt, ap );
	va_end(ap);
	if(buf==NULL) {
		DEBUGF("format failed: fmt:%s",fmt);
		return std::string("format failed");
	}
	printf("format result size:%zu string:%s\n", size, buf);
	std::string ret=std::string( buf, size ); // We don't want the '\0' inside
	free(buf);
	return ret;
}
*/

/**
 * das muss am ende der Datei sein!!!
 * @throws exception bei einem fehler / wenn size nicht gelesen werden konnte
 */
#undef read
ssize_t myRead(int so, void *data, size_t size) {
	int read=0;
	// printf("myRead: %zd\n",size);
	while(read < (int) size) {
		// printf("read: %zd\n",size-read);
		int rc=::read(so,((char *) data)+read,size-read);
		// printf("rc: %d\n",rc);
		if(rc < 0) {
			throw std::system_error(errno, std::generic_category(), "myRead");
		} else if(rc == 0) { // stream is blocking -> sollt nie vorkommen
			throw std::runtime_error("nothing to read");
		}
		read+=rc;
	}
	return read;
}

bool utils::isDir(const char *filename) {
	struct stat buffer;
	if(stat(filename, &buffer) != 0) {
		return false;
	}
	if(S_ISDIR(buffer.st_mode)) {
		return true;
	} else {
		return false;
	}
}

ThreadSpecific threadSpecificClientID;
ThreadSpecific threadSpecificMessageID;
void utils::setThreadClientID(int clientID) {
	intptr_t tmp = clientID;
	threadSpecificClientID.set((void*) tmp);
}
void utils::setThreadMessageID(int messageID) {
	intptr_t tmp = messageID;
	threadSpecificMessageID.set((void*) tmp);
}
int utils::getThreadClientID() {
	intptr_t tmp = (intptr_t) (threadSpecificClientID.get() );
	return (int) tmp;
}
int utils::getThreadMessageID() {
	intptr_t tmp = (intptr_t) (threadSpecificMessageID.get() );
	return (int) tmp;
}

// c++11 magick
std::string utils::trim(const std::string &s)
{
// BOOST_NO_CXX11_AUTO_DECLARATIONS
#if __cplusplus > 199711L
	auto wsfront=std::find_if_not(s.begin(),s.end(),[](int c){return std::isspace(c);});
	auto wsback=std::find_if_not(s.rbegin(),s.rend(),[](int c){return std::isspace(c);}).base();
	return (wsback<=wsfront ? std::string() : std::string(wsfront,wsback));
#else
	size_t endpos = s.find_last_not_of(" \t");
	size_t startpos = s.find_first_not_of(" \t");
	std::string ret=s;
	if( std::string::npos != endpos ) {
		ret = s.substr( 0, endpos+1 );
		ret = ret.substr( startpos );
	}
	return ret;
#endif
}

std::string utils::lower(std::string s) {
    for(size_t i=0; i < s.size(); i++) s[i]=tolower((unsigned char) s[i]);
    return s;
}


void utils::Log::init(bool softAP) {
	setlinebuf(stdout);
	setlinebuf(stderr);
#ifdef SYSLOG_SERVER
  DEBUGF("~~~~~~~~~~~~~~~ init syslog server @%s:%d", SYSLOG_SERVER, SYSLOG_PORT);
  udpClient.stop();
  if(softAP) {
    NOTICEF("disabling syslog server @%s:%d - softAP ", SYSLOG_SERVER, SYSLOG_PORT);
    syslog.server(NULL, SYSLOG_PORT);
  } else {
    NOTICEF("enabling syslog server @%s:%d", SYSLOG_SERVER, SYSLOG_PORT);
    syslog.server(SYSLOG_SERVER, SYSLOG_PORT);
    syslog.deviceHostname(LOK_NAME);
    syslog.appName("btcontrol");
    syslog.defaultPriority(LOG_KERN);
  }
#endif
}

void utils::Log::printf(int level, const char *fmt, ...) {
#ifdef ESP_PLATFORM
	// Serial.printf("%d: ", utils::getThreadClientID());
	va_list args;
	va_start(args, fmt);
	char *data=NULL;
	vasprintf(&data, fmt, args);
	Serial.print(data);
#ifdef SYSLOG_SERVER
  int l=LOG_DEBUG;
  if(level == LEVEL_NOTICE)
    l=LOG_NOTICE;
  else if(level == LEVEL_ERROR)
    l=LOG_ERR;
  if(!syslog.log(l, data)) {
    // Serial.println("Error sending data to syslog server!");
  }
#endif
	free(data);
	va_end(args);
#else
	va_list args;
	va_start(args, fmt);
	vprintf(fmt, args);
	va_end(args);
#endif
}

#if ! defined(ESP_PLATFORM) && ! defined(HAVE_RASPI_WIRINGPI)
unsigned long millis() {
	struct timespec ts;
	clock_gettime(CLOCK_BOOTTIME, &ts);
	return ts.tv_sec*1000 + ts.tv_nsec / 1000000;
}
#endif

std::pair<std::string, int> splitHostPort(const std::string& host_port) {
    size_t pos = host_port.find(':');
	if(pos == std::string::npos) {
		throw std::runtime_error(utils::format("error splitting host %s", host_port.c_str()));
	}
    return std::make_pair(host_port.substr(0, pos), std::stoi(host_port.substr(pos + 1)));
}

#ifndef ESP32
std::vector<std::string> execCommand(const char* cmd)
{
	char buffer[256];
	std::vector<std::string> lines;

	std::unique_ptr<FILE, int(*)(FILE*)> pipe(popen(cmd, "r"), pclose);

	if (!pipe) {
		throw std::runtime_error("popen() fehlgeschlagen!");
	}

	while (fgets(buffer, sizeof(buffer), pipe.get()) != nullptr) {

		std::string line(buffer);

		// Zeilenumbrüche (\n / \r) am Ende sauber entfernen
		while (!line.empty() && (line.back() == '\n' || line.back() == '\r')) {
			line.pop_back();
		}
		lines.push_back(line);
	}

	return lines;
}

std::string escapeShellArg(const std::string& arg) {
    std::string escaped = "'";
    for (char c : arg) {
        if (c == '\'') {
            escaped += "'\\''";
        } else {
            escaped += c;
        }
    }
    escaped += "'";
    return escaped;
}

#endif
