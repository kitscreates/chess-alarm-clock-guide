"""Check src/replay.h against python-chess, using chess.com monthly game files (https://api.chess.com/pub/player/NAME/games/YYYY/MM).

python3 tools/test_replay.py month.json ...
"""
import io, json, pathlib, subprocess, sys, tempfile
import chess, chess.pgn
from chess_data import step

ROOT = pathlib.Path(__file__).resolve().parent.parent
MAIN = r'''
#include "replay.h"
#include <stdio.h>
static void add(const GameRec& g) {
  static uint8_t m[MAX_PLIES * 6]; int k = -1, n = decodeGame(g, m, k);
  printf("%u %d %d", g.ended, n, k); for (int i = 0; i < n * 6; i++) printf(" %d", m[i]); puts("");
}
int main() { MonthReader r(add); char b[777]; size_t n; while ((n = fread(b, 1, sizeof b, stdin))) r.feed(b, n); puts(r.ok ? "ok" : "cut short"); }
'''
u = lambda v: 255 if v == -1 else v
with tempfile.TemporaryDirectory() as d:
    (pathlib.Path(d) / "t.cpp").write_text(MAIN)
    subprocess.run(["g++", "-std=c++11", "-g", "-fsanitize=address,undefined", "-I", ROOT / "src", f"{d}/t.cpp", "-o", f"{d}/t"], check=True)
    run = lambda data: subprocess.run([f"{d}/t"], input=data, capture_output=True, check=True).stdout.decode().split("\n")[:-1]
    seen = dict.fromkeys(["games", "skipped", "moves", "castles", "en passant", "promotions", "draws"], 0)
    for f in sys.argv[1:]:
        raw = pathlib.Path(f).read_bytes(); *got, end = run(raw); assert end == "ok", f
        assert run(raw[:len(raw) // 2])[-1] == "cut short"
        want = []
        for g in json.loads(raw)["games"]:
            if g["rules"] != "chess" or not 4 <= len(g.get("tcn", "")) <= 1000 or g.get("initial_setup", "") not in ("", chess.STARTING_FEN):
                seen["skipped"] += 1; continue
            p = chess.pgn.read_game(io.StringIO(g["pgn"])); b, o = p.board(), []
            for m in p.mainline_moves():
                s = step(b, m); o += [s[0], s[1], u(s[2]), u(s[3]), u(s[4]), ord(s[5]) if s[5] else 0]
                seen["castles"] += s[3] != -1; seen["en passant"] += b.is_en_passant(m); seen["promotions"] += bool(s[5]); b.push(m)
            k = b.king(chess.BLACK) if g["white"]["result"] == "win" else b.king(chess.WHITE) if g["black"]["result"] == "win" else -1
            seen["games"] += 1; seen["moves"] += len(o) // 6; seen["draws"] += k == -1
            want.append(" ".join(map(str, [g["end_time"], len(o) // 6, k, *o])))
        assert got == want, (f, len(got), len(want), next((a, b) for a, b in zip(got, want) if a != b) if len(got) == len(want) else "")
print("all match:", seen)
