
// #define NODEBUG

#include "ControlClientThread.h"
#include "utils.h"
#include "message_layout.h"
#include "Thread.h"
#include "lokdef.h"
#include "remoteLokdef.h"

#define TAG "ControlClientThread"

#define MAX_QUEUE_LENGTH 5
#define CLIENT_TIMEOUT 10

ControlClientThread::ControlClientThread(bool autodelete) : Thread(autodelete), protocol(CLIENT_TIMEOUT)
{
}

lokdef_t &ControlClientThread::getCurrLok()
{
  if(this->selectedAddrIndex < 0)
    throw std::runtime_error("ControlClientThread::getCurrLok() invalid selectedAddrIndex");
  int i=0;
  #warning: if this->selectedAddrIndex >= lokdef.size throw ....
  while(lokdef[i].addr) {
    if(this->selectedAddrIndex == i) {
      return lokdef[this->selectedAddrIndex];
    }
    i++;
  }
  throw std::runtime_error("ControlClientThread::getCurrLok() invalid selectedAddrIndex");
}


void ControlClientThread::sendPing()
{
	DEBUGF("ControlClientThread::sendPing()");
	FBTCtlMessage ping(messageTypeID("PING"));
	this->protocol.sendMessage(ping);
}

void ControlClientThread::sendFunc(int funcNr, bool enable)
{
  Lock lock(this->condition);
  if(this->getQueueLength() > MAX_QUEUE_LENGTH) {
    ERRORF("sendDir: queue full!");
    return;
  }
  lock.unlock();
  DEBUGF("ControlClientThread::sendFunc funcNr:%d, enable:%d", funcNr, enable);
  FBTCtlMessage cmd(messageTypeID("SETFUNC"));
  cmd["addr"]=lokdef[this->selectedAddrIndex].addr;
  cmd["funcnr"]=funcNr;
  cmd["value"]=enable;
  this->query(cmd,[](FBTCtlMessage &reply) {} );
}

void ControlClientThread::sendStop()
{
  FBTCtlMessage cmd(messageTypeID("STOP"));
  cmd["addr"]=this->getCurrLok().addr;
  this->query(cmd,[](FBTCtlMessage &reply) {} );
}

void ControlClientThread::sendDir(bool forward)
{
  Lock lock(this->condition);
  if(this->getQueueLength() > MAX_QUEUE_LENGTH) {
    ERRORF("sendDir: queue full!");
    return;
  }
  lock.unlock();
  FBTCtlMessage cmd(messageTypeID("DIR"));
  cmd["addr"]=this->getCurrLok().addr;
  cmd["dir"]= forward ? 1 : -1;
  this->query(cmd,[](FBTCtlMessage &reply) {} );
}

void ControlClientThread::run()
{
	DEBUGF("ControlClientThread::run()");

	try {
		auto heloMsg=this->protocol.readMessage();
		if(!heloMsg.isType("HELO")) {
			throw std::runtime_error("didn't receive HELO");
		}
		DEBUGF("server: %s, version: %s, protoHash: %#0x", 
			heloMsg["name"].getStringVal().c_str(),
			heloMsg["version"].getStringVal().c_str(),
			heloMsg["protohash"].getIntVal());
		int protocolHash=heloMsg["protohash"].getIntVal();
		if(messageLayouts.protocolHash != protocolHash) {
			throw std::runtime_error("invalid protocolHash");
		}

		while(true) {
			PRINT_FREE_HEAP("ControlClientThread::run() loop");

			CallbackCmdFunction callback=NULL;
			// wait until item in queue or 2s
			Lock lock(this->condition);
			this->waitForItemInQueueTimeout(); //macht unlock vom Mutex, wenns endet isses wieder gelockt
			long timeStart=millis();
			if(this->getQueueLength() == 0) {
				lock.unlock();
				this->sendPing();
			} else {
				ControlClientThreadQueueElement item=std::move(this->cmdQueue.front());
				this->cmdQueue.pop();
				DEBUGF("/%d: sending command %s with callback (queue length: %d)", this->protocol.msgNum, messageTypeName(item.cmd.getType()).c_str(), this->getQueueLength());
				lock.unlock();
				callback=std::move(item.callback);
				this->protocol.sendMessage(item.cmd);
			}
			FBTCtlMessage reply=this->protocol.readMessage();
			long timeRxReceived=millis();
			long timetaken=timeRxReceived-timeStart;
			if(this->pingMax < timetaken) this->pingMax=timetaken;
			if(this->pingMin > timetaken) this->pingMin=timetaken;
			this->pingAvg+=timetaken;
			this->pingCount++;

			DEBUGF("/%d: received message %s in %ldms", this->protocol.msgNum, messageTypeName(reply.getType()).c_str(), timetaken);
			// reply.dump();
			if(callback) {
				DEBUGF("/%d: calling query callback for message type %s", this->protocol.msgNum, messageTypeName(reply.getType()).c_str());
				callback(reply);
			}
			reply.dump();
			if(reply.isType("STATUS_REPLY")) {
				int an=reply["info"].getArraySize();
				for(int i=0; i < an; i++) {
					int addr=reply["info"][i]["addr"].getIntVal();
					int speed=reply["info"][i]["speed"].getIntVal();
					int functions=reply["info"][i]["functions"].getIntVal();
					// AvailLocosListItem item=(AvailLocosListItem)ControlAction.availLocos.get(Integer.valueOf(addr));
					DEBUGF("/%d: changed addr %i, speed: %d, functions: %#0x  lokdef:%p ##################", this->protocol.msgNum, addr, speed, functions, (void *) &this->lokdef[0] );
					int addr_index=this->getAddrIndex(addr);
					if(addr_index >=0) {
						// DEBUGF("           index=%d", addr_index);
						this->lokdef[addr_index].currspeed=abs(speed) > 1 ? abs(speed) : 0; //workaround: der server schickt nie die richtung, die berechnen wir aus dem speed
						this->lokdef[addr_index].currdir= (speed >= 0) ? 1 : -1;
						for(int i=0; i < MAX_NFUNC; i++) {
							// DEBUGF("       [%d] = %d", i, ( (1 << i) & functions )  ? true : false);
							this->lokdef[addr_index].func[i].ison=( (1 << i) & functions )  ? true : false;
						}
					// changedAddrIndex[addr_index]=true;
					}
				}
			}
			this->protocol.msgNum++;
			this->testcancel();
		}
	} catch(const std::exception &e) { // testcancel + runtime_error
		ERRORF("ControlClientThread::run exception [%s]. closing clientthread", e.what());
		this->protocol.close();
		this->lastError=e.what();
		// rethrow
		throw;
	} catch(...) { // testcancel + runtime_error
		ERRORF("ControlClientThread::run exception. closing clientthread");
		this->protocol.close();
		// rethrow
		throw;
	}
}

void ControlClientThread::query(FBTCtlMessage cmd, CallbackCmdFunction callback)
{
	Lock lock(this->condition);
	this->cmdQueue.push(ControlClientThreadQueueElement(std::move(cmd), std::move(callback)));
	this->condition.signal();
}

FBTCtlMessage ControlClientThread::queryWaitReply(FBTCtlMessage cmd, int timeout)
{
	Lock lock(this->condition);
	struct Pending {
		Condition cond;
		FBTCtlMessage reply;
	};
	auto p = std::make_shared<Pending>();
	this->cmdQueue.push(ControlClientThreadQueueElement(std::move(cmd), [p](FBTCtlMessage &reply){
		Lock replyLock(p->cond);
		p->reply=reply; // im queue verarbeiten wird reply noch verwendet, daher kein std::move
		p->cond.signal();
	}));
	this->condition.signal();
	lock.unlock();
	Lock replyLock(p->cond);
	while(p->reply.getType() == MessageLayout::UNDEF) { // nicht initialisiert
		if(!p->cond.timeoutWait(timeout)) { // timeout -> exception, timeoutWait kann auch mit rc=0 beenden wenn ein externes signal wo daher kommt
			throw std::runtime_error("error waiting for reply");
		}
	}
	return std::move(p->reply);
}

// umbedingt vorher ein lock machen!!!
int ControlClientThread::getQueueLength()
{
	return this->cmdQueue.size();
}

// umbedingt vorher ein lock machen!!!
bool ControlClientThread::waitForItemInQueueTimeout()
{
	//DEBUGF("ControlClientThread::waitForItemInQueueTimeout()");
	if(this->getQueueLength() > 0)
		return true;
	return this->condition.timeoutWait(2);
}

/*
	get ping stats
private:
	cmd queue;
	int pingMax=0;
	int pingMin=0;
	int pingAvg=0;
	int pingCount=0;
*/

void ControlClientThread::initLokdef(const FBTCtlMessage &reply)
{
	this->lokdef=::initLokdef(reply);
}

void ControlClientThread::initLokdefFunctions(int loknum, const FBTCtlMessage &reply)
{
	::initLokdefFunctions(this->lokdef, loknum, reply);
}


