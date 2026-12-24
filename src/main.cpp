// Chess alarm clock: the alarm only stops when you solve a chess puzzle.
#pragma GCC optimize("Os")  // this compiler crashes on this file at -O2
#include <Arduino.h>
#include <Preferences.h>
#include <sys/time.h>
#include <algorithm>
#include <vector>
#include "config.h"
#include "games.h"
#include "gfx.h"
#include "net.h"
#include "panel.h"
#include "replay.h"
#include "sound.h"

enum Screen { HOME, SET, LIST, RING, DONE, SETTINGS, WIFI, VOLUME, PLAY, USER };
enum Id { NONE, B_LIST, B_ADD, B_GEAR, B_BACK, B_SAVE, B_HINT, B_DONE, B_TEST, B_WIFI, B_ZPREV, B_ZNEXT, B_VDOWN, B_VUP, B_BYHAND, B_VOL, B_PLAY, B_NEXT, B_USER, B_KEEP, B_DEL, B_KEY = 64, B_KEY_LAST = 127 };
enum Style { GREEN, DARK, CHEVRON, GEAR, SPEAKER };
struct Btn { Rect r; const char* label; Style st; Id id; };
struct Alarm { uint8_t h, m, on; };

static const uint16_t BG_A = RGB(0x181818), BG_B = RGB(0x202020), INK = RGB(0xffffff), MUTE = RGB(0xa5a9b1), SOFT = RGB(0xc9ccd2),
  GO = RGB(0x6BA14F), PANEL = RGB(0x292c31), OFFC = RGB(0x4a4e56), BLACK = 0, BADC = RGB(0xff9488),
  SQ_L = RGB(0xEBECD1), SQ_D = RGB(0x739455), YEL = RGB(0xf5c654), RED = RGB(0xef6a5b), DONE_SQ = RGB(0x2f7d3b), SIDE = RGB(0x202020);
static const Rect ALL = {0, 0, 800, 480};

static Preferences prefs;
static Screen scr = HOME, backTo = HOME;
static std::vector<Btn> btns;
static std::vector<Rect> dirty;
static std::vector<Alarm> alarms;
static int zone = 0, volume = 6; static String user;  // user: whose chess.com games play on the home screen
static Id pressed = NONE;

static void inval(const Rect& r) {
  Rect c = r.cut(ALL); if (!c.w || !c.h) return;
  for (auto& d : dirty) if (d.hits(c)) {
    int x = min(d.x, c.x), y = min(d.y, c.y); d = {x, y, max(d.x + d.w, c.x + c.w) - x, max(d.y + d.h, c.y + c.h) - y}; return;
  }
  dirty.push_back(c);
}
static void go(Screen s);

// ---------------------------------------------------------------- time
static bool timeOk() { return time(nullptr) > 1700000000; }
static tm local() { time_t t = time(nullptr); tm l; localtime_r(&t, &l); return l; }
static void setClock(int h, int m) {
  time_t t = timeOk() ? time(nullptr) : 1798200000;  // any recent date will do if it is unknown
  tm l; localtime_r(&t, &l); l.tm_hour = h; l.tm_min = m; l.tm_sec = 0; l.tm_isdst = -1;
  timeval v = {mktime(&l), 0}; settimeofday(&v, nullptr);
}
static void fmtTime(char* o, char* ap, int h, int m) { sprintf(o, "%d:%02d", h % 12 ? h % 12 : 12, m); strcpy(ap, h < 12 ? "AM" : "PM"); }
static bool timeTrouble(char* o) {  // why the clock doesn't know the time, up to 60 characters
  if (timeOk()) return false;
  if (netProblem()) sprintf(o, "%s. Tap the gear to fix it.", netProblem());
  else strcpy(o, wifiSaved == 1 && millis() < 40000 ? "Getting the time..." : "Tap the gear to set the time");
  return true;
}
static void saveAlarms() { if (alarms.size()) prefs.putBytes("alarms", alarms.data(), alarms.size() * sizeof(Alarm)); else prefs.remove("alarms"); }

// ---------------------------------------------------------------- pieces shared by both boards
struct Piece { uint8_t art; bool live, mv, moving; int8_t fade; int a;  // fade: 1 appearing, -1 leaving; a: opacity
  float x, y, x0, y0, x1, y1; uint32_t t0; int dur; };
struct Board {
  Piece p[32]; int n; int8_t at[64]; bool flip; int ox, step;
  float sx(int s) { return ox + (flip ? 7 - s % 8 : s % 8) * step; }
  float sy(int s) { return (flip ? s / 8 : 7 - s / 8) * 60; }
  void clear(bool f, int o, int st) { step = st; n = 0; flip = f; ox = o; memset(at, -1, 64); }
  void put(int s, char c) {
    const char* k = "pnbrqk"; char l = tolower(c);
    Piece q = {}; q.art = (strchr(k, l) - k) + (c == l ? 6 : 0); q.live = true; q.a = 255; q.x = q.x1 = sx(s); q.y = q.y1 = sy(s);
    p[n] = q; at[s] = n++;
  }
  Rect box(const Piece& q) { return {(int)floorf(q.x) - 1, (int)floorf(q.y) - 1, 63, 63}; }
  void slide(Piece& q, float x, float y, int dur) { q.x0 = q.x; q.y0 = q.y; q.x1 = x; q.y1 = y; q.t0 = millis(); q.dur = dur; q.moving = true; }
  Piece* take(int s) { if (at[s] < 0) return nullptr; Piece* q = &p[at[s]]; at[s] = -1; return q; }
  Piece* carry(int f, int t, int dur) { int i = at[f]; if (i < 0) return nullptr; at[f] = -1; at[t] = i; slide(p[i], sx(t), sy(t), dur); return &p[i]; }
  bool animate(bool show) {
    bool any = false; uint32_t now = millis();
    for (int i = 0; i < n; i++) if (p[i].moving && (int32_t)(now - p[i].t0) >= 0) {
      Piece& q = p[i]; any = true; if (show) inval(box(q));
      float t = min(1.f, (now - q.t0) / (float)q.dur), e = t * t * (3 - 2 * t);
      q.x = q.x0 + (q.x1 - q.x0) * e; q.y = q.y0 + (q.y1 - q.y0) * e; if (q.fade) q.a = 255 * (q.fade > 0 ? t : 1 - t);
      if (t >= 1) { q.moving = false; if (q.fade < 0) q.live = false; q.fade = 0; }
      if (show) inval(box(q));
    }
    return any;
  }
};
static const uint8_t* art(int i) { return PIECES + i * 60 * 60 * 3; }

// ---------------------------------------------------------------- one-second beat
static bool beat = false;  // true for one pass of loop() as the clock's second changes; the background game moves on it
static void beatTick() {
  static time_t sec = 0; static uint32_t at = 0;
  uint32_t now = millis(); time_t t = time(nullptr); beat = false;
  if (t != sec) { sec = t; if (now - at >= 400) { beat = true; at = now; } }  // ignores the tiny jump when WiFi corrects the clock
}

// ---------------------------------------------------------------- background game (home screen only)
static Board show;
static int gameNo = 0, ply = 0, plies = 0, loser = -1; static bool theirs = false;  // loser: the piece that falls over at the end, -1 in a draw
static uint8_t theirMoves[MAX_PLIES * 6]; static const uint8_t* moves; static int endKing = -1; static char playing[80];  // playing: the line on the home screen about this game
 static uint32_t gameNext, endAt; static float tilt = 0; static int fade = 255;
static void gameReset() {  // the player's next chess.com game, or a built-in one if there is none
  int king = -1; GameInfo g; int n = gamesTake(theirMoves, king, g); theirs = n > 0; strcpy(playing, "Built-in game");
  if (theirs) {
    moves = theirMoves; plies = n; time_t t = g.ended; tm l; localtime_r(&t, &l); char mon[8]; strftime(mon, sizeof mon, "%b", &l);
    char at[8], ap[4]; fmtTime(at, ap, l.tm_hour, l.tm_min);
    snprintf(playing, sizeof playing, "%s game on %s %d, %d %s %s", g.user, mon, l.tm_mday, l.tm_year + 1900, at, ap);
  }
  else { const uint16_t* g = GAME_INDEX + gameNo * 3; moves = GAME_MOVES + g[0] * 6; plies = g[1]; king = g[2]; gameNo = (gameNo + 1) % GAME_COUNT; }
  endKing = king;
  show.clear(false, 160, 60); ply = 0; tilt = 0; endAt = 0;  // centred 8x8 board, 60 px squares
  const char* back = "rnbqkbnr";
  for (int f = 0; f < 8; f++) { show.put(f, toupper(back[f])); show.put(8 + f, 'P'); show.put(48 + f, 'p'); show.put(56 + f, back[f]); }
  // Set the board up: each piece drops onto its own square, both sides together.
  for (int i = 0; i < show.n; i++) {
    Piece& q = show.p[i]; int f = i / 4, pawn = i % 4 == 1 || i % 4 == 2;
    float y = q.y; q.y -= 24; show.slide(q, q.x, y, 260); q.t0 += 500 + (pawn * 8 + f) * 110; q.fade = 1; q.a = 0;
  }
  gameNext = millis() + 2600;  // then one move on every beat
}
static void gameTick() {
  uint32_t now = millis();
  if (endAt) {
    uint32_t t = now - endAt;
    if (t < 900) { float a = 82 * min(1.f, t / 800.f); if (a != tilt) { tilt = a; if (loser >= 0) { Rect b = show.box(show.p[loser]); inval({b.x - 45, b.y - 25, 153, 110}); } } }
    else if (t > 6000) {
      if (t >= 6600) { fade = 255; gameReset(); inval(ALL); return; }
      int f = 255 - (t - 6000) * 255 / 600; if (fade - f > 40) { fade = f; inval(ALL); }
    }
    return;
  }
  if (!theirs && gamesReady()) { loser = -1; endAt = now - 6001; return; }  // the player's games have arrived: fade over to them
  if (!beat || (int32_t)(now - gameNext) < 0) return;
  for (int i = 0; i < show.n; i++) show.p[i].mv = false;  // mv only means "draw on top"
  if (ply >= plies) { loser = endKing < 0 ? -1 : show.at[endKing]; endAt = now; return; }
  const uint8_t* m = moves + ply++ * 6;
  if (m[2] < 64) if (Piece* q = show.take(m[2])) {
    show.slide(*q, q->x, q->y, 350); q->t0 += 350; q->fade = -1;  // fades as the capturing piece lands
  }
  if (Piece* q = show.carry(m[0], m[1], 700)) { q->mv = true; if (m[5] & 127) q->art = (strchr("pnbrqk", m[5] & 127) - "pnbrqk") + (q->art >= 6 ? 6 : 0); }
  if (m[3] < 64) show.carry(m[3], m[4], 700);
}

// ---------------------------------------------------------------- painting helpers
static void checks() {
  // 60 px squares. The 8x8 board is x = 160..640 (a1 dark); the pattern carries on to both edges.
  int c0 = (clip.x + 20) / 60, c1 = (clip.x + clip.w + 19) / 60, r0 = clip.y / 60, r1 = (clip.y + clip.h - 1) / 60;
  for (int r = r0; r <= r1; r++) for (int c = c0; c <= c1; c++) fill(c * 60 - 20, r * 60, 60, 60, ((c + r) & 1) ? BG_B : BG_A);
}
static void drawBtn(const Btn& b) {
  if (!Rect{b.r.x - 6, b.r.y - 3, b.r.w + 12, b.r.h + 12}.hits(clip)) return;  // room for the shadow
  float cx = b.r.x + b.r.w / 2.f, cy = b.r.y + b.r.h / 2.f; bool p = pressed == b.id;
  if (b.st == GEAR) {
    uint16_t c = p ? INK : MUTE; ring(cx, cy, 8.5f, 4.5f, c, 190);
    for (int i = 0; i < 8; i++) { float a = i * PI / 4; line(cx + cosf(a) * 11.5f, cy + sinf(a) * 11.5f, cx + cosf(a) * 14, cy + sinf(a) * 14, 4.5f, c, 190); }
    return;
  }
  if (b.st == SPEAKER) {
    uint16_t c = p ? INK : MUTE; for (int i = 0; i < 9; i++) fill(cx - 5 + i, cy - 5 - i * .9f, 1, 10 + i * 1.8f, c, 190);
    fill(cx - 13, cy - 5, 8, 10, c, 190);
    for (int i = -4; i < 4; i++) for (int r = 10; r <= 16; r += 6) line(cx + 2 + r * cosf(i * .2f), cy + r * sinf(i * .2f), cx + 2 + r * cosf((i + 1) * .2f), cy + r * sinf((i + 1) * .2f), 2.5f, c);
    return;
  }
  shadow(b.r.x, b.r.y + 3, b.r.w, b.r.h, 10, 6, 150);
  static const Face GREEN_FACE = {0xa9cd6c, 0x92ba5e, 0x6c9852, 0x648e4d, 0x507442}, DARK_FACE = {0x4b4947, 0x3c3a38, 0x31302e, 0x2b2a28, 0x1f1e1c};
  const bool green = b.st == GREEN; button(b.r, 10, green ? GREEN_FACE : DARK_FACE);
  if (p) roundRect(b.r.x, b.r.y, b.r.w, b.r.h, 10, BLACK, 50);
  const uint16_t ink = green ? INK : RGB(0xe1e1e1), under = green ? RGB(0x54793f) : RGB(0x1f1e1c);
  if (b.st == CHEVRON) { line(cx + 4, cy - 10, cx - 5, cy, 3.5f, ink); line(cx - 5, cy, cx + 4, cy + 10, 3.5f, ink); }
  else { const Font& f = b.r.h < 60 && b.label[1] ? B22 : B28; textMid(f, cx, cy + 1, b.label, under, CENTER); textMid(f, cx, cy, b.label, ink, CENTER); }
}
static void bigTime(const Font& f, const Font& fs, int x, int base, int h, int m, uint16_t c) {
  char t[8], ap[4]; fmtTime(t, ap, h, m); text(f, x, base, t, c); text(fs, x + textWidth(f, t) + 8, base, ap, c);
}

// ---------------------------------------------------------------- home
static void paintHome() {
  for (int pass = 0; pass < 2; pass++) for (int i = 0; i < show.n; i++) {
    Piece& q = show.p[i]; if (!q.live || !q.a || q.mv != (pass == 1)) continue;
    int a = 120 * fade / 255 * q.a / 255;
    if (endAt && tilt > 0 && i == loser) spriteTilt(art(q.art), 60, 60, q.x, q.y, tilt, a);
    else if (show.box(q).hits(clip)) sprite(art(q.art), 60, 60, lroundf(q.x), lroundf(q.y), a);
  }
  // Top to bottom: logo, time, game, buttons, with 34 px between each and above and below them all.
  sprite(LOGO_S, 72, 118, 364, 34);
  char t[8] = "-:--", ap[4] = "", s[16], n[64];
  if (timeOk()) { tm l = local(); fmtTime(t, ap, l.tm_hour, l.tm_min); }
  snprintf(s, sizeof s, *ap ? "%s %s" : "%s", t, ap);
  textMid(F176, 400, 250, s, INK, CENTER);
  textMid(F22, 400, 356, timeTrouble(n) ? n : playing, SOFT, CENTER);
}

// ---------------------------------------------------------------- time wheels
struct Wheel {
  int n; bool wrap; Rect r; int x; Align al; float v; int t;
  int get() { return ((t % n) + n) % n; }
  void set(int i) { v = t = i; }
  float lim(float a) { return wrap ? a : constrain(a, 0.f, n - 1.f); }
};
static Wheel W[3] = {{12, true, {96, 0, 184, 372}, 276, RIGHT}, {60, true, {318, 0, 168, 372}, 402, CENTER}, {2, false, {500, 0, 224, 372}, 612, CENTER}};
static const int GAP = 118, MIDY = 186;
static int editing = -1; static bool clockMode = false;
static void openSet(int i, bool clk = false) {
  backTo = clk ? SETTINGS : scr == LIST ? LIST : HOME; editing = i; clockMode = clk;
  int h = clk ? 12 : 7, m = clk ? 0 : 30;  // only if the clock doesn't know the time yet
  if (i >= 0) h = alarms[i].h, m = alarms[i].m; else if (timeOk()) { tm l = local(); h = l.tm_hour; m = l.tm_min; }
  W[0].set(h % 12); W[1].set(m); W[2].set(h > 11); go(SET);
}
static void paintSet() {
  textMid(F118, 303, MIDY, ":", INK, CENTER);
  Rect keep = clip;
  for (int w = 0; w < 3; w++) {
    Wheel& q = W[w]; clip = keep.cut(q.r); if (!clip.w || !clip.h) continue;
    int c = lroundf(q.v);
    for (int i = c - 2; i <= c + 2; i++) {
      if (!q.wrap && (i < 0 || i >= q.n)) continue;
      int k = ((i % q.n) + q.n) % q.n; char s[4];
      if (w == 0) sprintf(s, "%d", k ? k : 12); else if (w == 1) sprintf(s, "%02d", k); else strcpy(s, k ? "PM" : "AM");
      float d = i - q.v, f = min(1.f, fabsf(d)); int g = 255 - 90 * f;
      if (d == 0) textMid(F118, q.x, MIDY, s, INK, q.al);
      else textScaled(F118, q.x, MIDY + d * GAP, s, RGB(g << 16 | (g + (int)(4 * f)) << 8 | min(255, g + (int)(12 * f))), 1 - .52f * f, q.al);
    }
  }
  clip = keep;
}

// ---------------------------------------------------------------- alarm list
static float scroll = 0;
static float scrollMax() { return max(0.f, (int)alarms.size() * 94 + 94 - 480 + 10.f); }
static Rect rowRect(int i) { return {20, 94 + i * 94 - (int)scroll, 760, 84}; }
static void paintList() {
  textMid(F28, 96, 48, "Alarms", INK);
  Rect keep = clip; clip = keep.cut({0, 88, 800, 392});
  if (clip.h) {
    if (alarms.empty()) textMid(F28, 400, 250, "No alarms yet", MUTE, CENTER);
    for (size_t i = 0; i < alarms.size(); i++) {
      Rect r = rowRect(i); if (!r.hits(clip)) continue; Alarm& a = alarms[i]; int cy = r.y + 42;
      roundRect(r.x, r.y, r.w, r.h, 12, PANEL); bigTime(F42, F22, 46, cy + F42.cap / 2, a.h, a.m, a.on ? INK : RGB(0x82868e));
      roundRect(600, cy - 23, 84, 46, 23, a.on ? GO : OFFC); dot(a.on ? 661 : 623, cy, 18, INK);
      uint16_t c = MUTE;  // bin
      line(719, cy - 9, 741, cy - 9, 3, c); line(726, cy - 13, 734, cy - 13, 3, c);
      line(722, cy - 8, 724, cy + 12, 3, c); line(738, cy - 8, 736, cy + 12, 3, c); line(724, cy + 12, 736, cy + 12, 3, c);
    }
  }
  clip = keep;
}
static void tapList(int x, int y) {
  if (y < 94) return;
  for (size_t i = 0; i < alarms.size(); i++) if (rowRect(i).has(x, y)) {
    soundPlay(SFX_START);
    if (x > 700) { alarms.erase(alarms.begin() + i); scroll = min(scroll, scrollMax()); }
    else if (x > 580) alarms[i].on = !alarms[i].on;
    else { openSet(i); return; }
    saveAlarms(); inval(ALL); return;
  }
}

// ---------------------------------------------------------------- settings and WiFi
static int setY(int i) { return 92 + i * 77; }
static void paintSettings() {
  textMid(F28, 96, 48, "Settings", INK);
  char v[12]; sprintf(v, "%d of 10", volume);
  String w = netConnected() ? netName() : String(netProblem() ? netProblem() : "Not connected"); if (w.length() > 26) w = w.substring(0, 25) + "...";
  String who = user.length() ? user : String("Not set"); const char* st = gamesStatus();
  if (user.length() && netConnected() && strcmp(st, "ok")) { if (who.length() > 14) who = who.substring(0, 12) + "..."; who += String(" - ") + (strcmp(st, "waiting") ? st : "checking..."); }
  const char* a[] = {"WiFi", "Chess.com", "Time zone", "Volume", "Time"};
  const char* b[] = {w.c_str(), who.c_str(), ZONES[zone].label, v, netConnected() ? "Set by WiFi" : "Set by hand"};
  for (int i = 0; i < 5; i++) { int y = setY(i); roundRect(20, y, 760, 70, 12, PANEL); textMid(F28, 46, y + 35, a[i], INK); textMid(F22, 220, y + 36, b[i], SOFT); }
}
static char typed[26]; static const char KEYS[] = "1234567890qwertyuiopasdfghjkl-zxcvbnm_";  // everything a chess.com username can contain
static const Rect FIELD = {20, 92, 760, 66};
static void paintUser() {
  textMid(F28, 96, 48, "Whose games to play?", INK);
  roundRect(FIELD.x, FIELD.y, FIELD.w, FIELD.h, 12, PANEL);
  if (*typed) textMid(F28, 46, 125, typed, INK); else textMid(F22, 62, 126, "Chess.com username", MUTE);
  fill(*typed ? 50 + textWidth(F28, typed) : 48, 108, 3, 34, GO);
}
static const Rect SLIDER = {150, 307, 500, 70};
static void paintVolume() {
  textMid(F28, 96, 48, "Alarm volume", INK); char v[8]; sprintf(v, "%d", volume);
  textMid(F118, 400, 215, v, INK, CENTER);
  float x = 170 + (volume - 1) * 460 / 9.f;
  line(170, 342, 630, 342, 14, OFFC); line(170, 342, x, 342, 14, GO); dot(x, 342, 21, INK);
}
static bool sawDown = false;
static void paintWifi() {
  textMid(F28, 96, 48, "Set up WiFi", INK);
  textMid(F22, 400, 140, "On your phone, join the WiFi network", SOFT, CENTER);
  textMid(F62, 400, 196, WIFI_NAME, INK, CENTER);
  textMid(F22, 400, 262, "Then choose your home WiFi on the page that opens.", SOFT, CENTER);
  textMid(F22, 400, 296, "No page? Open 192.168.4.1 in your browser.", MUTE, CENTER);
  if (netProblem()) { char e[60]; sprintf(e, "%s. Try again.", netProblem()); textMid(F22, 400, 336, e, BADC, CENTER); }
}

// ---------------------------------------------------------------- puzzle
static Board bd; static const uint8_t *pz, *turnP; static bool white; static int turnNo, turns, sel = -1, hintSq = -1; static float shake = 0;
static uint8_t mark[64], was[64], lastMove[2];
static int held = -1, drag = -1, over = -1; static bool fresh;  // square being touched, piece being dragged, square it would land on
enum Pend { P_NONE, P_UNBAD, P_REPLY, P_WIN }; static Pend pend; static uint32_t pendAt, ringAt, holdAt, doneAt, playAt; static bool solved, testing, quiet;
enum { M_LAST = 1, M_SEL, M_BAD, M_GOOD };
static const uint8_t* mates() { return turnP + 12; }
static const uint8_t* legal() { return mates() + 1 + mates()[0] * 2; }
static bool isLegal(int f, int t) { const uint8_t* l = legal(); for (int i = 0; i < l[0]; i++) if (l[1 + i * 2] == f && (t < 0 || l[2 + i * 2] == t)) return true; return false; }
static uint8_t code(int s) { bool d = sel >= 0 && isLegal(sel, s); return mark[s] | (s == sel) << 3 | d << 4 | (s == hintSq) << 5; }
static void boardDiff() { for (int s = 0; s < 64; s++) { uint8_t c = code(s); if (c != was[s]) { was[s] = c; inval({(int)bd.sx(s), (int)bd.sy(s), 60, 60}); } } }
static uint32_t daily = 0;  // the chess.com daily puzzle on the board, or 0
static void markLast() { for (int s : lastMove) if (s < 64) mark[s] = M_LAST; }  // the daily puzzle starts without one
static void loadPuzzle(const uint8_t* p) {
  solved = false; held = drag = over = -1;
  pz = p; white = pz[64]; turns = pz[67]; turnNo = 0; turnP = pz + 68; sel = hintSq = -1; pend = P_NONE; shake = 0;
  bd.clear(!white, 0, 60); for (int s = 0; s < 64; s++) if (pz[s]) bd.put(s, pz[s]);
  lastMove[0] = pz[65]; lastMove[1] = pz[66]; memset(mark, 0, 64); markLast(); for (int s = 0; s < 64; s++) was[s] = code(s);
}
// The alarm uses chess.com's daily puzzle. Once that has been solved, or if it couldn't be downloaded, it works
// through the clock's own puzzles in order, so none repeats. "Test alarm" always shows the daily puzzle.
static void startRing(bool button = false) {
  static uint8_t* mem = (uint8_t*)ps_malloc(DAILY_MAX); daily = dailyTake(mem); if (!button && daily == prefs.getUInt("solved", 0)) daily = 0;
  testing = button;
  if (daily) loadPuzzle(mem);
  else { int i = prefs.getInt("puzzle", esp_random() % PUZZLE_COUNT) % PUZZLE_COUNT; prefs.putInt("puzzle", (i + 1) % PUZZLE_COUNT);
  loadPuzzle(PUZZLES + PUZZLE_OFF[i]); }
  ringAt = millis(); holdAt = 0; quiet = false; soundVolume(volume); soundRing(true); if (button) soundPlay(SFX_START); go(RING);
}
static void startPlay() {  // puzzles for fun: random ones, with sound effects
  static int last = -1; int i; do i = esp_random() % PUZZLE_COUNT; while (i == last); last = i;
  daily = 0; loadPuzzle(PUZZLES + PUZZLE_OFF[i]); playAt = millis(); soundPlay(SFX_START); go(PLAY);
}
// Sound effects belong to the puzzles for fun; during an alarm only the alarm plays.
static void effect(Sfx s, Sfx then = SFX_NONE) { if (scr == PLAY) soundPlay(s, then); }
static void stopRing(Screen to) { soundRing(false); soundVolume(volume); doneAt = millis(); go(to); }
static void paintRing() {
  if (clip.x < 480) {
    Rect keep = clip; clip = keep.cut({0, 0, 480, 480}); int dx = lroundf(shake); if (dx) fill(0, 0, 480, 480, SIDE);
    for (int s = 0; s < 64; s++) {
      int x = bd.sx(s) + dx, y = bd.sy(s); if (!Rect{x, y, 60, 60}.hits(clip)) continue;
      fill(x, y, 60, 60, ((s / 8 + s % 8) & 1) ? SQ_L : SQ_D);
      if (mark[s] == M_LAST) fill(x, y, 60, 60, YEL, 136); if (mark[s] == M_BAD) fill(x, y, 60, 60, RED, 204); if (mark[s] == M_GOOD) fill(x, y, 60, 60, DONE_SQ, 204);
      if (s == sel) fill(x, y, 60, 60, YEL, 204);
      if (s == hintSq) { fill(x, y, 60, 5, YEL); fill(x, y + 55, 60, 5, YEL); fill(x, y, 5, 60, YEL); fill(x + 55, y, 5, 60, YEL); }
    }
    if (over >= 0) dot(bd.sx(over) + 30, bd.sy(over) + 30, 54, SIDE, 80);  // big enough to see around a fingertip
    for (int pass = 0; pass < 2; pass++) for (int i = 0; i < bd.n; i++) { Piece& q = bd.p[i]; if (q.live && i != drag && q.moving == (pass == 1)) sprite(art(q.art), 60, 60, lroundf(q.x) + dx, lroundf(q.y)); }
    if (sel >= 0) for (int s = 0; s < 64; s++) if (isLegal(sel, s)) {
      float x = bd.sx(s) + 30, y = bd.sy(s) + 30; if (bd.at[s] >= 0) ring(x, y, 25, 5, SIDE, 100); else dot(x, y, 9, SIDE, 100);
    }
    if (drag >= 0) { Piece& q = bd.p[drag]; sprite(art(q.art), 60, 60, lroundf(q.x), lroundf(q.y)); }
    clip = keep;
  }
  if (clip.x + clip.w > 480) {
    fill(480, 0, 320, 480, SIDE); tm l = local();
    if (scr == PLAY) { if (timeOk()) bigTime(F42, F28, 580, 46 + F42.cap / 2, l.tm_hour, l.tm_min, INK); }
    else if (timeOk()) bigTime(F62, F28, 504, 26 + F62.cap, l.tm_hour, l.tm_min, INK); else text(F62, 504, 26 + F62.cap, "-:--", INK);
    roundRect(504, 184, 58, 58, 10, SQ_D); sprite(art(white ? 5 : 11), 60, 60, 503, 182);
    textMid(F28, 576, 213, solved ? "Solved!" : white ? "White to move" : "Black to move", INK);
    if (daily) textMid(F22, 504, 282, "Chess.com daily puzzle", SOFT);
  }
}
static void after(Pend p, int ms) { pend = p; pendAt = millis() + ms; }
static void play(const uint8_t* m, int dur = 280) {
  if (m[2] < 64) if (Piece* q = bd.take(m[2])) { q->live = false; inval(bd.box(*q)); }
  if (Piece* q = bd.carry(m[0], m[1], dur)) if (m[5] & 127) q->art = (strchr("pnbrqk", m[5] & 127) - "pnbrqk") + (q->art >= 6 ? 6 : 0);
  if (m[3] < 64) bd.carry(m[3], m[4], 280);
}
static Sfx moveSound(const uint8_t* m, bool yours) {  // one sound per move: the most important thing about it
  return m[5] & 128 ? SFX_CHECK : m[5] & 127 ? SFX_PROMOTE : m[3] < 64 ? SFX_CASTLE : m[2] < 64 ? SFX_CAPTURE : yours ? SFX_MOVE : SFX_REPLY;
}
static int squareAt(int x, int y) {
  if (x < 0 || x > 479 || y < 0 || y > 479) return -1;
  int f = x / 60, r = 7 - y / 60; if (!white) f = 7 - f, r = 7 - r; return r * 8 + f;
}
static void moveTo(int s, int dur = 280) {  // the selected piece tries to move to square s
  int a = sel; sel = hintSq = -1; const uint8_t* M = mates(); bool exact = turnP[0] == a && turnP[1] == s, mate = false;
  for (int i = 0; i < M[0]; i++) if (M[1 + i * 2] == a && M[2 + i * 2] == s) mate = true;
  if (!exact && !mate) {
    mark[s] = M_BAD; effect(SFX_BAD); after(P_UNBAD, 600); boardDiff(); return;
  }
  memset(mark, 0, 64);
  uint8_t alt[6] = {(uint8_t)a, (uint8_t)s, (uint8_t)(bd.at[s] >= 0 ? s : 255), 255, 255, 0};
  if (bd.at[a] >= 0 && bd.p[bd.at[a]].art % 6 == 0 && (s > 55 || s < 8)) alt[5] = 'q';
  alt[5] |= 128;  // an alternative is only accepted if it's checkmate
  const Sfx snd = moveSound(exact ? turnP : alt, true);
  play(exact ? turnP : alt, dur); mark[a] = mark[s] = M_GOOD; boardDiff();
  if (mate || turnP[6] == 255) { soundRing(false); effect(snd, SFX_WIN); after(P_WIN, scr == PLAY ? 400 : 1400); }
  else { effect(snd); after(P_REPLY, 900); }
}
static void tapBoard(int s) {
  if (pend != P_NONE || solved || s < 0) return;
  if (sel >= 0 && isLegal(sel, s)) moveTo(s); else { sel = s != sel && isLegal(s, -1) ? s : -1; boardDiff(); }
}
// Pieces can be dragged or tapped. Touching one picks it up; it follows once the finger moves.
static void pickUp(int s) { held = -1; if (s >= 0 && isLegal(s, -1)) { held = s; fresh = sel != s; sel = s; boardDiff();
  if (scr == RING && !quiet) { quiet = true; soundVolume(min(volume, PLAYING_VOLUME)); } } }  // awake and playing: quieter, but on until it's solved
static void halo(int s) { if (s >= 0) inval({(int)bd.sx(s) - 26, (int)bd.sy(s) - 26, 112, 112}); }
static void dragTo(int x, int y) {
  if (drag < 0) { drag = bd.at[held]; if (drag < 0) return; bd.p[drag].moving = false; }
  Piece& q = bd.p[drag]; float nx = min(x, 480) - 30, ny = y - 30;
  if (nx != q.x || ny != q.y) { inval(bd.box(q)); q.x = nx; q.y = ny; inval(bd.box(q)); }
  int s = squareAt(x, y); if (s != over) { halo(over); over = s; halo(over); }
}
static void letGo(int x, int y) {
  int a = held, d = drag, s = over; halo(over); held = drag = over = -1;
  if (d >= 0) {
    if (s >= 0 && s != a && isLegal(a, s)) moveTo(s, 90);
    if (bd.at[a] == d) bd.slide(bd.p[d], bd.sx(a), bd.sy(a), 160);  // not moved: back where it came from
  } else if (a < 0) tapBoard(squareAt(x, y));
  else if (!fresh) { sel = -1; boardDiff(); }  // tapped again: put it down
}
static void layout();
static void puzzleTick(bool down, int x, int y) {  // both the alarm puzzle and the ones for fun
  uint32_t now = millis(); static float lastShake;
  bd.animate(true);
  shake = pend == P_UNBAD && pendAt - now > 300 && pendAt - now <= 600 ? 7 * sinf((pendAt - now) * TWO_PI / 150) : 0;
  if (lroundf(shake) != lroundf(lastShake)) { lastShake = shake; inval({0, 0, 480, 480}); }
  if (pend != P_NONE && (int32_t)(now - pendAt) >= 0) {
    Pend p = pend; pend = P_NONE;
    if (p == P_UNBAD) { memset(mark, 0, 64); markLast(); boardDiff(); }
    if (p == P_REPLY) {
      const uint8_t* m = turnP + 6; play(m); memset(mark, 0, 64); mark[m[0]] = mark[m[1]] = M_LAST; lastMove[0] = m[0]; lastMove[1] = m[1];
      const uint8_t* l = legal(); turnP = l + 1 + l[0] * 2; turnNo++; effect(moveSound(m, false)); boardDiff();
    }
    if (p == P_WIN && scr == RING) { if (daily && !testing) prefs.putUInt("solved", daily); stopRing(DONE); return; }
    if (p == P_WIN) { solved = true; layout(); inval({480, 110, 320, 370}); }
  }
  if (scr == PLAY) { if (down) playAt = now; if (now - playAt > 10 * 60000UL) go(HOME); return; }  // back to the clock when left alone

  // Holding a finger still anywhere stops the alarm. Dragging a piece doesn't count, however long it takes.
  static int hx, hy; static uint32_t touched; static bool moved;
  if (down) { touched = now; if (!holdAt) { holdAt = now; hx = x; hy = y; moved = false; } else if (hypotf(x - hx, y - hy) > 25) moved = true; }
  if (now - touched >= 100) holdAt = 0;  // the touch panel sometimes loses a finger for a moment
  if (holdAt && !moved && now - holdAt > ESCAPE_HOLD_MS) { stopRing(HOME); return; }
  if (now - ringAt > RING_LIMIT_MIN * 60000UL) stopRing(HOME);
}

// ---------------------------------------------------------------- navigation
static Btn fit(int x, int y, int h, const char* s, Style st, Id id) { return {{x, y, textWidth(h < 60 ? B22 : B28, s) + (h < 60 ? 44 : 68), h}, s, st, id}; }
static Btn mid(int cx, int y, const char* s, Style st, Id id) { Btn b = fit(0, y, 64, s, st, id); b.r.x = cx - b.r.w / 2; return b; }
static Btn right(int xr, int y, int h, const char* s, Style st, Id id) { Btn b = fit(0, y, h, s, st, id); b.r.x = xr - b.r.w; return b; }
static void layout() {
  btns.clear(); const Btn back = {{20, 18, 56, 56}, "", CHEVRON, B_BACK};
  switch (scr) {
    case HOME: { Btn a = fit(0, 398, 48, "View alarms", DARK, B_LIST), p = fit(0, 398, 48, "Play puzzles", DARK, B_PLAY), b = fit(0, 398, 48, "Set alarm", GREEN, B_ADD);
      p.r.x = 400 - (p.r.w + a.r.w + b.r.w + 40) / 2; a.r.x = p.r.x + p.r.w + 20; b.r.x = a.r.x + a.r.w + 20; btns = {p, a, b, {{10, 10, 60, 60}, "", SPEAKER, B_VOL}, {{730, 10, 60, 60}, "", GEAR, B_GEAR}}; break; }
    case SET: btns = {back, mid(400, 388, clockMode ? "Set time" : editing >= 0 ? "Save alarm" : "Set alarm", GREEN, B_SAVE)}; break;
    case LIST: btns = {back}; if (alarms.size() < 10) btns.push_back(right(780, 18, 54, "New alarm", GREEN, B_ADD)); break;
    case RING: btns = {{{504, 388, 272, 64}, "Show a hint", DARK, B_HINT}}; break;
    case PLAY: btns = {{{504, 18, 56, 56}, "", CHEVRON, B_BACK}, {{504, 388, 272, 64}, "Next puzzle", GREEN, B_NEXT}};
      if (!solved) btns.push_back({{504, 306, 272, 64}, "Show a hint", DARK, B_HINT}); break;
    case DONE: btns = {mid(400, 372, "Done", GREEN, B_DONE)}; break;
    case SETTINGS: btns = {back, right(780, 18, 54, "Test alarm", GREEN, B_TEST), right(764, setY(0) + 8, 54, "Set up", DARK, B_WIFI), right(764, setY(1) + 8, 54, "Change", DARK, B_USER),
      {{636, setY(2) + 8, 58, 54}, "<", DARK, B_ZPREV}, {{706, setY(2) + 8, 58, 54}, ">", DARK, B_ZNEXT}, right(764, setY(3) + 8, 54, "Change", DARK, B_VOL),
      right(764, setY(4) + 8, 54, "Set by hand", DARK, B_BYHAND)}; break;
    case VOLUME: btns = {back, {{50, 310, 64, 64}, "-", DARK, B_VDOWN}, {{686, 310, 64, 64}, "+", DARK, B_VUP}}; break;
    case USER: {
      static char cap[sizeof KEYS][2]; btns = {back, right(780, 18, 54, "Save", GREEN, B_KEEP), {{628, 398, 152, 66}, "Delete", DARK, B_DEL}};
      for (int i = 0; KEYS[i]; i++) { cap[i][0] = KEYS[i]; btns.push_back({{20 + i % 10 * 76, 170 + i / 10 * 76, 68, 66}, cap[i], DARK, (Id)(B_KEY + i)}); }
      break; }
    case WIFI: btns = {back, mid(400, 372, "Set time by hand", DARK, B_BYHAND)}; break;
  }
}
static void go(Screen s) {
  if (scr == WIFI && s != WIFI) netPortal(false);
  if (s == WIFI) { sawDown = !netConnected(); netPortal(true); }
  if (s == LIST && scr != SET) scroll = 0;
  scr = s; gamesPause(s == RING || s == PLAY || s == WIFI); pressed = NONE; layout(); dirty.clear(); inval(ALL);
}
static void paint() {
  if (scr != RING && scr != PLAY) checks();
  switch (scr) {
    case HOME: paintHome(); break; case SET: paintSet(); break; case LIST: paintList(); break; case RING: case PLAY: paintRing(); break;
    case SETTINGS: paintSettings(); break; case WIFI: paintWifi(); break; case VOLUME: paintVolume(); break; case USER: paintUser(); break;
    case DONE: 
      sprite(LOGO_L, 108, 177, 346, 24); text(F62, 400, 272, MSG_TITLE, INK, CENTER); textMid(F28, 400, 318, MSG_LINE, SOFT, CENTER); break;
  }
  for (auto& b : btns) drawBtn(b);
}
static void setZone(int z) { zone = z; netZone(z); prefs.putInt("zone", z); inval(ALL); }
static void setVol(int v, bool done = true) {  // plays the alarm tune once you have settled on a level
  volume = constrain(v, 1, 10); soundVolume(volume); inval({130, 135, 540, 250}); if (done) { prefs.putInt("vol10", volume); soundPlay(SFX_TEST); }
}
static void setUser(const char* u) { if (user == u) return; user = u; prefs.putString("user", u); gamesUser(u); theirs = false; }  // theirs = false: switch as soon as a game arrives
static Screen volBack = HOME;
static void act(Id id) {
  const bool silent = scr == RING || id == B_TEST || id == B_PLAY || id == B_NEXT;  // silent in an alarm; the rest play it themselves
  switch (id) {
    case B_LIST: go(LIST); break; case B_ADD: openSet(-1); break; case B_GEAR: go(SETTINGS); break;
    case B_BACK: go(scr == SET ? backTo : scr == WIFI || scr == USER ? SETTINGS : scr == VOLUME ? volBack : HOME); break;
    case B_VOL: volBack = scr; go(VOLUME); break;
    case B_SAVE: {
      uint8_t h = W[0].get() + 12 * W[2].get(), m = W[1].get();
      if (clockMode) { setClock(h, m); go(HOME); break; }
      if (editing >= 0) alarms.erase(alarms.begin() + editing);
      for (size_t i = alarms.size(); i--;) if (alarms[i].h == h && alarms[i].m == m) alarms.erase(alarms.begin() + i);
      alarms.push_back({h, m, 1});
      std::sort(alarms.begin(), alarms.end(), [](const Alarm& a, const Alarm& b) { return a.h * 60 + a.m < b.h * 60 + b.m; });
      saveAlarms(); go(backTo); break; }
    case B_HINT: if (pend == P_NONE) { sel = -1; hintSq = turnP[0]; boardDiff(); } break;
    case B_DONE: go(HOME); break; case B_TEST: startRing(true); break; case B_WIFI: go(WIFI); break; case B_PLAY: case B_NEXT: startPlay(); break;
    case B_ZPREV: setZone((zone + ZONE_COUNT - 1) % ZONE_COUNT); break; case B_ZNEXT: setZone((zone + 1) % ZONE_COUNT); break;
    case B_VDOWN: setVol(volume - 1); break; case B_VUP: setVol(volume + 1); break; case B_BYHAND: openSet(-1, true); break;
    case B_USER: strlcpy(typed, user.c_str(), sizeof typed); go(USER); break;
    case B_KEEP: setUser(typed); go(SETTINGS); break;
    case B_DEL: if (*typed) typed[strlen(typed) - 1] = 0; inval(FIELD); break;
    default: if (id >= B_KEY) { size_t n = strlen(typed); if (n < sizeof typed - 1) { typed[n] = KEYS[id - B_KEY]; typed[n + 1] = 0; } inval(FIELD); }
  }
  if (id >= B_KEY || id == B_DEL) soundPlay(SFX_MOVE);
  else if (!silent) soundPlay(SFX_START, id == B_VDOWN || id == B_VUP ? SFX_TEST : SFX_NONE);
}

// ---------------------------------------------------------------- touch
static struct { int x0, y0, x1, y1; uint32_t t0; int dur; } fake;  // finger simulated over USB for testing
static bool finger(int& x, int& y) {
  if (fake.dur) {
    uint32_t t = millis() - fake.t0; if (t >= (uint32_t)fake.dur) { fake.dur = 0; return false; }
    x = fake.x0 + (fake.x1 - fake.x0) * (int)t / fake.dur; y = fake.y0 + (fake.y1 - fake.y0) * (int)t / fake.dur; return true;
  }
  return touchRead(x, y);
}
static void input(bool down, int x, int y) {
  static bool was_; static int x0, y0, lx, ly, wheel = -1; static float v0; static bool moved, slide, board, tried; static Screen on; static float vel; static uint32_t lt, seen;
  if (down) seen = millis(); else if (was_ && drag >= 0 && millis() - seen < 50) { down = true; x = lx; y = ly; }  // a brief lost touch doesn't drop the piece
  if (down && !was_) {
    x0 = lx = x; y0 = ly = y; moved = false; on = scr; wheel = -1; vel = 0; lt = millis(); slide = scr == VOLUME && SLIDER.has(x, y);
    for (auto& b : btns) if (b.r.has(x, y)) { pressed = b.id; inval(b.r); }
    if (pressed == NONE && scr == SET) for (int i = 0; i < 3; i++) if (W[i].r.has(x, y)) { wheel = i; v0 = W[i].v; }
    if (scr == LIST) v0 = scroll;
    board = (scr == RING || scr == PLAY) && pressed == NONE && x < 480; tried = false;
  }
  if (down && board && on == scr) {
    if (!tried && pend == P_NONE && !solved) { tried = true; pickUp(squareAt(x0, y0)); }
    if (held >= 0 && (drag >= 0 || hypotf(x - x0, y - y0) > 8)) dragTo(x, y);
  }
  if (down && slide && on == scr) { int v = constrain((int)lroundf((x - 170) * 9 / 460.f) + 1, 1, 10); if (v != volume) setVol(v, false); lx = x; ly = y; }
  else if (down && was_ && on == scr) {
    if (abs(y - y0) > 8 || abs(x - x0) > 20) moved = true;
    uint32_t n = millis();
    if (wheel >= 0 && moved) {
      Wheel& w = W[wheel]; float o = w.v; w.v = w.lim(v0 - (y - y0) / (float)GAP);
      if (n > lt) { vel = vel * .7f + .3f * (w.v - o) / (n - lt); lt = n; }
      if (w.v != o) inval(w.r);
    }
    if (scr == LIST && pressed == NONE && moved) { float o = scroll; scroll = constrain(v0 - (y - y0), 0.f, scrollMax()); if (o != scroll) inval({0, 88, 800, 392}); }
    lx = x; ly = y;
  } else if (!down && was_) {
    Id p = pressed; pressed = NONE;
    if (on == scr) {
      if (p != NONE) { for (size_t i = 0; i < btns.size(); i++) if (btns[i].id == p) { inval(btns[i].r); if (btns[i].r.has(lx, ly)) { act(p); break; } } }
      else if (slide) setVol(volume);
      else if (wheel >= 0) { Wheel& w = W[wheel]; w.t = lroundf(w.lim(moved ? w.v + constrain(vel * 180, -8.f, 8.f) : w.t + (y0 < 126 ? -1 : y0 > 246 ? 1 : 0))); }
      else if (scr == LIST && !moved) tapList(lx, ly);
      else if (board) letGo(lx, ly);
    }
    wheel = -1;
  }
  was_ = down;
  static uint32_t lw; float dt = min(50u, (unsigned)(millis() - lw)); lw = millis();
  if (scr == SET) for (int i = 0; i < 3; i++) if (!(down && wheel == i) && W[i].v != W[i].t) {
    Wheel& w = W[i]; w.v += (w.t - w.v) * (1 - expf(-dt / 70)); if (fabsf(w.t - w.v) < .006f) w.v = w.t; inval(w.r);
  }
}

// ---------------------------------------------------------------- USB test commands: tap, drag, shot, mute, time, ring, state
static bool verbose = false;
static uint32_t frameMax, paintUs, frames;
static void console() {
  static String s;
  while (Serial.available()) {
    char c = Serial.read(); if (c != '\n') { s += c; continue; }
    int a = 0, b = 0, d = 0, e = 0, ms = 400;
    if (sscanf(s.c_str(), "tap %d %d", &a, &b) == 2) fake = {a, b, a, b, millis(), 80};
    else if (sscanf(s.c_str(), "hold %d %d %d", &a, &b, &d) == 3) fake = {a, b, a, b, millis(), d};
    else if (sscanf(s.c_str(), "drag %d %d %d %d %d", &a, &b, &d, &e, &ms) >= 4) fake = {a, b, d, e, millis(), ms};
    else if (sscanf(s.c_str(), "time %d %d", &a, &b) == 2) setClock(a, b);
    else if (sscanf(s.c_str(), "mute %d", &a) == 1) soundMute(a);
    else if (sscanf(s.c_str(), "panel %d %d", &a, &b) == 2) panelTune(a, b);
    else if (sscanf(s.c_str(), "stress %d", &a) == 1) gamesStress = a;
    else if (s == "verbose") verbose = true;
    else if (s == "panel") { Serial.printf("PANEL frames=%u late=%u resync=%u max_copy=%uus max_behind=%u\n", panelStats.frames, panelStats.late, panelStats.resync, panelStats.maxCopyUs, panelStats.maxBehind); panelStats.maxBehind = 0; panelStats.frames = panelStats.late = panelStats.resync = panelStats.maxCopyUs = 0; }
    else if (s == "sound") Serial.printf("SOUND pos=%d at %u recent=%s\n", soundPos(), millis(), soundLog());
    else if (sscanf(s.c_str(), "puzzle %d", &a) == 1) prefs.putInt("puzzle", a % PUZZLE_COUNT);
    else if (s == "ring") startRing();
    else if (s.startsWith("user ")) setUser(s.substring(5).c_str());
    else if (s == "games") Serial.printf("GAMES user=%s %s daily=%s theirs=%d ready=%d ply=%d/%d checks=%d code=%d\n", user.c_str(), gamesStatus(), dailyStatus(), theirs, gamesReady(), ply, plies, gamesChecks, gamesCode);
    else if (s == "board") {
      char o[65]; for (int i = 0; i < 64; i++) { int k = show.at[i]; char c = k < 0 ? '.' : "pnbrqk"[show.p[k].art % 6]; o[i] = k >= 0 && show.p[k].art < 6 ? toupper(c) : c; } o[64] = 0;
      Serial.printf("BOARD %d %d %s\n", gameNo, ply, o);
    }
    else if (s == "wheels") Serial.printf("WHEELS %d:%02d edit=%d alarms=%d\n", W[0].get() + 12 * W[2].get(), W[1].get(), editing, (int)alarms.size());
    else if (s == "state") {
      Serial.printf("STATE scr=%d vol=%d wifi=%d saved=%d timeok=%d frame_max=%ums frames=%u paint=%uus heap=%u low=%u stack=%u puzzle=%d", scr, volume, netConnected(), wifiSaved, timeOk(), frameMax, frames, frames ? paintUs / frames : 0, ESP.getFreeHeap(), ESP.getMinFreeHeap(), uxTaskGetStackHighWaterMark(NULL), prefs.getInt("puzzle", -1));
      if (scr == RING || scr == PLAY) Serial.printf(" quiet=%d daily=%u turn=%d/%d move=%d,%d white=%d solved=%d sel=%d drag=%d over=%d n=%d", quiet, daily, turnNo, turns, turnP[0], turnP[1], white, solved, sel, drag, over, daily ? -1 : (int)(std::upper_bound(PUZZLE_OFF, PUZZLE_OFF + PUZZLE_COUNT, (uint32_t)(pz - PUZZLES)) - PUZZLE_OFF - 1));
      Serial.println(); frameMax = frames = paintUs = 0;
    } else if (s == "shot") {
      static uint16_t* snap = (uint16_t*)ps_malloc(768000); memcpy(snap, screenPixels(), 768000); uint16_t* canvas = snap;
      Serial.print("SHOT\n");
      for (int i = 0; i < 384000;) { uint16_t v = canvas[i]; int n = 1; while (i + n < 384000 && n < 255 && canvas[i + n] == v) n++; uint8_t o[3] = {(uint8_t)n, (uint8_t)v, (uint8_t)(v >> 8)}; Serial.write(o, 3); i += n; }
      uint32_t sum = 0; for (int i = 0; i < 384000; i++) sum = sum * 31 + canvas[i]; Serial.write((uint8_t*)&sum, 4);
    }
    s = "";
  }
}

void setup() {
  Serial.begin(115200);
  prefs.begin("chess", false);
  size_t n = prefs.getBytesLength("alarms"); if (n && n % sizeof(Alarm) == 0) { alarms.resize(n / sizeof(Alarm)); prefs.getBytes("alarms", alarms.data(), n); }
  zone = constrain(prefs.getInt("zone", 0), 0, ZONE_COUNT - 1); volume = constrain(prefs.getInt("vol10", 6), 1, 10);
  bool ok = gfxBegin(); Serial.printf("BOOT gfx=%d\n", ok); if (!ok && !screenPixels()) while (true) delay(1000);
  soundBegin(); soundVolume(volume); user = prefs.getString("user", ""); netBegin(zone); gamesBegin(user.c_str());
  gameReset(); go(HOME);
}

void loop() {
  uint32_t t0 = millis(); static int lastMin = -1; static time_t fired = 0; static uint32_t poll;
  int x = 0, y = 0; bool down = finger(x, y);
  static uint32_t rs; if (verbose && panelStats.resync != rs) { rs = panelStats.resync; Serial.printf("RESYNC at %u\n", millis()); }
  console(); input(down, x, y); beatTick();
  bool log = verbose && scr == HOME && beat; int ply0 = ply;
  if (scr == HOME) { show.animate(true); gameTick(); } else if (scr == RING || scr == PLAY) puzzleTick(down, x, y);
  if (scr == DONE && millis() - doneAt > 120000) go(HOME);
  if (zoneFromPhone >= 0) { int z = zoneFromPhone; zoneFromPhone = -1; setZone(z); }
  if (beat || t0 - poll > 200) {
    poll = t0;
    static bool offered; if (!offered && wifiSaved >= 0) { offered = true; if (!wifiSaved && !timeOk() && scr == HOME) go(WIFI); }
    if (scr == WIFI) { if (!netConnected()) sawDown = true; else if (sawDown && timeOk()) go(HOME); }
    static bool net; static const char* prob; if (net != netConnected() || prob != netProblem()) { net = netConnected(); prob = netProblem(); if (scr == SETTINGS || scr == WIFI || scr == HOME) inval(ALL); }
    static const char* st; if (st != gamesStatus()) { st = gamesStatus(); if (scr == SETTINGS) inval(ALL); }
    static bool late; if (!late && t0 > 41000) { late = true; if (scr == HOME) inval({0, 336, 800, 44}); }
    int m = timeOk() ? local().tm_hour * 60 + local().tm_min : -1;
    if (m != lastMin) {
      lastMin = m; if (scr == HOME) inval({0, 165, 800, 215}); if (scr == RING || scr == PLAY) inval({480, 0, 320, 90});
      time_t id = time(nullptr) / 60;
      if (m >= 0 && id != fired) for (auto& a : alarms) if (a.on && a.h * 60 + a.m == m && scr != RING) { fired = id; startRing(); break; }
    }
  }
  if (!dirty.empty()) {
    std::vector<Rect> d; d.swap(dirty);
    for (auto& r : d) { uint32_t a = micros(); render(r, paint); paintUs += micros() - a; }
    frames++;
  }
  frameMax = max(frameMax, (uint32_t)(millis() - t0));
  if (log) { timeval v; gettimeofday(&v, nullptr); Serial.printf("BEAT ms=%d moved=%d ply=%d\n", (int)(v.tv_usec / 1000), ply != ply0, ply); }
  if (millis() - t0 < 8) delay(8 - (millis() - t0));
}
