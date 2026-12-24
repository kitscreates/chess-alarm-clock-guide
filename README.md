# Chess alarm clock

An alarm clock that keeps ringing until you solve a chess puzzle. In the background, it replays your real chess.com games, move by move.

You need an ESP32 with a display, a small speaker and a USB data cable. This code is set up for the Elecrow CrowPanel 5.0" ESP32 display (DIS07050H) with a speaker in its SPK connector. You can use any ESP32 and any display, but you will need to change the pins, screen size and display code to match (start with `src/panel.cpp`, `src/gfx.cpp` and `platformio.ini`).

## Put it on the board

1. Install [VS Code](https://code.visualstudio.com) and its "PlatformIO IDE" extension.
2. Choose File > Open Folder and open this folder, the one with `platformio.ini` in it.
3. Plug in the board and click Upload, the arrow in the bar at the bottom. The first time takes several minutes, because it downloads the ESP32 tools.
4. The clock asks for WiFi. Join the network called "Chess Clock" on your phone and pick your home WiFi.
5. On the clock, open Settings (the gear), then "Change" next to Chess.com, and type a username.

## Where things are

| File | What it does |
| --- | --- |
| `src/config.h` | The settings you're most likely to change |
| `src/main.cpp` | Every screen, the alarms, touch and the puzzles |
| `src/games.cpp` | Downloads the games and the daily puzzle from chess.com |
| `src/replay.h` | Reads chess.com's game files |
| `src/rules.h` | Chess rules, for the daily puzzle |
| `src/gfx.cpp`, `src/panel.cpp` | Drawing, and driving the display |
| `src/sound.cpp` | The alarm and sound effects |
| `src/net.cpp` | WiFi, the phone setup page and time zones |
| `src/assets.cpp` | Fonts, pieces, logo and puzzles, made by `tools/build_assets.py` |
| `design/` | The chess pieces and the logo, all SVGs you can swap out |
| `tools/` | Scripts that rebuild the art, sounds and puzzles, and test the chess code |

## Make it yours

Install the tools once: `pip install pillow resvg_py chess numpy pyserial`

- **Logo:** replace `design/logo.svg`, run `python3 tools/build_assets.py`, then upload.
- **Pieces:** every piece is its own SVG in `design/pieces`. Swap in your own SVGs with the same file names, or edit the colours in these ones, then do the same. Square drawings with a transparent background work best.
- **Alarm sound:** `python3 tools/build_alarm.py your-sound.mp3`, then upload. This one needs a Mac.
- **Words and timings:** edit `src/config.h`, then upload.

See `CREDITS.md` for the fonts and puzzles.
