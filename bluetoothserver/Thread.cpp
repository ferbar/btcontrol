// sonst geht clock_gettime am ESP32 nicht
#define _POSIX_TIMERS
#include <time.h>

#include <stdio.h>
#include <stdexcept>
#include <sys/errno.h>
#include <stdlib.h>
#include <cxxabi.h>
#include <string.h>
#include <assert.h>
#include "Thread.h"

#define NODEBUG
#include "utils.h"

#if defined ESP32
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
// für arduino sdk 1.0.6
// thread_t kann überall als unsigned long ausgegeben werden
#define TO_LONG_FORMAT (unsigned long)
#else
#define TO_LONG_FORMAT
#endif

#define TAG "Thread"

void *Thread::startupThread(void *ptr) {
	Thread *t=(Thread *) ptr;
	// %lu => linux ist pthread_ unsigned long
	NOTICEF("%s::[%0lx] @%p thread start ========================================", t->which(), TO_LONG_FORMAT t->thread, t);
	PRINT_FREE_HEAP("startupThread()");
	if(t->autodelete) {
		// auf den thead kann/muss kein join mehr warten
		pthread_detach(t->thread);
	}
	t->exited=false;
	try {
		t->run();

// !!!!! looks as if ESP32 idf 4.4 can only handle 2 different exceptions, 202203: all exceptions should be std::exception
#ifndef ESP32
	} catch(const char *e) {
		ERRORF("%s: exception \"%s\" - client thread killed", t->which(), e);
/*
	} catch(const std::RuntimeExceptionWithBacktrace &e) {
		ERRORF("?: Runtime Exception with Backtrace %s - client thread killed", e.what());
	} catch(const std::runtime_error &e) { // runtime_error ist von exception abgeleitet, brauchen wir nicht extra abfangen
		ERRORF("%s: Runtime Exception \"%s\" - client thread killed", t->which(), e.what());
*/
#endif
	} catch(const std::exception &e) {
		ERRORF("%s: exception \"%s\" - client thread finished with an exception", t->which(), e.what());
#ifndef ESP32
	} catch (abi::__forced_unwind&) { // http://gcc.gnu.org/bugzilla/show_bug.cgi?id=28145
		ERRORF("%s [%0lx] done: forced unwind exception - client thread canceled", t->which(), TO_LONG_FORMAT t->thread);
		// copy &paste:
		// printf("%d:client exit\n",startupData->clientID);
		// pthread_cleanup_pop(true);
		t->exited=true;
		if(t->autodelete) {
			DEBUGF("deleting object %p", t);
			delete t;
		}
		throw; // rethrow exeption bis zum pthread_create, dort isses dann aus
#endif
	} catch(...) {
		ERRORF("%s: unknown exception caught!", t->which()); // crash otherwise
	}
	// Hint: tritt da jetzt ein pthread_cancel auf wird nicht mehr zamgeräumt!

	NOTICEF("%s::[%0lx] %p, thread done =========================================", t->which(), TO_LONG_FORMAT t->thread, t);
	t->exited=true;
	if(t->autodelete) {
		DEBUGF("deleting object %p", t);
		delete t;
	}
	PRINT_FREE_HEAP("startupThread() done");
	return NULL;
}

void Thread::start() {
	if(this->isRunning()) {
		throw std::runtime_error("Thread::start() => thread already running!");
	}
	pthread_attr_t attr;
	pthread_attr_init(&attr);
#ifdef ESP32
	DEBUGF("set stack size to 10000");
	pthread_attr_setstacksize(&attr,10000);
	this->cancelstate=0;
#endif
	int s = pthread_create(&this->thread, &attr, &Thread::startupThread, (void *) this);
	if (s != 0) {
		perror("pthread_create");
		throw std::runtime_error("error pthread_create");
	}
	pthread_attr_destroy(&attr);
}

void Thread::cancel(bool join) {
	NOTICEF("%s::[%0lx] cancel(join=%d)", this->which(), TO_LONG_FORMAT this->thread, join);
	if(this->thread) {
#ifdef ESP32
    // ESP lib kennt kein pthread_cancel
		this->cancelstate=1;
#else
		int s = pthread_cancel(this->thread);
		if (s != 0) {
			perror("pthread_cancel");
			throw std::runtime_error("pthread_cancel failed");
		}
#endif
		if(join) {
			if(this->autodelete) {
				ERRORF("can't join a thread thats autodelete=true (this thread has been detached)");
				abort();
			}
			void *ret=NULL;
			// %lu => linux ist pthread_ unsigned long
			DEBUGF("Thread::[%0lx] cancel() waiting to exit", TO_LONG_FORMAT this->thread);
			int rc = pthread_join(this->thread, &ret);
			if(ret == PTHREAD_CANCELED) {
				NOTICEF("%s::[%0lx] cancel() join=true thread was canceled", this->which(), TO_LONG_FORMAT this->thread);
			} else if(ret != NULL) { // if this is malloced value we create a memory leak
				ERRORF("%s::[%0lx] cancel() join=true, ret=%p", this->which(), TO_LONG_FORMAT this->thread, ret);
				abort();
			}			
			if(rc != 0) {
				throw std::runtime_error("error pthread_join");
			}
		}
		this->thread=0;
	} else {
		// already killed/never started
		throw std::runtime_error("thread not started");
	}
}

bool Thread::isRunning() {
	return this->thread != 0 && ! this->exited;
}

void Thread::testcancel() {
#ifdef ESP32
	if(this->cancelstate) {
		DEBUGF("%s::[%0lx] quitting thread with an exception", this->which(), TO_LONG_FORMAT this->thread);
		throw std::runtime_error("thread canceled from testcancel()"); // pthread_testcancel macht auch nur exception
	}
#else
	pthread_testcancel();
#endif
}

pthread_t Thread::self() {
// 2022 workaround for esp idf 4.4 -> crash if called from main loop() thread  ESP_ARDUINO_VERSION_MINOR
//      getName returns "loop"
#if defined ESP32 && ESP_IDF_VERSION_MAJOR >= 4
	if(! STREQ(pcTaskGetName(NULL), "pthread")) {
		return 0;
	}
#endif
	return pthread_self();
}

void Thread::dump() {
	NOTICEF("%s::[%0lx] @%p %s %s %s", this->which(), TO_LONG_FORMAT this->thread, this, this->isRunning() ? "running" : "stopped", this->exited ? "exited " : "", this->autodelete ? "autodelete" : "" );
}

Mutex::Mutex() {
	if(pthread_mutex_init(&this->m, NULL) != 0) {
		throw std::runtime_error("error creating mutex");
	}
#ifdef DEBUG_MUTEX
	this->lockedby=0;
#endif
}

Mutex::~Mutex() {
	if(! this->tryLock()) {
		ERRORF("error destroying mutex - mutex is locked");
		abort();
	}
	this->unlock();
	if(pthread_mutex_destroy(&this->m)) {
		ERRORF("error destroying mutex");
		abort();
	}
}

void Mutex::lock() {
#ifdef DEBUG_MUTEX
	if(this->lockedby) {
		DEBUGF("mutex already locked by %0lx", TO_LONG_FORMAT this->lockedby);
	}
	DEBUGF("try mutex lock by %0lx", TO_LONG_FORMAT Thread::self());
#endif
	if(pthread_mutex_lock(&this->m) != 0 ) {
		throw std::runtime_error("error Mutex::lock()");
	}
#ifdef DEBUG_MUTEX
	DEBUGF("mutex locked by %0lx", TO_LONG_FORMAT Thread::self());
	this->lockedby=Thread::self();
#endif
}

void Mutex::unlock() {
	if(pthread_mutex_unlock(&this->m) != 0 ) {
		throw std::runtime_error("error Mutex::unlock()");
	}
#ifdef DEBUG_MUTEX
	DEBUGF("mutex unlocked by %0lx", TO_LONG_FORMAT Thread::self());
	this->lockedby=0;
#endif
}

bool Mutex::tryLock() {
#ifdef DEBUG_MUTEX
	if(this->lockedby) {
		DEBUGF("mutex locked by %0lx", TO_LONG_FORMAT this->lockedby);
	}
#endif
	// 0 on success
	int ret = pthread_mutex_trylock(&this->m);
	if(ret == 0) return true;
	if(ret == EBUSY) return false;
	throw std::runtime_error("error Mutex::trylock()");
}

bool Mutex::isLocked() {
	if(this->tryLock()) {
		this->unlock();
		return false; // war nicht gelockt
	} else {
		return true; // war schon gelockt
	}
}

void ThreadSpecific_Descructor(void *ptr) {
}

ThreadSpecific::ThreadSpecific() {
	pthread_key_create(&this->key,ThreadSpecific_Descructor);
}

ThreadSpecific::~ThreadSpecific() {
	pthread_key_delete(this->key);
}

void *ThreadSpecific::get() {
	return pthread_getspecific(this->key);
}

void ThreadSpecific::set(void *ptr) {
	pthread_setspecific(this->key, ptr);
}

void ThreadSpecific::del() {
	pthread_setspecific(this->key, NULL);
}

Condition::Condition() {
	pthread_cond_init(&this->cond, NULL);
}

/**
 * warte auf einen Timeout oder Signal
 * this->mutex muss gelocked sein!!
 * @param timeout
 *     timeout in seconds
 * rc
 * true=signal, false=timeout
 */
bool Condition::timeoutWait(int timeout) {
#ifdef DEBUG_MUTEX
	assert(this->mutex.lockedby == Thread::self());
#endif
	struct timespec ts;
	clock_gettime(CLOCK_REALTIME, &ts);
	ts.tv_sec += timeout;

	int rc = pthread_cond_timedwait(&this->cond, &this->mutex.m, &ts);
	if(rc == 0) {
		return true;
	}
	if(rc == ETIMEDOUT) {
		return false;
	}
	throw std::runtime_error(utils::format("Condition::timeoutWait() error %s", strerror(rc)));
}

void Condition::signal() {
#ifdef DEBUG_MUTEX
	assert(this->mutex.lockedby == Thread::self());
#endif
	const int signal_rv = pthread_cond_signal(&(this->cond));
    if (signal_rv) {
		throw std::runtime_error(utils::format("Condition::signal() error %s", strerror(signal_rv)));
	}
}
