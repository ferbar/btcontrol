#ifndef MESSAGE_LAYOUT_H
#define MESSAGE_LAYOUT_H

#include <string>
#include <map>
#include <vector>
#include <string>

#define INDENT() for(int ii=0; ii < indent; ii++) printf("  ");

/**
 * speichert den aufbau einer einzigen message
 */
// class MessageLayoutInfo;
/**
 * speichert den aufbau der messages, wird aus protocol.dat geladen
 */
class MessageLayout {
public:
	enum DataType {UNDEF=0, INT=1,STRING=2,ARRAY=3,STRUCT=4};
	void dump(int indent=0) const;
	DataType type;
	std::string name;
	std::vector < MessageLayout > childLayouts;

	static const int BTSCAN_TYPE_BT=1;
	static const int BTSCAN_TYPE_WIFI=10;
	static const int BTSCAN_TYPE_PROXY=20;
};

// liefert das layout für eine message (type) exception wenns den type nicht gibt, threadsafe
const MessageLayout &getMessageLayout(MessageLayout::DataType type, std::string *name=NULL);
const MessageLayout &getMessageLayoutByName(const std::string &name);
std::string messageTypeName(MessageLayout::DataType type);
// liefert den type für einen command-namen (exception wenns das command nicht gibt), threadsafe
MessageLayout::DataType messageTypeID(const std::string &name);

/**
 * zuordnung DataType -> name und wie schaut die message aus
 */
class MessageLayouts {
public:
	MessageLayouts() : protocolHash(-1), loaded(false){};
	int protocolHash;
	void dump();
	// ladet die protocol.dat @return hash von der protocol.dat
	int load();
	void addHardcodedCommands();
	bool isLoaded() { return this->loaded; };
private:
	bool loaded;
	std::map<std::string, MessageLayout> layouts;
	friend const MessageLayout& getMessageLayout(MessageLayout::DataType type, std::string *name);
	friend std::string messageTypeName(MessageLayout::DataType type);
	friend MessageLayout::DataType messageTypeID(const std::string &name);
	friend const MessageLayout &getMessageLayoutByName(const std::string &name);
};

extern MessageLayouts messageLayouts;
#endif
