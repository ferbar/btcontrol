#ifndef JSONMESSAGE_H
#define JSONMESSAGE_H
/**
 * FBTCtlMessage <-> JSON (für den Browser Client über WebSocket)
 *
 * Die Umwandlung ist durch protocol.dat (message_layout) gesteuert, d.h. neue Messages in protocol.dat
 * gehen ohne Änderung hier:
 *
 *   {"type":"STATUS_REPLY","info":[{"addr":3,"speed":5,"functions":9}]}
 *   {"type":"ACC","addr":3}
 *
 * - "type" = Name der Message wie in protocol.dat
 * - I -> json number (int32), S -> json string (utf-8), A{...} -> json array von objects
 * - jedes Feld laut Layout muss vorkommen, unbekannte Felder sind ein Fehler
 * - binäre Strings (siehe isBinaryField) sind base64 kodiert
 * - strings müssen gültiges utf-8 sein (der Browser schließt den WebSocket sonst still) - sonst Fehler beim Senden
 *
 * Fehler -> std::runtime_error mit lesbarer Meldung
 */
#include <string>
#include "fbtctl_message.h"

namespace jsonmessage {

std::string toJson(const FBTCtlMessage &msg);

/// @param json utf-8 text, eine message
FBTCtlMessage fromJson(const std::string &json);

/// strings in diesem Feld sind binär (kein utf-8) -> base64 im json
bool isBinaryField(const std::string &messageName, const std::string &fieldName);

}

#endif
