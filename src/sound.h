#pragma once
#include <Arduino.h>
enum Sfx { SFX_MOVE, SFX_REPLY, SFX_CAPTURE, SFX_CASTLE, SFX_CHECK, SFX_PROMOTE, SFX_START,  // recordings (tools/build_sounds.py)
           SFX_BAD, SFX_WIN, SFX_TEST, SFX_NONE };
void soundBegin();
void soundVolume(int level);   // 1..10
void soundRing(bool on);       // alarm melody, at the chosen volume throughout
void soundMute(bool on);       // testing over USB
void soundPlay(Sfx s, Sfx then = SFX_NONE);
int soundPos();                // both for testing over USB
const char* soundLog();
