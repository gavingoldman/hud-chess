# HUD Chess

Chess for MemoMind One smart glasses, built with MemoMind's GlassSDK.

![HUD Chess running in MemoMind Plugin Studio](docs/studio.png)

*The glasses' 600 × 350 display, captured in MemoMind Plugin Studio.*

**Status:** Phase 1 (offline pass-and-play) runs in Plugin Studio. Phase 2
(live Lichess games) is next. Not yet tested on real glasses.

## Features

- **Full rules.** Only legal moves are offered. Check, checkmate, stalemate,
  castling, en passant and promotion all work. Threefold repetition, the
  50-move rule and insufficient material end the game as draws automatically.
- **Made for the display.** 40 px squares on the 16-level green screen, with
  custom 32 × 32 piece sprites. White pieces are solid and bright, Black
  pieces are outlined, and empty light squares stay see-through.
- **Plays with one button.** Step through your movable pieces, click to pick
  one up, step through its legal squares (dots, or rings for captures), then
  click to play. A side panel shows whose turn it is, both clocks, the last
  move in standard notation and what the button does right now.
- **Every input the platform offers:** the glasses button, Bluetooth
  accessories such as rings (swipes, taps, keys, scroll wheel, air mouse,
  gamepad) and head turns.
- **Menu:** undo, flip board, coordinates, head turns on/off, new game, exit.
- **Small:** 29 KB of code and 17 KB of RAM, against platform limits of
  500 KB and 100 KB.

| Legal moves | Checkmate | Promotion |
| --- | --- | --- |
| ![Queen with its legal moves marked](GlassSDK/tests/chess/previews/03_queen_targets.png) | ![Scholar's Mate](GlassSDK/tests/chess/previews/04_checkmate.png) | ![Promotion picker](GlassSDK/tests/chess/previews/07_promotion.png) |

*Rendered by the test suite's simulator, with approximate fonts.*

## Try it in Plugin Studio (Windows)

You need MemoMind's SDK, which includes Plugin Studio:

```powershell
cd $HOME\Documents
git clone https://github.com/memomind-open/plugin-open-platform.git
```

1. Download `hud-chess-v1-for-studio.zip` from this repository's
   **Releases** page. It holds the plugin and a ready-built package, laid out
   like the SDK.
2. Extract it into the `plugin-open-platform` folder:

   ```powershell
   cd $HOME\Documents\plugin-open-platform
   Expand-Archive -Path $HOME\Downloads\hud-chess-v1-for-studio.zip -DestinationPath . -Force
   ```

3. Start Studio with `.\Studio\windows\gm-plugin-studio-desktop.exe`. Choose
   **HUD Chess v1** in the glass plugin dropdown and leave the phone plugin
   as **Not selected**.

The ready-built package hasn't been through MemoMind's publication review.

**Controls in Studio**

| To | Use |
| --- | --- |
| Move the cursor | **Down** or **Right** for next, **Up** or **Left** for previous, or the head-motion stick |
| Pick up a piece, or play the move | **Press**, one click |
| Put the piece back | **Press**, two clicks, or **Back** |
| Open the menu | **Press**, two clicks while nothing is picked up, or three clicks |
| Exit | Hold **Press** |

The two hint lines at the bottom of the display always say what one and two
clicks do at that moment.

## Build from source

1. Copy this repository's `GlassSDK` folder into your `plugin-open-platform`
   folder and let Windows merge it with the existing one.
2. From `plugin-open-platform\GlassSDK`, run:

   ```powershell
   py -m pip install -r build-host\tools\requirements-review.txt
   py build.py build --example game/chess
   ```

3. In Studio, click **Refresh repository** on the glass side.

The [plugin README](GlassSDK/examples/game/chess/README.md) has the full
Windows walkthrough, how the code works, the board format and the Phase 2
plan.

## Tests

The tests run on a PC with gcc or clang (on Windows, use WSL). From
`GlassSDK`, run `python3 tests/chess/run_tests.py`.

- **Rules:** perft move counts on 7 standard test positions (4,865,609
  positions at depth 5 from the start with `--deep`), move notation, castling
  and en passant edge cases, the draw rules and the board format.
- **The real plugin against a simulated glasses host,** under AddressSanitizer
  and UBSan. It plays Scholar's Mate through the controls and covers every
  input type, head turns, menus, promotion, clocks, the stop/start lifecycle,
  the phone-call overlay and hold-to-exit. It also checks recovery from a
  failure at each of the 194 screen-object allocations.

## Roadmap

- **Phase 2: live Lichess games.** A phone plugin follows your game through
  Lichess's official Board API and relays moves to and from the glasses. The
  glasses show the live board and clocks and only let you move your own
  pieces.
- **Voice moves** ("knight f3"), confirmed on the display before they're sent.
- **Real hardware:** tuning on MemoMind One glasses and with Bluetooth rings.

## Fair play

HUD Chess never connects a chess engine to live games, because Lichess bans
engine help. An engine may only ever be used for offline practice or for
analyzing finished games, kept apart from live play.

## Repository layout

| Path | Contents |
| --- | --- |
| `GlassSDK/examples/game/chess/` | The glasses plugin (C) |
| `GlassSDK/tests/chess/` | Tests, a simulated glasses host and the preview renderer |
| `docs/` | Screenshots |

The paths match MemoMind's SDK, so the folders drop straight in. The SDK
itself isn't included. It's available from
[memomind-open/plugin-open-platform](https://github.com/memomind-open/plugin-open-platform)
under MemoMind's own terms.

## Credits

By Gavin Goldman, built with help from Claude (Anthropic). Built on MemoMind's
GlassSDK. HUD Chess is an independent project and isn't affiliated with or
endorsed by MemoMind.

## License

MIT (see `LICENSE`). The license covers the files in this repository, not
MemoMind's SDK.
