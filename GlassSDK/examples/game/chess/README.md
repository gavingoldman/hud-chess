# HUD Chess for MemoMind One (Phase 1)

Offline pass-and-play chess drawn on the glasses' 600 × 350 display. Two people
share one board, or you play both sides. It implements all the rules: check,
checkmate, stalemate, castling, en passant and promotion. Threefold repetition,
the 50-move rule and insufficient material end the game as draws automatically.

Phase 1 runs only on the glasses. It has no phone plugin and no internet.

## Files

| File | What it does |
| --- | --- |
| `chess_plugin.c` | The app: board and side panel (LVGL), all input including head turns, menu, clocks, hold-to-exit |
| `chess_rules.c` / `.h` | Chess rules: legal moves, check, mate, draws, move names like `Nf3`, the 37-byte board format |
| `chess_game.c` / `.h` | Game record: undo, repetition, results |
| `chess_assets.h` | Generated pictures: 12 pieces (32×32, 4-bit) and the a–h / 1–8 labels |
| `tools/make_assets.py` | Regenerates `chess_assets.h` if you change the art (`py -m pip install pillow` first) |
| `manifest.json` | Plugin ID, name and version |
| `../../../tests/chess/` | Tests that run on your PC, plus a screen simulator that writes preview images |

The SDK compiles **every** `.c` file in this folder into the plugin. That's
why the tests live in `GlassSDK/tests/chess` instead.

## Controls

Every input is turned into one of five actions.

| Action | Glasses button | Ring or other Bluetooth accessory | In Studio |
| --- | --- | --- | --- |
| **Next / previous** ("swipe") | (none; see head turns) | swipe right or down = next, left or up = previous; arrow keys; scroll wheel; air-mouse motion | in the accessory button panel, Down / Right = next and Up / Left = previous (Page and Scroll buttons and the keyboard arrows work too); head-motion stick right / left |
| **Pick up / play** ("pinch") | single click | tap, or whatever key the MemoMind app maps the pinch to: Select, Play/Pause, mouse click, gamepad A | **Press**, one click |
| **Cancel** | double click | double-tap, Back, right click | **Press**, two clicks, or **Back** |
| **Menu** | triple click (needs new glasses firmware), or Cancel while nothing is picked up | Menu key, touch long-press | **Press**, three clicks |
| **Exit** | hold for 2 seconds | (none) | hold **Press** |

**Head turns:** a quick turn of your head to the right means next, to the left
means previous. This works without a ring. The plugin reads the raw gyro and
counts a turn once it has swept far enough, then waits for your head to hold
still before counting another (see *How it's built*). On a host without raw
gyro data it falls back to the glasses' own left/right head gestures. You can
switch head turns off in the menu.

**Discovering your ring's keys:** every accessory key or touch gesture is
written to Studio's glasses log, for example
`chess: input key=45 source=4 usage=13:66 -> select`. Unknown keys show
`-> unmapped`. If your KiWear pinch shows up as unmapped, add its key number to
`key_action()` or `touch_action()` in `chess_plugin.c`.

**Playing a move:**

1. The bracket cursor starts on one of your movable pieces (the one nearest
   to your last move). Next/previous cycles through your movable pieces in
   reading order: left to right, top to bottom.
2. Pick up a piece. It gets a frame, and its legal destinations are marked:
   dots on empty squares, rings on captures. The cursor starts on the most
   central destination (e2 suggests e4, Ng1 suggests f3).
3. Next/previous cycles the destinations. Play moves the piece; Cancel puts it
   back.
4. If a pawn promotes, a picker offers Queen, Rook, Bishop and Knight.

**Menu:** Resume · Undo move · Flip board · Coordinates on/off ·
Head turns on/off · New game · Exit. New game and Exit need a second click.

**Side panel:** whose turn it is, both clocks (time used so far, paused while
the menu is open), check or the result, the last move (`Last: 12... Nf6`),
the piece under the cursor, and two lines of control hints. `< >` in a hint
means next/previous.

## Build and run on Windows

Steps 1–3 are one-time setup. Use **PowerShell** for every command (press
Win+X, then *Terminal* or *Windows PowerShell*). The SDK does not support the
old Command Prompt.

### 1. Install the tools

1. **Python 3** from python.org. The default options also install the `py`
   launcher used below. To check, run `py --version`.
2. **Git for Windows** from git-scm.com. You can skip this and use GitHub's
   *Code > Download ZIP* instead.
3. **Microsoft Edge WebView2 Runtime.** Most Windows 10/11 PCs already have
   it. Studio needs it, so install it from Microsoft if Studio won't open.

### 2. Get the SDK and add HUD Chess

```powershell
cd $HOME\Documents
git clone https://github.com/memomind-open/plugin-open-platform.git
cd plugin-open-platform
Expand-Archive -Path $HOME\Downloads\hud-chess-v1-for-studio.zip -DestinationPath . -Force
Test-Path .\GlassSDK\examples\game\chess\manifest.json
```

The zip is the one from this project's GitHub Releases page. The last command
must print `True`. If your zip is somewhere other than Downloads, change the
path in the `Expand-Archive` line. Working from the repository instead? Copy
its `GlassSDK` folder into `plugin-open-platform` and let Windows merge it
with the existing one.

### 3. Install the build's Python dependency

```powershell
py -m pip install -r GlassSDK\build-host\tools\requirements-review.txt
```

This installs PyNaCl. Every build encrypts a copy of your source for
MemoMind's review, and the build stops with
`Source encryption requires PyNaCl` if it's missing.

### 4. Build

```powershell
cd GlassSDK
py build.py build --example game/chess
```

The first build downloads the RISC-V compiler, which takes about 1.6 GB once
unpacked under `%LOCALAPPDATA%\GMPluginSDK`, and installs CMake and Ninja.
Later builds take seconds. A successful build ends like this (the order of
the three `plugin stack` lines can vary):

```text
plugin stack: maximum function frame 96/1024 B; ... chess_game.c.su
plugin stack: maximum function frame 176/1024 B; ... chess_rules.c.su
plugin stack: maximum function frame 144/1024 B; ... chess_plugin.c.su
packed XIP ...\chess.gmp: Flash=29200/512000 B; static RAM=17292 B ...
Built ...\GlassSDK\build-host\.build\game\chess\chess.gmp
```

### 5. Run it in Plugin Studio

```powershell
cd ..
.\Studio\windows\gm-plugin-studio-desktop.exe
```

1. Studio usually finds the `plugin-open-platform` folder by itself. If it
   doesn't, click **Import workspace** in the top toolbar, paste the folder's
   full path (for example `C:\Users\<you>\Documents\plugin-open-platform`)
   into the picker's address bar, press Enter and click **Select Folder**.
2. In the glass plugin dropdown, choose **HUD Chess v1**. Leave the phone
   plugin as **Not selected**, because this app has no phone side yet.
3. Play with the **Press** button, the accessory button panel and the
   head-motion stick (drag it left and right).
4. Studio's glasses log should show
   `chess: started (input extension on, head turns on, gyro)`, then one line
   per move, such as `chess: e4`.

Studio's runtime logs panel also shows every input as it arrives, for example
`chess: input head turn right -> next`.

### 6. Change something and rebuild

Edit a file, run `py build.py build --example game/chess` again from
`GlassSDK`, then press refresh on the glasses plugin card in Studio. Easy first
edits:
- the `LEVEL_...` brightness constants near the top of `chess_plugin.c`
- `TURN_FIRE`, which sets how far you have to turn your head

### Troubleshooting

- **`py` is not recognized:** reinstall Python and keep the "py launcher"
  option ticked.
- **`Source encryption requires PyNaCl`:** run step 3.
- **A compile error:** the SDK treats every warning as an error. The message
  names the file and line.
- **HUD Chess is missing from Studio:** rerun the `Test-Path` check, check
  that `GlassSDK\build-host\.build\game\chess\chess.gmp` exists, then click
  **Refresh repository** on the glass side.
- **The release zip already contains a built `chess.gmp`** at that path, so
  Studio can show the game even before you build. Your own build overwrites
  it. If a build fails, Studio keeps showing the last good one, so always
  check for the `Built ...chess.gmp` line.

## Later: install it on your glasses

Once your Developer Workbench access is approved:

1. Put the PC and the phone on the same Wi-Fi, and connect the MemoMind app
   to the glasses.
2. In Studio, select HUD Chess with no phone plugin. Studio shows a QR code.
3. In the app, open **Settings > Memo Lab > Developer Workbench > Scan to open
   app** and scan the code, or type Studio's IP address and port.

On the real glasses, check:
- whether the brightness levels look right
- whether the small coordinate labels are readable
- the head-turn sensitivity (`TURN_FIRE`), and whether turns fire by accident
  when you look around
- which keys your KiWear ring sends (watch the log)
- triple click, which needs updated firmware

## Tests (optional)

The tests need a C compiler. On Windows the easiest way is WSL:

1. Run `wsl --install` in PowerShell (as admin) and restart.
2. In Ubuntu, run `sudo apt install build-essential python3-pil`.
3. Run the tests:

```sh
cd /mnt/c/Users/<you>/Documents/plugin-open-platform/GlassSDK
python3 tests/chess/run_tests.py
```

- `test_chess_rules.c` checks:
  - perft counts on 7 standard positions; perft counts every reachable position to a given depth (`--deep` reaches 4,865,609 at depth 5 from the start)
  - notation
  - castling and en passant edge cases
  - the draw rules
  - the 37-byte format
- `sim_host.c` runs the real plugin against a fake glasses host and checks:
  - Scholar's Mate played through the UI
  - the menus, promotion and every input type
  - head turns from the gyro (jitter, drift, nods and the swing back are
    ignored) and the gesture fallback
  - clocks and the stop/start lifecycle
  - the phone-call overlay and exit
  - that a failure at each of the 194 UI object creations is cleaned up
- `render_scene.py` turns the simulator's screens into PNGs in
  `tests/chess/previews`. Its fonts are approximate.

## How it's built

- **Drawing.** Only LVGL is used, never the raw framebuffer:
  - 32 dim boxes for the dark squares
  - 64 image objects, one per square, whose picture changes as pieces move
  - dots, rings, frames and the bracket cursor on top
  - labels on the right

  That's about 195 objects, all created once at start. `render()` only
  touches what changed.
- **Brightness.** There are 16 levels. Dark squares are level 3; light squares
  are 0 (black, which is see-through on the glasses). White pieces are solid
  and bright with a dark outline; Black pieces have a dim body and a bright
  rim.
- **Head turns.** The sideways turn rate is gyro X minus gyro Y and the nod
  rate is gyro Z (the axes the SDK's IMU example plots). Each loop adds the
  sideways rate × elapsed milliseconds to a signed sweep. When the sweep
  passes `TURN_FIRE` (1200) the turn counts once; then nothing counts until
  both rates stay under `TURN_NOISE` (15) for `TURN_SETTLE_MS` (120 ms), which
  also swallows the swing back. Stillness, a mostly vertical movement or a
  change of direction resets the sweep.
- **Limits.** The plugin uses 29 KB of code and 17 KB of RAM (limits: 500 KB
  and 100 KB). Its largest stack frame is 176 B (limit 1 KB). There's no
  recursion on the glasses.
- **Board format (37 bytes)** for Phase 2:

  | Bytes | Contents |
  | --- | --- |
  | 0–31 | Two squares per byte, 4 bits each. Square a1 = 0 … h8 = 63; byte k holds square 2k in the high nibble. Piece codes: 0 empty, 1–6 White P N B R Q K, 9–14 Black. |
  | 32 | Side to move (bit 0) and castling rights (bits 1–4) |
  | 33 | En passant square, or 255 |
  | 34 | 50-move counter |
  | 35–36 | Move number |

  `chess_game_load()` already accepts this format. It rejects impossible
  positions and is tested.

## Phase 2 plan (outline, not built yet)

**Two halves:**
- **Phone plugin.** An HTML/JS package (`.mmpkg`) in
  `PhoneSDK/examples/hud-chess/`. Its manifest declares the `network`,
  `storage` and `device.messaging` permissions, with two channels.
- **Glasses plugin.** This one, plus a "live" mode that receives the board over
  Bluetooth and sends your moves back.

**Token.** Create a personal token at lichess.org/account/oauth/token with
only *Play games with the board API* (`board:play`) ticked. Paste it into the
phone plugin's settings screen once; it saves it with `gm.storage.set`.
Never put the token in the code.

**Flow:**
1. The phone opens `GET https://lichess.org/api/stream/event` with
   `Authorization: Bearer <token>`. When a `gameStart` event arrives, it opens
   `GET /api/board/game/stream/{gameId}`.
2. That stream sends `gameFull` first (your color, clocks, starting position),
   then a `gameState` after every move: all moves so far in UCI notation
   (`e2e4 e7e5 ...`), `wtime`, `btime` and `status`.
3. The phone replays the moves with a rules library, packs the position into
   the 37 bytes above, and sends it to the glasses. chess.js works for this:
   it only checks legal moves and is not an engine.
4. The glasses:
   - show the board, flipped to your color
   - only accept input on your turn
   - use the same controls to pick a move
   - send the move back as UCI text, e.g. `g1f3`
5. The phone posts `POST /api/board/game/{gameId}/move/{uci}`. The next
   `gameState` on the stream updates the glasses. If Lichess rejects the move,
   the phone sends an error and the glasses re-enable input.
6. Menu items for resign, draw offer and abort map to
   `POST /api/board/game/{id}/resign`, `/draw/yes` and `/abort`.

**Draft messages** (version byte first, little-endian):

| Direction and channel | Bytes |
| --- | --- |
| phone → glasses `0x4348`, STATE (56 B) | `[ver=1][type=1][seq u16][37-byte board][your color + your-turn bit][white ms u32][black ms u32][last move, 5 chars][status]` |
| glasses → phone `0x4349`, MOVE | `[ver=1][type=0x81][seq u16][uci, 5 chars]`; also RESIGN `0x82`, DRAW `0x83`, REQUEST_STATE `0x84` |

Both channels must be listed in the phone manifest's `device.messaging` scope.
Messages can be up to 81,901 bytes, so these are tiny.

**Fair-play rule (built in).** The live path contains only a
legal-move library, never Stockfish or any evaluation. If you add Stockfish
later, keep it in a separate *Analysis* mode that only opens finished games
(`status` ≠ `started`) or offline practice. Lichess bans engine help in live
games.

**Voice ("knight f3"):**
1. The phone records from the glasses mic with `gm.audio.openCapture()`.
2. It sends the audio to a speech-to-text service. The SDK has none, so you
   need a separate account and key.
3. It turns the words into a move, e.g. "knight f3" becomes `Nf3`, and matches
   that against the legal moves.
4. It shows the move on the HUD and waits for a click before sending it, so a
   misheard move never gets played.

**Lichess limits.** Board API games must be Rapid, Classical or
Correspondence. Blitz is only allowed in direct challenges, games against the
Lichess AI, and bulk pairings.

**Suggested order:**
1. A phone plugin that just shows your Lichess username. This proves network
   access, the token and browser-style requests inside the app. Lichess's own
   demo app runs in a browser, so this should work.
2. Send the start position to the glasses and show it.
3. Mirror a live game, read-only.
4. Send moves.
5. Add voice.

## Known limits

- Tested in Plugin Studio on Windows, but not yet on real glasses. The test
  simulator checks logic and layout, not the firmware's fonts, colors or
  timing.
- The clocks count time used. There are no time controls in Phase 1.
- Draws by repetition and the 50-move rule are automatic. Tournament rules
  have players claim them instead.
- The head-turn thresholds (`TURN_NOISE`, `TURN_FIRE`) haven't been tuned on
  real glasses yet.
- The game survives exiting only while the plugin stays loaded. The glasses
  have no permanent storage for plugins yet.
- A doc mismatch in the SDK: `ABI.md` says `on_unload` isn't called after a
  failed `on_load`, while `gm_plugin.h` says it is. This plugin has no
  `on_load`/`on_unload` work, so it's safe either way.
