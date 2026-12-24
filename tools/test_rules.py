"""Check src/rules.h against python-chess: every Lichess puzzle, rewritten the way chess.com sends its daily puzzle.

python3 tools/test_rules.py [daily.json ...]
"""
import json, pathlib, subprocess, sys, tempfile, io
from concurrent.futures import ProcessPoolExecutor
import chess, chess.pgn
from chess_data import ROOT, puzzle_rows, step

MAIN = r'''
#include "rules.h"
#include <iostream>
int main() { std::string l; while (std::getline(std::cin, l)) {
  static uint8_t o[32768]; size_t n = packPuzzle(jsonValue(l, "fen").c_str(), jsonValue(l, "pgn").c_str(), o, sizeof o);
  std::cout << jsonValue(l, "publish_time"); for (size_t i = 0; i < n; i++) std::cout << ' ' << (int)o[i]; std::cout << '\n'; } }
'''
u = lambda v: 255 if v == -1 else v
def raw(m): return [m[0], m[1], u(m[2]), u(m[3]), u(m[4]), (ord(m[5]) if m[5] else 0) | (128 if m[6] else 0)]
def turns(d):
    """What the clock should end up with: turns as (move, reply, set of mates, set of legal moves)."""
    g = chess.pgn.read_game(io.StringIO(d["pgn"])); b = chess.Board(d["fen"]); ms = list(g.mainline_moves()); ms = ms[:len(ms) - (len(ms) % 2 == 0)]
    head = [ord(b.piece_at(s).symbol()) if b.piece_at(s) else 0 for s in range(64)] + [int(b.turn), 255, 255, (len(ms) + 1) // 2]; out = []
    for i in range(0, len(ms), 2):
        legal, mates = set(), set()
        for x in b.legal_moves:
            if x.promotion in (None, chess.QUEEN):
                legal.add((x.from_square, x.to_square)); b.push(x)
                if b.is_checkmate(): mates.add((x.from_square, x.to_square))
                b.pop()
        mv = raw(step(b, ms[i])); b.push(ms[i]); rp = [255] * 6
        if i + 1 < len(ms): rp = raw(step(b, ms[i + 1])); b.push(ms[i + 1])
        out.append((mv, rp, mates, legal))
    return head, out
def unpack(v):
    head, i, out = v[:68], 68, []
    pairs = lambda i: ({(v[i + 1 + 2 * k], v[i + 2 + 2 * k]) for k in range(v[i])}, i + 1 + 2 * v[i])
    while i < len(v):
        mv, rp = v[i:i + 6], v[i + 6:i + 12]; mates, i = pairs(i + 12); legal, i = pairs(i); out.append((mv, rp, mates, legal))
    return head, out
def as_daily(n, r):
    b = chess.Board(r["FEN"]); ms = [chess.Move.from_uci(x) for x in r["Moves"].split()]; b.push(ms[0]); g = chess.pgn.Game(); g.setup(b); node = g
    for m in ms[1:]: node = node.add_variation(m)
    if n % 2: g.variations[0].comment = "a note (1. e4) here"
    return {"title": "x", "publish_time": n, "fen": b.fen(), "pgn": str(g).replace("\n", "\r\n" if n % 3 else "\n")}

if __name__ == "__main__":
    ds = [as_daily(n, r) for n, r in enumerate(puzzle_rows())] + [json.loads(pathlib.Path(f).read_text()) for f in sys.argv[1:]]
    with tempfile.TemporaryDirectory() as d:
        (pathlib.Path(d) / "t.cpp").write_text(MAIN)
        subprocess.run(["g++", "-std=c++11", "-O1", "-g", "-fsanitize=address,undefined", "-I", ROOT / "src", f"{d}/t.cpp", "-o", f"{d}/t"], check=True)
        got = subprocess.run([f"{d}/t"], input="\n".join(json.dumps(x) for x in ds).encode() + b"\n", capture_output=True, check=True).stdout.decode().splitlines()
    with ProcessPoolExecutor(4) as ex: want = list(ex.map(turns, ds, chunksize=100))
    bad = 0
    for x, g, w in zip(ds, got, want):
        t, *v = map(int, g.split())
        if t != x["publish_time"] or not v or unpack(v) != w: bad += 1; print("different:", x["fen"], x["pgn"][-120:]) if bad < 5 else 0
    print(len(ds), "puzzles,", sum(len(w[1]) for w in want), "turns,", bad, "different"); sys.exit(bad > 0 or len(got) != len(ds))
