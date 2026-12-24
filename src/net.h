#pragma once
#include <Arduino.h>
struct Zone { const char* label; const char* iana; const char* posix; };
extern const Zone ZONES[]; extern const int ZONE_COUNT;
extern volatile int zoneFromPhone;      // set when you pick a zone on the setup page, else -1
extern volatile int wifiSaved;          // -1 until known
void netBegin(int zone);
void netZone(int zone);
void netPortal(bool on);                // the phone setup network
bool netConnected();
const char* netProblem();               // why WiFi is failing, or nullptr
String netName();
