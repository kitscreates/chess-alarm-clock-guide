"""Piece files, background games and puzzles. Moves are checked with python-chess."""
import csv, io, pathlib
import chess, chess.pgn

ROOT = pathlib.Path(__file__).resolve().parent.parent
PIECE_NAMES = {"p": "pawn", "n": "knight", "b": "bishop", "r": "rook", "q": "queen", "k": "king"}

def piece_file(colour, kind):
    """The artwork in design/pieces, e.g. piece_file("w", "n") is white-knight.svg."""
    f = ROOT / "design/pieces" / f"{'white' if colour == 'w' else 'black'}-{PIECE_NAMES[kind]}.svg"
    if not f.exists(): raise SystemExit(f"Missing piece: {f.relative_to(ROOT)}")
    return f

def puzzle_rows():
    """The clock's puzzles, picked from the Lichess puzzle database (CC0)."""
    with open(ROOT / "tools/puzzles.csv") as f:
        return list(csv.DictReader(f))

# Long games between strong players that end in checkmate, from the Lichess database (CC0).
GAMES = [
    ("lichess.org/iiwDxb04", "1. e4 c5 2. Nf3 d6 3. g3 g6 4. Bg2 Bg7 5. O-O Nc6 6. Re1 Nf6 7. c3 O-O 8. d3 Rb8 9. a4 a6 10. e5 dxe5 11. Nxe5 Nxe5 12. Rxe5 Nd7 13. Re1 e5 14. a5 Qc7 15. Nd2 Rd8 16. Qc2 Nf6 17. Ne4 Nxe4 18. dxe4 Be6 19. Bg5 f6 20. Be3 Bf8 21. Bf1 Rd7 22. Red1 Rbd8 23. Rxd7 Rxd7 24. Qa4 c4 25. Bb6 Qc6 26. Qxc6 bxc6 27. Be3 Rb7 28. Ra2 Kf7 29. Be2 Ke8 30. Kf1 Kd7 31. Ke1 c5 32. Kd2 Kc6 33. Kc2 Kb5 34. Bd1 Be7 35. Kc1 Kc6 36. Ba4+ Kc7 37. Ra1 Rb8 38. Kc2 f5 39. f3 fxe4 40. fxe4 Rf8 41. Re1 h5 42. Kc1 Rf3 43. Bd1 Rf8 44. Be2 Kc6 45. Bd1 Kb5 46. Be2 Kxa5 47. Kc2 Kb5 48. Ra1 a5 49. b3 Ra8 50. Ra4 Rf8 51. Bxc4+ Bxc4 52. Rxc4 Rf3 53. Kd2 h4 54. gxh4 Rh3 55. Bg1 Rxh4 56. Ra4 Rg4 57. Be3 Rg2+ 58. Kd3 Rxh2 59. c4+ Kb6 60. Bd2 Rh3+ 61. Kc2 Rh4 62. Bxa5+ Kc6 63. Kd3 Rh3+ 64. Kc2 Bg5 65. Bc3 Bf4 66. Ra6+ Kb7 67. Rxg6 Rh2+ 68. Kd3 Rh3+ 69. Kc2 Rh2+ 70. Kb1 Rh3 71. Kb2 Re3 72. Rg7+ Kc6 73. Rg6+ Kd7 74. Rg7+ Kd6 75. Rg6+ Ke7 76. Rg7+ Kf6 77. Rc7 Rxe4 78. Rxc5 Re2+ 79. Ka3 Be3 80. Rd5 Kf5 81. Rxe5+ Kf4 82. Rd5 Bc1+ 83. Ka4 Re6 84. Ba5 Be3 85. Rb5 Kf3 86. c5 Ra6 87. Rb4 Ra8 88. Rc4 Bd2 89. c6 Rxa5# 0-1"),
    ("lichess.org/SXo3f71E", "1. e4 e6 2. d4 d5 3. Nc3 Bb4 4. e5 c5 5. a3 Bxc3+ 6. bxc3 Bd7 7. h4 Qa5 8. Bd2 Qa4 9. h5 Ne7 10. Nf3 h6 11. Rh4 c4 12. Rf4 Nbc6 13. Qb1 b6 14. Be2 Rf8 15. Qb2 O-O-O 16. Rb1 Kb8 17. Kf1 Ka8 18. Kg1 Rb8 19. Rg4 Nf5 20. Nh4 Nxh4 21. Rxh4 Ne7 22. Bd1 a5 23. Rf4 Ka7 24. Rg4 Nf5 25. Qc1 Qc6 26. Rf4 Qc7 27. Qb2 Ba4 28. Qc1 Qe7 29. Rg4 Rg8 30. Ra1 Qf8 31. Rf4 g5 32. hxg6 Rxg6 33. Rxf5 exf5 34. Bf3 Rd8 35. Qb2 f6 36. Rb1 fxe5 37. dxe5 f4 38. Re1 Qf5 39. Qc1 Rf8 40. e6 Rxe6 41. Rxe6 Qxe6 42. Bxf4 Bxc2 43. Bxh6 Rd8 44. Qg5 Rd7 45. Bg4 Qe1+ 46. Kh2 Rd6 47. Qf4 Qe7 48. Bg5 Qc7 49. Kg1 Kb7 50. Bf3 Be4 51. Bxe4 dxe4 52. Qxe4+ Qc6 53. Qe2 Ka6 54. Be3 Rg6 55. f3 Re6 56. Qd2 Qa4 57. Qd4 Qb3 58. Kh2 Rc6 59. Qd5 Qb5 60. Qd4 Qh5+ 61. Kg1 Qg6 62. Kh1 Kb5 63. Qd5+ Ka4 64. Qd1+ Kb5 65. a4+ Ka6 66. Qd5 Qe6 67. Qd4 Rd6 68. Qf4 Rd1+ 69. Kh2 Qg8 70. Qh6 Rd8 71. Qxb6# 1-0"),
    ("lichess.org/0XcQGKAN", "1. e4 c6 2. Nf3 d5 3. exd5 cxd5 4. Ne5 Nf6 5. d4 Nc6 6. c3 e6 7. Bb5 Bd7 8. Nxd7 Qxd7 9. O-O Bd6 10. Nd2 O-O 11. Re1 a6 12. Bd3 e5 13. dxe5 Nxe5 14. Nf3 Nxd3 15. Qxd3 Rfe8 16. Bg5 Ne4 17. Be3 Rad8 18. Rad1 Bc7 19. Bd4 Qg4 20. Nd2 Qf4 21. g3 Qf5 22. Qf3 Qg6 23. Be3 h5 24. Nb3 h4 25. Nd4 hxg3 26. hxg3 Rd6 27. Qf5 Rf6 28. Qxg6 Rxg6 29. Nf5 Re5 30. Nh4 Rg4 31. Bf4 Re7 32. Bxc7 Rxc7 33. Rxd5 g6 34. Rd4 Nf6 35. Nf3 Kg7 36. Kg2 Rxd4 37. Nxd4 b5 38. a3 Rb7 39. Re5 Nd7 40. Rd5 Nb6 41. Rd6 Nc4 42. Rxa6 Nxb2 43. Ra5 Nc4 44. Rxb5 Ra7 45. Rb4 Nxa3 46. c4 Rc7 47. Rb3 Nxc4 48. Rc3 Rc8 49. Rb3 Nd2 50. Rb7 Ne4 51. Re7 Nd6 52. Re2 Re8 53. Ra2 Rd8 54. Nc6 Rd7 55. Ne5 Rb7 56. Nd3 Nf5 57. Nc5 Rc7 58. Rc2 Re7 59. Nd3 Nd4 60. Rd2 Ne6 61. Re2 Rd7 62. Ne5 Re7 63. Ra2 Ng5 64. Ng4 Ne6 65. Ne3 Rc7 66. Ra6 Rb7 67. Nd5 Rd7 68. Nc3 Nc7 69. Ra7 Re7 70. Ra5 Ne6 71. Nd5 Re8 72. f4 Rf8 73. f5 Nd8 74. f6+ Kh6 75. Ne3 Ne6 76. Ng4+ Kh7 77. Ra1 g5 78. Ne5 Kh6 79. Rh1# 1-0"),
    ("lichess.org/cODJdmrB", "1. g3 d5 2. Bg2 Nf6 3. d4 Bf5 4. c3 e6 5. Bf4 Nbd7 6. Nf3 Bd6 7. Bxd6 cxd6 8. Nbd2 O-O 9. Qb3 Qb6 10. O-O Rac8 11. e3 h6 12. Rfc1 a6 13. Bf1 Rc7 14. Nh4 Bh7 15. Nhf3 Rfc8 16. a4 Qa5 17. Qa3 Qb6 18. a5 Qc6 19. Ne1 e5 20. Nd3 Bxd3 21. Bxd3 Nf8 22. Bf1 Qd7 23. Nf3 Qf5 24. Bg2 Ne4 25. Rf1 Qe6 26. Rad1 Nd7 27. Nd2 Nxd2 28. Rxd2 e4 29. Rc1 f5 30. Rdc2 Kh7 31. Bf1 Nf6 32. Qb3 Qd7 33. Qb4 Rc6 34. b3 Qc7 35. c4 b5 36. Be2 Qf7 37. Rc3 Qc7 38. R3c2 Nd7 39. Rc3 Kh8 40. R3c2 Rb8 41. Qa3 dxc4 42. bxc4 bxc4 43. Rxc4 Rxc4 44. Rxc4 Qb7 45. Qxd6 Nf6 46. Rc7 Qb1+ 47. Bf1 Qa1 48. Qe7 Rg8 49. Rc5 Ng4 50. h3 Nxe3 51. fxe3 Qe1 52. Rxf5 Qxg3+ 53. Kh1 Qxe3 54. Qf7 Qxd4 55. Rf4 Qe5 56. Qf5 Qa1 57. Qxe4 Rd8 58. Qf3 Qxa5 59. Rf8+ Rxf8 60. Qxf8+ Kh7 61. Bd3+ g6 62. Qf7+ Kh8 63. Bc4 Qe1+ 64. Kg2 Qd2+ 65. Kf3 Qc3+ 66. Ke4 Qc2+ 67. Kd4 Qd2+ 68. Kc5 Qe3+ 69. Kc6 Qe4+ 70. Bd5 Qc2+ 71. Kd7 Qa4+ 72. Ke7 Qb4+ 73. Kf6 Qd6+ 74. Be6 Qf4+ 75. Kxg6 Qg5# 0-1"),
]

def step(b, m):
    """[from, to, captured square or -1, rook from or -1, rook to or -1, promotion, gives check]"""
    cap = rf = rt = -1
    if b.is_en_passant(m):
        cap = chess.square(chess.square_file(m.to_square), chess.square_rank(m.from_square))
    elif b.is_capture(m):
        cap = m.to_square
    if b.is_castling(m):
        r = chess.square_rank(m.from_square)
        short = b.is_kingside_castling(m)
        rf, rt = chess.square(7 if short else 0, r), chess.square(5 if short else 3, r)
    return [m.from_square, m.to_square, cap, rf, rt, chess.piece_symbol(m.promotion) if m.promotion else "", b.gives_check(m)]

def game(name, pgn):
    g = chess.pgn.read_game(io.StringIO(pgn))
    assert not g.errors, g.errors
    b, out = g.board(), []
    for m in g.mainline_moves():
        out.append(step(b, m)); b.push(m)
    assert b.is_checkmate(), name
    return {"name": name, "moves": out, "mated": b.king(b.turn)}

def puzzle(row):
    b = chess.Board(row["FEN"])
    ms = [chess.Move.from_uci(u) for u in row["Moves"].split()]
    b.push(ms[0])
    p = {"fen": b.board_fen(), "white": b.turn, "last": [ms[0].from_square, ms[0].to_square], "turns": []}
    for i, m in enumerate(ms[1:]):
        if i % 2:
            p["turns"][-1]["reply"] = step(b, m)
        else:
            legal = {}
            mates = []
            for x in b.legal_moves:
                legal.setdefault(x.from_square, [])
                if x.to_square not in legal[x.from_square]:
                    legal[x.from_square].append(x.to_square)
                b.push(x)
                if b.is_checkmate(): mates.append([x.from_square, x.to_square])
                b.pop()
            p["turns"].append({"move": step(b, m), "legal": legal, "mates": mates})
        b.push(m)
    return p
