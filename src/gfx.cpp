#include "gfx.h"
#include <Wire.h>
#include "panel.h"

static uint16_t* shown;  // what the panel displays
static const int STRIP = 24;
static uint16_t* strip;
uint16_t* canvas;
Rect clip = {0, 0, 800, 480};

static int gt = 0;
static void wr(int a, int reg, int v) { Wire.beginTransmission(a); Wire.write(reg); Wire.write(v); Wire.endTransmission(); }
static bool present(int a) { Wire.beginTransmission(a); return Wire.endTransmission() == 0; }
static bool gtRead(uint16_t reg, uint8_t* p, int n) {
  Wire.beginTransmission(gt); Wire.write(reg >> 8); Wire.write(reg & 255);
  if (Wire.endTransmission() != 0 || (int)Wire.requestFrom(gt, n) != n) return false;
  for (int i = 0; i < n; i++) p[i] = Wire.read();
  return true;
}

bool gfxBegin() {
  strip = (uint16_t*)heap_caps_malloc(800 * STRIP * 2, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
  shown = panelBegin();
  if (!strip || !shown) return false;
  pinMode(2, OUTPUT); digitalWrite(2, HIGH);  // backlight
  // The touch chip is held in reset by an I2C expander (PCA9557).
  Wire.begin(19, 20, 400000);
  wr(0x18, 2, 0); wr(0x18, 1, 0); wr(0x18, 3, 0); delay(20);
  wr(0x18, 1, 1); delay(100); wr(0x18, 3, 2); delay(60);
  for (int a : {0x5D, 0x14}) if (!gt && present(a)) gt = a;
  return gt != 0;
}

bool touchRead(int& x, int& y) {
  static bool down; static int lx, ly; static uint32_t seen;
  uint8_t st, p[4];
  if (gt && gtRead(0x814E, &st, 1) && (st & 0x80)) {
    seen = millis();
    down = (st & 15) && gtRead(0x8150, p, 4);
    if (down) { lx = constrain(p[0] | p[1] << 8, 0, 799); ly = constrain(p[2] | p[3] << 8, 0, 479); }
    Wire.beginTransmission(gt); Wire.write(0x81); Wire.write(0x4E); Wire.write(0); Wire.endTransmission();
  } else if (down && millis() - seen > 200) down = false;  // lost the release report
  x = lx; y = ly;
  return down;
}

void render(const Rect& r, void (*paint)()) {
  for (int y = r.y; y < r.y + r.h; y += STRIP) {
    clip = {r.x, y, r.w, min(STRIP, r.y + r.h - y)};
    canvas = strip - y * 800;
    paint();
    for (int j = 0; j < clip.h; j++) memcpy(shown + (y + j) * 800 + r.x, strip + j * 800 + r.x, r.w * 2);
  }
  clip = {0, 0, 800, 480};
}
const uint16_t* screenPixels() { return shown; }

static inline void mix(uint16_t& d, uint16_t c, int a) {
  if (a >= 252) { d = c; return; }
  uint32_t A = (a + 4) >> 3; if (!A) return;
  uint32_t b = (d | (uint32_t)d << 16) & 0x07E0F81F, f = (c | (uint32_t)c << 16) & 0x07E0F81F;
  b = (b + (((f - b) * A) >> 5)) & 0x07E0F81F;
  d = b | b >> 16;
}

void fill(int x, int y, int w, int h, uint16_t c, int alpha) {
  Rect r = Rect{x, y, w, h}.cut(clip);
  for (int j = r.y; j < r.y + r.h; j++) {
    uint16_t* p = canvas + j * 800 + r.x;
    if (alpha >= 252) for (int i = 0; i < r.w; i++) p[i] = c;
    else for (int i = 0; i < r.w; i++) mix(p[i], c, alpha);
  }
}

void shadow(int x, int y, int w, int h, float rad, int blur, int alpha) {
  Rect r = Rect{x - blur, y - blur, w + 2 * blur, h + 2 * blur}.cut(clip);
  for (int j = r.y; j < r.y + r.h; j++) {
    float dy = max(max(y + rad - (j + .5f), (j + .5f) - (y + h - rad)), 0.f);
    uint16_t* p = canvas + j * 800;
    for (int i = r.x; i < r.x + r.w; i++) {
      float dx = max(max(x + rad - (i + .5f), (i + .5f) - (x + w - rad)), 0.f);
      float k = 1 - (sqrtf(dx * dx + dy * dy) - rad) / blur;   // 1 at the edge, 0 at the end of the blur
      if (k <= 0) continue;
      k = min(k, 1.f); uint16_t c = p[i]; int keep = 256 - (int)(alpha * k * k);
      int v = (c >> 11) * keep / 256, b = (c & 31) * keep / 256, g = (c >> 5 & 63) * keep / 256;
      if (g > 2 * v + 1 && (c >> 5 & 63) <= 2 * (c >> 11) + 1) g = 2 * v + 1;   // greys stay grey
      p[i] = v << 11 | g << 5 | b;
    }
  }
}
void roundRect(int x, int y, int w, int h, float rad, uint16_t c, int alpha) {
  Rect r = Rect{x, y, w, h}.cut(clip);
  for (int j = r.y; j < r.y + r.h; j++) {
    float dy = max(max(y + rad - (j + .5f), (j + .5f) - (y + h - rad)), 0.f);
    if (dy == 0) { fill(x, j, w, 1, c, alpha); continue; }
    uint16_t* p = canvas + j * 800;
    for (int i = r.x; i < r.x + r.w; i++) {
      float dx = max(max(x + rad - (i + .5f), (i + .5f) - (x + w - rad)), 0.f);
      float k = dx == 0 ? rad - dy + .5f : rad - sqrtf(dx * dx + dy * dy) + .5f;
      if (k > 0) mix(p[i], c, k >= 1 ? alpha : (int)(alpha * k));
    }
  }
}

void button(const Rect& b, float rad, const Face& f) {
  static const uint8_t D[4][4] = {{0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}};  // dithering keeps the gradient smooth in 16-bit colour
  Rect r = b.cut(clip);
  for (int j = r.y; j < r.y + r.h; j++) {
    int row = j - b.y, up = b.h - 1 - row, c[3]; float t = row / (float)b.h;
    for (int k = 0; k < 3; k++) {
      int s = 16 - 8 * k; auto ch = [&](uint32_t v) { return (int)(v >> s & 255); };
      c[k] = !row ? ch(f.edge) : !up ? ch(f.base) : up == 1 ? ch(f.low) : lroundf(ch(f.top) + (ch(f.bottom) - ch(f.top)) * t);
    }
    uint16_t tone[4];
    for (int i = 0; i < 4; i++) { int d = D[j & 3][i]; tone[i] = min(31, (c[0] + d / 2) >> 3) << 11 | min(63, (c[1] + d / 4) >> 2) << 5 | min(31, (c[2] + d / 2) >> 3); }
    float dy = max(max(b.y + rad - (j + .5f), (j + .5f) - (b.y + b.h - rad)), 0.f); uint16_t* p = canvas + j * 800;
    for (int i = r.x; i < r.x + r.w; i++) {
      float dx = max(max(b.x + rad - (i + .5f), (i + .5f) - (b.x + b.w - rad)), 0.f);
      float k = dx == 0 || dy == 0 ? 1 : rad - sqrtf(dx * dx + dy * dy) + .5f;
      if (k > 0) mix(p[i], tone[i & 3], k >= 1 ? 255 : (int)(255 * k));
    }
  }
}

void line(float x0, float y0, float x1, float y1, float width, uint16_t c, int alpha) {
  float R = width / 2, dx = x1 - x0, dy = y1 - y0, L = dx * dx + dy * dy;
  int ax = floorf(min(x0, x1) - R - 1), ay = floorf(min(y0, y1) - R - 1);
  Rect r = Rect{ax, ay, (int)ceilf(max(x0, x1) + R + 1) - ax, (int)ceilf(max(y0, y1) + R + 1) - ay}.cut(clip);
  for (int j = r.y; j < r.y + r.h; j++) for (int i = r.x; i < r.x + r.w; i++) {
    float px = i + .5f - x0, py = j + .5f - y0, t = L > 0 ? constrain((px * dx + py * dy) / L, 0.f, 1.f) : 0;
    float ex = px - t * dx, ey = py - t * dy, k = R - sqrtf(ex * ex + ey * ey) + .5f;
    if (k > 0) mix(canvas[j * 800 + i], c, k >= 1 ? alpha : (int)(alpha * k));
  }
}

void ring(float x, float y, float rad, float width, uint16_t c, int alpha) {
  int e = ceilf(rad + width);
  Rect r = Rect{(int)x - e, (int)y - e, 2 * e + 1, 2 * e + 1}.cut(clip);
  for (int j = r.y; j < r.y + r.h; j++) for (int i = r.x; i < r.x + r.w; i++) {
    float ex = i + .5f - x, ey = j + .5f - y, k = width / 2 - fabsf(sqrtf(ex * ex + ey * ey) - rad) + .5f;
    if (k > 0) mix(canvas[j * 800 + i], c, k >= 1 ? alpha : (int)(alpha * k));
  }
}

void sprite(const uint8_t* p, int w, int h, int x, int y, int alpha) {
  Rect r = Rect{x, y, w, h}.cut(clip);
  for (int j = r.y; j < r.y + r.h; j++) {
    const uint8_t* s = p + ((j - y) * w + r.x - x) * 3;
    uint16_t* d = canvas + j * 800 + r.x;
    for (int i = 0; i < r.w; i++, s += 3) if (s[2]) mix(d[i], s[0] | s[1] << 8, s[2] * alpha / 255);
  }
}

void spriteTilt(const uint8_t* p, int w, int h, int x, int y, float deg, int alpha) {
  float a = deg * DEG_TO_RAD, ca = cosf(a), sa = sinf(a), ox = w * .5f, oy = h * .85f;
  Rect r = Rect{x - w, y - h, w * 3, h * 3}.cut(clip);
  for (int j = r.y; j < r.y + r.h; j++) for (int i = r.x; i < r.x + r.w; i++) {
    float dx = i - x - ox, dy = j - y - oy;
    int sx = lroundf(dx * ca + dy * sa + ox), sy = lroundf(-dx * sa + dy * ca + oy);
    if (sx < 0 || sy < 0 || sx >= w || sy >= h) continue;
    const uint8_t* s = p + (sy * w + sx) * 3;
    if (s[2]) mix(canvas[j * 800 + i], s[0] | s[1] << 8, s[2] * alpha / 255);
  }
}

static const Glyph* glyph(const Font& f, char ch) { uint8_t i = (uint8_t)ch < 128 ? f.idx[(uint8_t)ch] : 255; return i == 255 ? nullptr : &f.g[i]; }
static inline int nib(const Font& f, const Glyph* g, int x, int y) {
  if (x < 0 || y < 0 || x >= g->w || y >= g->h) return 0;
  uint8_t b = f.bits[g->off + y * ((g->w + 1) / 2) + x / 2];
  return (x & 1 ? b & 15 : b >> 4) * 17;
}
int textWidth(const Font& f, const char* s) { int w = 0; for (; *s; s++) if (auto g = glyph(f, *s)) w += g->adv; return w; }

void text(const Font& f, int x, int base, const char* s, uint16_t c, Align a) {
  if (a != LEFT) x -= a == CENTER ? textWidth(f, s) / 2 : textWidth(f, s);
  for (; *s; s++) {
    auto g = glyph(f, *s); if (!g) continue;
    int gx = x + g->x, gy = base + g->y;
    Rect r = Rect{gx, gy, g->w, g->h}.cut(clip);
    for (int j = r.y; j < r.y + r.h; j++) for (int i = r.x; i < r.x + r.w; i++)
      if (int k = nib(f, g, i - gx, j - gy)) mix(canvas[j * 800 + i], c, k);
    x += g->adv;
  }
}
void textMid(const Font& f, int x, int cy, const char* s, uint16_t c, Align a) { text(f, x, cy + f.cap / 2, s, c, a); }

void textScaled(const Font& f, float x, float cy, const char* s, uint16_t c, float k, Align a) {
  if (a != LEFT) x -= textWidth(f, s) * k * (a == CENTER ? .5f : 1);
  float base = cy + f.cap * k / 2, inv = 1 / k;
  for (; *s; s++) {
    auto g = glyph(f, *s); if (!g) continue;
    float gx = x + g->x * k, gy = base + g->y * k;
    int ax = floorf(gx), ay = floorf(gy);
    Rect r = Rect{ax, ay, (int)ceilf(gx + g->w * k) - ax, (int)ceilf(gy + g->h * k) - ay}.cut(clip);
    // Fixed-point 2x2 samples per pixel; this runs every frame while a wheel spins.
    int st = inv * 65536, half = st / 2, pitch = (g->w + 1) / 2, W = g->w, H = g->h;
    const uint8_t* bits = f.bits + g->off;
    int u0 = (r.x + .25f - gx) * inv * 65536, v0 = (r.y + .25f - gy) * inv * 65536;
    for (int j = 0; j < r.h; j++, v0 += st) {
      int ya = v0 >> 16, yb = (v0 + half) >> 16;
      const uint8_t* ra = ya >= 0 && ya < H ? bits + ya * pitch : nullptr;
      const uint8_t* rb = yb >= 0 && yb < H ? bits + yb * pitch : nullptr;
      uint16_t* d = canvas + (r.y + j) * 800 + r.x;
      for (int i = 0, u = u0; i < r.w; i++, u += st) {
        int xa = u >> 16, xb = (u + half) >> 16, sum = 0;
        if (xa >= 0 && xa < W) { int q = (xa & 1) ? 0 : 4; if (ra) sum += ra[xa >> 1] >> q & 15; if (rb) sum += rb[xa >> 1] >> q & 15; }
        if (xb >= 0 && xb < W) { int q = (xb & 1) ? 0 : 4; if (ra) sum += ra[xb >> 1] >> q & 15; if (rb) sum += rb[xb >> 1] >> q & 15; }
        if (sum) mix(d[i], c, sum * 17 / 4);
      }
    }
    x += g->adv * k;
  }
}
