# Morse Trainer – Agent Instructions

## Project Overview

Arduino sketch for a Morse code practice trainer targeting the Arduino Nesso N1 (ESP32-C6). See [README.md](README.md) for wiring and usage, [NESSO-N1.md](NESSO-N1.md) for board hardware reference, and [TODO.md](TODO.md) for planned features.

## Primary File

All sketch logic lives in a single file: `MorseTrainer.ino`. There is intentionally no build system — upload is done directly through Arduino IDE.

## Key Architecture Facts

- Display output is **conditionally compiled** via `#if HAVE_M5UNIFIED`. Code touching `M5.Display` must always be inside that guard.
- Serial output must **always remain active** — it is the fallback when no display is present.
- Input is **always active-high** (idle LOW, pressed HIGH). Do not invert logic without updating the README wiring notes.
- Symbols are registered on **paddle release** (not press). This is intentional — see comments in `updatePaddle()`.
- Letter/word boundary detection is **purely time-based** using `LETTER_GAP_MS` and `WORD_GAP_MS`. These constants are deliberately tunable.
- The `setMode()` function is the **single entry point** for mode changes. Don't call `currentMode =` directly elsewhere.

## Nesso N1 Hardware Gotchas

- **`LED_BUILTIN` is unusable** — it resolves to `ExpanderPinError` because the onboard LED is behind a PI4IOE5V6408 I/O expander, not a direct GPIO. Never assign it to a `uint8_t` or call `pinMode`/`digitalWrite` on it.
- **`A0` does not exist** — the ESP32-C6 Nesso N1 Arduino variant declares no analog pin aliases. Use `esp_random()` for entropy; never `analogRead(A0)`.
- **Grove/LCD power may need expander calls** — see [NESSO-N1.md](NESSO-N1.md) for details.

## Conventions

- This is a **learning/teaching sketch**: every non-trivial decision should have a comment explaining the _why_, not just the _what_.
- Use `F()` macro for all string literals passed to `Serial.print()` to keep them in flash.
- Display redraws are dirty-flag throttled. Call `markDisplayDirty()` after any state change; don't call `renderDisplay()` directly from logic functions.
- Function names use camelCase. Constants use UPPER_SNAKE_CASE.

## Adding New Features

- New display regions must fit within the 135×240 (portrait) screen. The bottom 16px are reserved for touch buttons.
- New touch zones: update `renderDisplay()` to draw them and `handleTouchUI()` to hit-test them.
- New Serial commands: add to `handleSerialCommands()` and update `printHelp()`.
- New Morse symbols: add only to `MORSE_TABLE[]` — decode and encode are fully table-driven.

## No Build/Test Commands

There is no automated build or test pipeline. Compilation and upload are manual via Arduino IDE targeting the Nesso N1 board profile.
