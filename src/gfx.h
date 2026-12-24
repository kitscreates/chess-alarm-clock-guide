#pragma once
#include <Arduino.h>
#include "assets.h"

constexpr uint16_t RGB(uint32_t h) { return ((h >> 8) & 0xF800) | ((h >> 5) & 0x07E0) | ((h >> 3) & 0x1F); }

struct Rect {
  int x, y, w, h;
  bool has(int px, int py) const { return px >= x && px < x + w && py >= y && py < y + h; }
  bool hits(const Rect& o) const { return x < o.x + o.w && o.x < x + w && y < o.y + o.h && o.y < y + h; }
  Rect cut(const Rect& o) const {
    int a = max(x, o.x), b = max(y, o.y), c = min(x + w, o.x + o.w), d = min(y + h, o.y + o.h);
    return {a, b, max(0, c - a), max(0, d - b)};
  }
};
enum Align { LEFT, CENTER, RIGHT };

// Screens are composed in short strips in fast internal RAM, then copied to the panel's framebuffer.
// Drawing code uses full-screen coordinates: `canvas` is offset so that canvas[y * 800 + x] lands in the strip,
// and `clip` (always respected) keeps everything inside it.
extern Rect clip;
extern uint16_t* canvas;
bool gfxBegin();
void render(const Rect& r, void (*paint)());
const uint16_t* screenPixels();
void fill(int x, int y, int w, int h, uint16_t c, int alpha = 255);
void roundRect(int x, int y, int w, int h, float r, uint16_t c, int alpha = 255);
struct Face { uint32_t edge, top, bottom, low, base; };  // 0xRRGGBB: light top edge, gradient, the two darker lines at the bottom
void button(const Rect& r, float rad, const Face& f);
void shadow(int x, int y, int w, int h, float r, int blur, int alpha);  // black, fading out over `blur` px
void line(float x0, float y0, float x1, float y1, float width, uint16_t c, int alpha = 255);
inline void dot(float x, float y, float r, uint16_t c, int alpha = 255) { line(x, y, x, y, r * 2, c, alpha); }
void ring(float x, float y, float r, float width, uint16_t c, int alpha);
void sprite(const uint8_t* p, int w, int h, int x, int y, int alpha = 255);
void spriteTilt(const uint8_t* p, int w, int h, int x, int y, float deg, int alpha);
int  textWidth(const Font& f, const char* s);
void text(const Font& f, int x, int baseline, const char* s, uint16_t c, Align a = LEFT);
void textMid(const Font& f, int x, int cy, const char* s, uint16_t c, Align a = LEFT);
void textScaled(const Font& f, float x, float cy, const char* s, uint16_t c, float scale, Align a);

bool touchRead(int& x, int& y);  // true while a finger is down
