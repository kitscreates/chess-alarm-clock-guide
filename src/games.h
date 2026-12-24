#pragma once
#include <stdint.h>
// From chess.com: the daily puzzle for the alarm, and the player's games for the home screen: the latest one first, then the one before it, and so on.
void gamesBegin(const char* user);
void gamesUser(const char* user);   // "" turns this off
extern volatile bool gamesStress;   // USB testing: download without stopping
extern volatile int gamesChecks, gamesCode;  // USB testing: checks for new games so far, and the last reply
void gamesPause(bool on);           // no downloads while on
bool gamesReady();
struct GameInfo { char user[32]; uint32_t ended; };  // whose game it is and when it finished
int gamesTake(uint8_t* moves, int& king, GameInfo& info);  // copies the next game (6 bytes a move, up to MAX_PLIES); 0 if there is none
static const int DAILY_MAX = 32768;
uint32_t dailyTake(uint8_t* puzzle);  // copies the latest daily puzzle and returns when it came out; 0 if there is none
const char* gamesStatus(); const char* dailyStatus();
