// Chess rules, used to turn chess.com's daily puzzle into the clock's own puzzle format. Plain C++, so
// tools/test_rules.py can check it on a computer.
#pragma once
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <string>

struct Move { uint8_t f, t; char promo; };
struct Pos {
  char b[64]; bool white; bool castle[4]; int ep;  // castle: K Q k q. b uses 0 for an empty square
  bool mine(char c, bool w) const { return c && !!isupper(c) == w; }
  bool parse(const char* s) {
    memset(b, 0, 64); memset(castle, 0, 4); ep = -1; int r = 7, f = 0, n = 0, K = 0, k = 0;
    for (; *s && *s != ' '; s++) {
      if (*s == '/') { if (f != 8 || !r) return false; r--; f = 0; }
      else if (*s >= '1' && *s <= '8') { f += *s - '0'; if (f > 8) return false; }
      else { if (!strchr("pnbrqkPNBRQK", *s) || f > 7 || ++n > 32) return false; K += *s == 'K'; k += *s == 'k'; b[r * 8 + f++] = *s; }
    }
    if (r || f != 8 || K != 1 || k != 1 || *s++ != ' ' || (*s != 'w' && *s != 'b')) return false;
    white = *s++ == 'w'; if (*s == ' ') s++;
    for (; *s && *s != ' '; s++) { for (int i = 0; i < 4; i++) if (*s == "KQkq"[i]) castle[i] = true; }
    if (*s == ' ' && s[1] >= 'a' && s[1] <= 'h' && (s[2] == '3' || s[2] == '6')) ep = s[1] - 'a' + (s[2] - '1') * 8;
    return true;
  }
  bool attacked(int s, bool byWhite) const {
    static const int8_t D[16][2] = {{1,0},{-1,0},{0,1},{0,-1},{1,1},{1,-1},{-1,1},{-1,-1},{1,2},{2,1},{-1,2},{-2,1},{1,-2},{2,-1},{-1,-2},{-2,-1}};
    int f = s % 8, r = s / 8;
    for (int d = 0; d < 16; d++) for (int i = 1; i < 8; i++) {
      int x = f + D[d][0] * i, y = r + D[d][1] * i; if (x < 0 || x > 7 || y < 0 || y > 7) break;
      char c = b[y * 8 + x];
      if (d > 7) { if (mine(c, byWhite) && tolower(c) == 'n') return true; break; }
      if (!c) continue;
      if (mine(c, byWhite)) {
        char p = tolower(c); if (p == 'q' || p == (d < 4 ? 'r' : 'b') || (i == 1 && p == 'k')) return true;
        if (i == 1 && p == 'p' && d > 3 && D[d][1] == (byWhite ? -1 : 1)) return true;
      }
      break;
    }
    return false;
  }
  bool check(bool w) const { const char* k = (const char*)memchr(b, w ? 'K' : 'k', 64); return k && attacked(k - b, !w); }
  // Plays a move and describes it in 6 bytes, like step() in tools/build_assets.py.
  void play(const Move& m, uint8_t* o = nullptr) {
    uint8_t d[6] = {m.f, m.t, (uint8_t)(b[m.t] ? m.t : 255), 255, 255, (uint8_t)m.promo}; char c = b[m.f], p = tolower(c);
    if (p == 'p' && m.t == ep && m.f % 8 != m.t % 8 && !b[m.t]) { d[2] = m.f / 8 * 8 + m.t % 8; b[d[2]] = 0; }
    if (p == 'k' && abs(m.f - m.t) == 2) { d[3] = m.t > m.f ? m.f + 3 : m.f - 4; d[4] = (m.f + m.t) / 2; b[d[4]] = b[d[3]]; b[d[3]] = 0; }
    ep = p == 'p' && abs(m.f - m.t) == 16 ? (m.f + m.t) / 2 : -1;
    b[m.t] = m.promo ? (white ? toupper(m.promo) : m.promo) : c; b[m.f] = 0;
    for (int s : {(int)m.f, (int)m.t}) { if (s == 4 || s == 7) castle[0] = false; if (s == 4 || s == 0) castle[1] = false; if (s == 60 || s == 63) castle[2] = false; if (s == 60 || s == 56) castle[3] = false; }
    white = !white; if (check(white)) d[5] |= 128;
    if (o) memcpy(o, d, 6);
  }
  template <class F> void legal(F each) const {  // each(move) returns true to stop
    static const int8_t D[16][2] = {{1,0},{-1,0},{0,1},{0,-1},{1,1},{1,-1},{-1,1},{-1,-1},{1,2},{2,1},{-1,2},{-2,1},{1,-2},{2,-1},{-1,-2},{-2,-1}};
    bool stop = false;
    auto add = [&](int f, int t) {
      if (stop) return;
      bool last = tolower(b[f]) == 'p' && (t > 55 || t < 8);
      Pos n = *this; n.play({(uint8_t)f, (uint8_t)t, last ? 'q' : (char)0}); if (n.check(white)) return;
      if (!last) stop = each(Move{(uint8_t)f, (uint8_t)t, 0}); else for (char p : {'q', 'r', 'b', 'n'}) if (!stop) stop = each(Move{(uint8_t)f, (uint8_t)t, p});
    };
    for (int s = 0; s < 64 && !stop; s++) if (mine(b[s], white)) {
      int f = s % 8, r = s / 8; char p = tolower(b[s]);
      if (p == 'p') {
        int up = white ? 1 : -1, y = r + up; if (y < 0 || y > 7) continue;
        if (!b[y * 8 + f]) { add(s, y * 8 + f); if (r == (white ? 1 : 6) && !b[(y + up) * 8 + f]) add(s, (y + up) * 8 + f); }
        for (int x : {f - 1, f + 1}) if (x >= 0 && x < 8) { int t = y * 8 + x; if (mine(b[t], !white) || (t == ep && !b[t] && y == (white ? 5 : 2) && b[r * 8 + x] == (white ? 'p' : 'P'))) add(s, t); }
        continue;
      }
      int a = p == 'n' ? 8 : p == 'b' ? 4 : 0, z = p == 'n' ? 16 : p == 'r' ? 4 : 8;
      for (int d = a; d < z; d++) for (int i = 1; i < 8; i++) {
        int x = f + D[d][0] * i, y = r + D[d][1] * i; if (x < 0 || x > 7 || y < 0 || y > 7 || mine(b[y * 8 + x], white)) break;
        add(s, y * 8 + x); if (b[y * 8 + x] || p == 'n' || p == 'k') break;
      }
      int home = white ? 4 : 60; char rook = white ? 'R' : 'r';
      if (p == 'k' && s == home && !attacked(s, !white)) {
        if (castle[white ? 0 : 2] && b[s + 3] == rook && !b[s + 1] && !b[s + 2] && !attacked(s + 1, !white)) add(s, s + 2);
        if (castle[white ? 1 : 3] && b[s - 4] == rook && !b[s - 1] && !b[s - 2] && !b[s - 3] && !attacked(s - 1, !white)) add(s, s - 2);
      }
    }
  }
  bool mated() const { if (!check(white)) return false; bool any = false; legal([&](const Move&) { return any = true; }); return !any; }
  bool san(std::string s, Move& out) const {  // "Nbxd7+" and so on
    while (s.size() && strchr("+#!?", s.back())) s.pop_back();
    if (s.size() < 2) return false;
    for (auto& c : s) if (c == '0') c = 'O';
    char p = 'p', promo = 0; int file = -1, rank = -1, to = -1, castles = s == "O-O" ? 2 : s == "O-O-O" ? -2 : 0;
    if (!castles) {
      size_t q = s.find('='); if (q != std::string::npos) { if (q + 1 >= s.size()) return false; promo = tolower(s[q + 1]); s.resize(q); }
      else if (strchr("QRBN", s.back())) { promo = tolower(s.back()); s.pop_back(); }
      if (s.size() && strchr("NBRQK", s[0])) { p = tolower(s[0]); s.erase(0, 1); }
      if (s.size() < 2) return false;
      char tf = s[s.size() - 2], tr = s.back(); if (tf < 'a' || tf > 'h' || tr < '1' || tr > '8') return false;
      to = tf - 'a' + (tr - '1') * 8;
      for (size_t i = 0; i + 2 < s.size(); i++) { char c = s[i]; if (c >= 'a' && c <= 'h') file = c - 'a'; else if (c >= '1' && c <= '8') rank = c - '1'; else if (c != 'x' && c != '-') return false; }
    }
    int found = 0;
    legal([&](const Move& m) {
      bool k = tolower(b[m.f]) == 'k', jump = k && abs(m.f - m.t) == 2;
      if (castles ? jump && m.t - m.f == castles : !jump && tolower(b[m.f]) == p && m.t == to && m.promo == promo && (file < 0 || m.f % 8 == file) && (rank < 0 || m.f / 8 == rank)) { out = m; found++; }
      return false;
    });
    return found == 1;
  }
};

// Writes a puzzle in the format described in tools/build_assets.py, except that there is no previous move (255, 255).
// The side to move solves it. Returns its size, or 0 if the solution can't be followed or doesn't fit.
inline size_t packPuzzle(const char* fen, const char* pgn, uint8_t* o, size_t room) {
  Pos p; if (room < 68 || !p.parse(fen)) return 0;
  std::string line[80]; int n = 0, depth = 0; bool note = false, start = true;
  for (const char* s = pgn; *s;) {
    char c = *s;
    if (note) { note = c != '}'; s++; continue; }
    if (c == '[' && start) { while (*s && *s != '\n') s++; continue; }
    if (c == '{') { note = true; s++; continue; }
    if (c == ';') { while (*s && *s != '\n') s++; continue; }
    if (c == '(') depth++; if (c == ')') depth--;
    if (isspace((uint8_t)c) || c == '(' || c == ')') { start = c == '\n'; s++; continue; }
    start = false; const char* e = s; while (*e && !isspace((uint8_t)*e) && !strchr("(){};", *e)) e++;
    std::string t(s, e); s = e; if (depth > 0 || t[0] == '$') continue;
    if (t == "1-0" || t == "0-1" || t == "1/2-1/2" || t == "*") break;
    if (isdigit((uint8_t)t[0]) && t.compare(0, 3, "0-0")) t.erase(0, t.find_first_not_of("0123456789."));
    size_t dot = t.find_first_not_of('.'); if (dot == std::string::npos || t.empty()) continue; t.erase(0, dot);
    if (n == 80) return 0; line[n++] = t;
  }
  n -= !(n & 1); if (n < 1) return 0;  // the solver has the last word
  memcpy(o, p.b, 64); o[64] = p.white; o[65] = o[66] = 255; o[67] = (n + 1) / 2; size_t at = 68;
  for (int i = 0; i < n; i += 2) {
    Move m; if (!p.san(line[i], m) || at + 700 > room) return 0;
    uint8_t mates[64], legal[512]; int mn = 0, ln = 0; bool full = false;
    p.legal([&](const Move& x) {
      if (x.promo && x.promo != 'q') return false;  // the board always offers a queen
      if (ln == 510) return full = true;
      legal[ln++] = x.f; legal[ln++] = x.t;
      Pos q = p; q.play(x); if (q.mated() && mn < 64) { mates[mn++] = x.f; mates[mn++] = x.t; }
      return false;
    });
    if (full) return 0;
    p.play(m, o + at); memset(o + at + 6, 255, 6);
    if (i + 1 < n) { Move r; if (!p.san(line[i + 1], r)) return 0; p.play(r, o + at + 6); }
    at += 12; o[at++] = mn / 2; memcpy(o + at, mates, mn); at += mn; o[at++] = ln / 2; memcpy(o + at, legal, ln); at += ln;
  }
  return at;
}

// The text or number stored under a key in a small, flat JSON file.
inline std::string jsonValue(const std::string& j, const char* key) {
  std::string k = std::string("\"") + key + "\"", v; size_t i = j.find(k); if (i == std::string::npos) return v;
  i += k.size(); while (i < j.size() && (isspace((uint8_t)j[i]) || j[i] == ':')) i++;
  if (i < j.size() && j[i] != '"') { while (i < j.size() && isdigit((uint8_t)j[i])) v += j[i++]; return v; }
  for (i++; i < j.size() && j[i] != '"'; i++) {
    if (j[i] != '\\') { v += j[i]; continue; }
    if (++i >= j.size()) break;
    if (j[i] == 'n') v += '\n'; else if (j[i] == 'r') v += '\r'; else if (j[i] == 't') v += ' ';
    else if (j[i] == 'u') { int h = strtol(j.substr(i + 1, 4).c_str(), nullptr, 16); v += h < 128 ? (char)h : '?'; i += 4; } else v += j[i];
  }
  return v;
}
