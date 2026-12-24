// Reads chess.com's monthly game files. Plain C++, so tools/test_replay.py can check it on a computer.
#pragma once
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

static const int MAX_PLIES = 500;
struct GameRec { uint32_t ended; uint8_t loser; char tcn[MAX_PLIES * 2 + 1]; };  // loser: 0 white, 1 black, 2 draw

// Turns chess.com's two-characters-per-move text into the clock's 6-byte moves (see step() in tools/build_assets.py,
// except that checks aren't marked). Returns the number of moves, or 0 if anything looks wrong.
// king: the loser's king square at the end, or -1 for a draw.
inline int decodeGame(const GameRec& g, uint8_t* out, int& king) {
  static const char* A = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789!?{~}(^)[_]@#$,./&-*++=";
  char b[65]; memcpy(b, "RNBQKBNRPPPPPPPP................................pppppppprnbqkbnr", 65);
  int len = strlen(g.tcn); if (len & 1 || len / 2 > MAX_PLIES) return 0;
  for (int i = 0; i < len; i += 2) {
    const char *p = strchr(A, g.tcn[i]), *q = strchr(A, g.tcn[i + 1]); if (!p || !q) return 0;
    int f = p - A, t = q - A, promo = 0; const bool black = i / 2 % 2;
    if (f > 63) return 0;
    if (t > 63) { t -= 64; if (t > 11) return 0; promo = "qnrb"[t / 3]; t = f + (black ? -8 : 8) + t % 3 - 1; if (t < 0 || t > 63) return 0; }
    const char c = b[f]; if (c == '.' || !!islower(c) != black) return 0;
    if (c == (black ? 'k' : 'K') && b[t] == (black ? 'r' : 'R') && f % 8 == 4 && (t == f + 3 || t == f - 4)) t = t > f ? f + 2 : f - 2;  // some games write castling as the king taking its own rook
    if (b[t] != '.' && (!!islower(b[t]) == black || tolower(b[t]) == 'k')) return 0;
    if (promo && tolower(c) != 'p') return 0;
    uint8_t* m = out + i / 2 * 6; m[0] = f; m[1] = t; m[2] = b[t] != '.' ? t : 255; m[3] = m[4] = 255; m[5] = promo;
    if (tolower(c) == 'p' && f % 8 != t % 8 && b[t] == '.') { m[2] = f / 8 * 8 + t % 8; if (b[m[2]] == '.') return 0; b[m[2]] = '.'; }  // en passant
    if (tolower(c) == 'k' && abs(f - t) == 2) { m[3] = t > f ? f + 3 : f - 4; m[4] = (f + t) / 2; if (tolower(b[m[3]]) != 'r') return 0; b[m[4]] = b[m[3]]; b[m[3]] = '.'; }
    b[t] = promo ? (black ? promo : toupper(promo)) : c; b[f] = '.';
  }
  const char* k = g.loser > 1 ? nullptr : strchr(b, g.loser ? 'k' : 'K'); king = k ? k - b : -1;
  return len / 2;
}

// Reads the JSON as it arrives, without holding the whole file. Calls add() for each ordinary game, oldest first.
struct MonthReader {
  void (*add)(const GameRec&); GameRec g; bool ok = false;  // ok: the file was complete
  MonthReader(void (*a)(const GameRec&)) : add(a) { fresh(); }
  void feed(const char* s, size_t n) { while (n--) one(*s++); }
private:
  char tok[MAX_PLIES * 2 + 2], key[16] = "", side = 0; int n = 0, depth = 0, esc = 0, hex = 0; bool str = false, rules, setup, wWin, bWin, big = false;
  void fresh() { memset(&g, 0, sizeof g); rules = false; setup = true; wWin = bWin = false; }
  void put(char c) { if (n < (int)sizeof tok - 1) tok[n++] = c; else big = true; }
  void value() {
    tok[n] = 0;
    if (depth == 3) {
      if (!strcmp(key, "tcn")) strcpy(g.tcn, big || n > MAX_PLIES * 2 ? "" : tok);
      else if (!strcmp(key, "rules")) rules = !strcmp(tok, "chess");
      else if (!strcmp(key, "end_time")) g.ended = strtoul(tok, nullptr, 10);
      else if (!strcmp(key, "initial_setup")) { const char* s = "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq"; setup = !n || !strncmp(tok, s, strlen(s)); }
    } else if (depth == 4 && side && !strcmp(key, "result") && !strcmp(tok, "win")) (side == 'w' ? wWin : bWin) = true;
    n = 0; big = false;
  }
  void one(char c) {
    if (str) {
      if (esc == 1) { if (c == 'u') { esc = 2; hex = 0; } else { put(c); esc = 0; } }
      else if (esc) { hex = hex * 16 + (isdigit(c) ? c - '0' : (tolower(c) - 'a' + 10) & 15); if (++esc == 6) { put(hex < 128 ? hex : '?'); esc = 0; } }
      else if (c == '\\') esc = 1; else if (c == '"') str = false; else put(c);
      return;
    }
    switch (c) {
      case '"': str = true; n = 0; big = false; break;
      case ':': tok[n] = 0; strncpy(key, tok, sizeof key - 1); n = 0; break;
      case '{': case '[':
        if (depth == 3) side = !strcmp(key, "white") ? 'w' : !strcmp(key, "black") ? 'b' : 0;
        depth++; n = 0; if (depth == 3) fresh(); break;
      case ',': value(); break;
      case '}': case ']':
        value(); if (depth == 3 && c == '}' && rules && setup && strlen(g.tcn) >= 4) { g.loser = wWin ? 1 : bWin ? 0 : 2; add(g); }
        if (--depth == 0) ok = true; break;
      case ' ': case '\n': case '\r': case '\t': break;
      default: put(c);
    }
  }
};
