#pragma once
#include <Arduino.h>
// Drives the 800x480 RGB panel. Returns the framebuffer (RGB565, in PSRAM), or nullptr.
uint16_t* panelBegin();
// USB testing: panel clock is 60 MHz / divider (5 = 12 MHz), and which clock edge carries the pixel.
void panelTune(int divider, int edge);
struct PanelStats { volatile uint32_t frames, late, resync, maxCopyUs, maxBehind; };
extern PanelStats panelStats;
