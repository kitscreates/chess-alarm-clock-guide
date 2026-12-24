#include "games.h"
#include "net.h"
#include "replay.h"
#include "rules.h"
#include <HTTPClient.h>
#include <WiFiClientSecure.h>
#include <atomic>
#include <vector>

static const int KEEP = 1000;                      // the newest games kept from one month
static const uint32_t GAMES_MS = 60 * 60000, LIST_MS = 15 * 60000, RETRY_MS = 60000;  // new games; the list of months and the daily puzzle; after a failure

static GameRec* ring; static int total = 0;        // games in the loaded month; game i is ring[i % KEEP]
static std::vector<String> months;                 // "2026/12", oldest first
static String loaded, user, etag;
static int posMonth = -1, posGame = -1;            // the game to show next. posGame -1: the last one of its month
static uint32_t newest = 0;

// One game waiting for the screen. S_EMPTY -> S_BUSY -> S_READY here, S_READY -> S_BUSY -> S_EMPTY in gamesTake().
enum { S_EMPTY, S_BUSY, S_READY };
static std::atomic<int> slot{S_EMPTY}; static uint8_t* slotMoves; static int slotCount, slotKing; static GameInfo slotInfo;
static portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
static char wanted[32]; static volatile bool changed = false, paused = false;
static const char* volatile status = "off"; static const char* volatile dailyState = "waiting";
static SemaphoreHandle_t dailyLock; static uint8_t* daily; static uint32_t dailyId = 0;

struct Sink : Stream {  // passes a download on as it arrives
  MonthReader* r = nullptr; String text;
  size_t write(const uint8_t* b, size_t n) override { if (r) r->feed((const char*)b, n); else if (text.length() + n < 60000) text.concat((const char*)b, n); return n; }
  size_t write(uint8_t c) override { return write(&c, 1); }
  int available() override { return 0; } int read() override { return -1; } int peek() override { return -1; }
};
static int fetch(const String& path, Sink& out, String* tag = nullptr) {
  WiFiClientSecure c; HTTPClient h;
  c.setInsecure();  // public data, nothing secret is sent, and a stored certificate would expire one day
  c.setHandshakeTimeout(15); h.setTimeout(15000); h.setConnectTimeout(10000); h.setReuse(false); h.setUserAgent("chess-clock/1.0");
  if (!h.begin(c, "https://api.chess.com/pub/" + path)) return -1;
  const char* want[] = {"ETag"}; h.collectHeaders(want, 1);
  if (tag && tag->length()) h.addHeader("If-None-Match", *tag);
  int code = h.GET();
  if (code == 200) { if (h.writeToStream(&out) < 0) code = -2; else if (tag) *tag = h.header("ETag"); }
  h.end(); return code;
}
volatile bool gamesStress = false; volatile int gamesChecks = 0, gamesCode = 0;
static void addGame(const GameRec& g) { ring[total++ % KEEP] = g; }
static int load(const String& m, String* tag = nullptr) {  // 200 loaded, 304 not changed
  std::unique_ptr<MonthReader> r(new MonthReader([](const GameRec& g) { addGame(g); }));
  String was = loaded; int had = total; loaded = ""; total = 0;
  Sink s; s.r = r.get(); int code = fetch("player/" + user + "/games/" + m, s, tag);
  if (code == 304) { loaded = was; total = had; return code; }
  if (code == 200 && !r->ok) { code = -3; if (tag) *tag = ""; }
  if (code == 200) loaded = m; else total = 0;
  return code;
}
static bool check() {  // look for games played since last time
  static uint32_t listed; std::vector<String> found = months; int code;
  if (months.empty() || millis() - listed >= LIST_MS) {  // a new month only appears here
    Sink s; code = fetch("player/" + user + "/games/archives", s);
    if (code != 200) { status = code == 404 ? "no such player" : "can't reach chess.com"; return false; }
    listed = millis(); found.clear(); const String mark = "/games/";
    for (int i = 0; (i = s.text.indexOf(mark, i)) >= 0; i += 14) {
      String m = s.text.substring(i + 7, i + 14);
      if (m.length() == 7 && m[4] == '/' && isdigit(m[0]) && isdigit(m[6])) found.push_back(m);
    }
  }
  if (found.empty()) { status = "no games yet"; return false; }
  bool newMonth = months.empty() || found.back() != months.back(); if (newMonth) etag = "";
  code = load(found.back(), &etag); gamesChecks++; gamesCode = code;  // 304: nothing new, and nothing was downloaded
  if (code != 200 && code != 304) { etag = ""; status = "can't reach chess.com"; return false; }
  months.swap(found); status = "ok";
  uint32_t last = code == 200 && total ? ring[(total - 1) % KEEP].ended : newest;
  if (last > newest || posMonth < 0) {  // start again from the latest game
    newest = last; posMonth = months.size() - 1; posGame = -1;
    int r = S_READY; if (slot.compare_exchange_strong(r, S_BUSY)) slot = S_EMPTY;
  }
  return true;
}
static bool prepare() {  // fill the slot, then step back one game
  if (loaded != months[posMonth]) {
    int code = load(months[posMonth]);
    if (code != 200) { status = "can't reach chess.com"; return false; }
    status = "ok";
  }
  if (posGame < 0) posGame = total - 1;
  bool got = false;
  while (!got && posGame >= 0 && posGame >= total - KEEP) {
    slotCount = decodeGame(ring[posGame % KEEP], slotMoves, slotKing); slotInfo.ended = ring[posGame % KEEP].ended; got = slotCount > 0; posGame--;
  }
  if (posGame < 0 || posGame < total - KEEP) { posGame = -1; posMonth = (posMonth ? posMonth : months.size()) - 1; }  // the month before; after the very first game, the latest again
  if (got) { strlcpy(slotInfo.user, user.c_str(), sizeof slotInfo.user); slot = S_READY; }
  return true;
}
static bool checkDaily() {
  static String tag; static uint8_t* fresh = (uint8_t*)ps_malloc(DAILY_MAX); if (!fresh) return true;
  Sink s; int code = fetch("puzzle", s, &tag);
  if (code == 304) return true;
  if (code != 200) { dailyState = "can't reach chess.com"; return false; }
  std::string j(s.text.c_str(), s.text.length()); uint32_t id = strtoul(jsonValue(j, "publish_time").c_str(), nullptr, 10);
  size_t n = id ? packPuzzle(jsonValue(j, "fen").c_str(), jsonValue(j, "pgn").c_str(), fresh, DAILY_MAX) : 0;
  if (!n) { dailyState = "can't read the puzzle"; return true; }  // keeps the one before; the clock's own puzzles take over once that's solved
  xSemaphoreTake(dailyLock, portMAX_DELAY); memcpy(daily, fresh, n); dailyId = id; xSemaphoreGive(dailyLock);
  dailyState = "ok"; return true;
}
static void task(void*) {
  uint32_t next = 0, nextDaily = 0;
  for (;;) {
    vTaskDelay(pdMS_TO_TICKS(500));
    if (changed) {
      int r = S_READY; if (slot.compare_exchange_strong(r, S_BUSY)) slot = S_EMPTY;  // before "changed" is cleared, so an old game can't slip through
      char u[32]; portENTER_CRITICAL(&lock); memcpy(u, wanted, sizeof u); changed = false; portEXIT_CRITICAL(&lock);
      user = u; months.clear(); loaded = etag = ""; total = 0; newest = 0; posMonth = posGame = -1; next = millis(); status = user.length() ? "waiting" : "off";
    }
    if (paused || !netConnected()) continue;
    if ((int32_t)(millis() - nextDaily) >= 0) { nextDaily = millis() + (checkDaily() ? LIST_MS : RETRY_MS); continue; }
    if (!user.length()) continue;
    if (gamesStress && !months.empty()) { load(months.back()); continue; }
    if ((int32_t)(millis() - next) >= 0) next = millis() + (check() ? GAMES_MS : RETRY_MS);
    else if (slot == S_EMPTY && posMonth >= 0) { if (!prepare()) vTaskDelay(pdMS_TO_TICKS(10000)); else if (slot == S_EMPTY) vTaskDelay(pdMS_TO_TICKS(2000)); }
  }
}
void gamesUser(const char* u) {
  char c[32]; int n = 0; for (; *u && n < 31; u++) if (isalnum((uint8_t)*u) || *u == '_' || *u == '-') c[n++] = tolower(*u);
  c[n] = 0; portENTER_CRITICAL(&lock); memcpy(wanted, c, sizeof c); changed = true; portEXIT_CRITICAL(&lock);
}
void gamesBegin(const char* u) {
  ring = (GameRec*)ps_malloc(KEEP * sizeof(GameRec)); slotMoves = (uint8_t*)ps_malloc(MAX_PLIES * 6); daily = (uint8_t*)ps_malloc(DAILY_MAX); dailyLock = xSemaphoreCreateMutex();
  if (!ring || !slotMoves || !daily) { dailyId = 0; return; }
  gamesUser(u); xTaskCreatePinnedToCore(task, "games", 12288, NULL, 1, NULL, 0);
}
void gamesPause(bool on) { paused = on; }
bool gamesReady() { return !changed && slot == S_READY; }
int gamesTake(uint8_t* moves, int& king, GameInfo& info) {
  int r = S_READY; if (changed || !slot.compare_exchange_strong(r, S_BUSY)) return 0;
  int n = slotCount; king = slotKing; info = slotInfo; memcpy(moves, slotMoves, n * 6); slot = S_EMPTY; return n;
}
uint32_t dailyTake(uint8_t* p) {
  if (!dailyId || !p || !xSemaphoreTake(dailyLock, pdMS_TO_TICKS(100))) return 0;
  memcpy(p, daily, DAILY_MAX); uint32_t id = dailyId; xSemaphoreGive(dailyLock); return id;
}
const char* gamesStatus() { return changed ? "waiting" : status; }
const char* dailyStatus() { return dailyState; }
