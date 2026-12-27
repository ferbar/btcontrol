#ifndef THREAD_H
#define THREAD_H 
#include <pthread.h>

class Thread {
public:
	Thread(bool autodelete=false) : thread(0),exited(false),autodelete(autodelete) {};
	/// wird bei autodelete am thread ende aufgerufen, vorsicht! tritt da drinnen ein neues pthread_cancel auf crasht das programm!
	/// komplexe sachen in einem try { ... } catch (std::runtime_error &e) im run() machen
	virtual ~Thread() {};
	// disable copy constructors
	Thread(const Thread&) = delete;
	Thread& operator=(const Thread&) = delete;

	void start();
	static pthread_t self();
	void cancel(bool join);
	bool isRunning();
	void testcancel();

	int getId() { return (int) this->thread; };

	virtual const char *which() { return "Thread"; };

	void dump();
private:
	/// wird im neuen thread in einem try/catch block aufgerufen
	virtual void run()=0;
	pthread_t thread;
	static void *startupThread(void *ptr);
	bool exited;
	/// delete *this after run() exits
	bool autodelete;
#ifdef ESP32
	int cancelstate; // hat die esp32 lib nicht
#endif
};

class Condition;

class Mutex {
public:
	Mutex();
	~Mutex();
	void lock();
	void unlock();
	/// @return true if lock is successful
	bool tryLock();
	bool isLocked();
private:
	pthread_mutex_t m;
#ifdef DEBUG_MUTEX
	pthread_t lockedby;
#endif
friend class Condition;
};

class Condition {
public:
	Condition();
	/// true=signal, false=timeout vorher ein Lock lock(cond) machen!
	bool timeoutWait(int timeout);
	void signal();
private:
	Mutex mutex;
	pthread_cond_t cond; // ESP32 bug - geht nicht: = PTHREAD_COND_INITIALIZER;
friend class Lock;
};

class Lock {
public:
	explicit Lock(Mutex &m) : m(m) { m.lock(); } ;
	explicit Lock(Condition &c) : m(c.mutex) { m.lock(); };
	~Lock() { if(this->needunlock) m.unlock(); } ;
	void unlock() {this->needunlock=false; m.unlock(); };
	void lock() {this->needunlock=true; m.lock(); };
private:
	Mutex &m;
	bool needunlock=true;
};

/**
 * threadspecific wrapper klasse
 * muss global sein!
 */
class ThreadSpecific {
public:
	ThreadSpecific();
	virtual ~ThreadSpecific();
	virtual void *get();
	virtual void set(void *ptr);
// TODO: wird beim beenden vom thread aufgerufen
	virtual void del();
private:
	pthread_key_t key;
//	pthread_once_t key_once;
};
#endif
