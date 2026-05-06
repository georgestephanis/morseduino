# Morse Trainer for Nesso N1

Practice Morse code with a single straight key, a two-paddle non-iambic paddle, or a two-paddle iambic keyer — switchable at runtime.

Output appears in two places:

- Serial Monitor (always active)
- Nesso N1 onboard LCD (when `M5Unified` is installed)

## Files

| File               | Purpose                                |
| ------------------ | -------------------------------------- |
| `MorseTrainer.ino` | Main Arduino sketch                    |
| `NESSO-N1.md`      | Nesso N1 hardware reference            |
| `IAMBIC-MORSE.md`  | Background on iambic keying efficiency |
| `TODO.md`          | Planned features                       |

## Wiring

Connect your key(s) to the Grove PORT.A connector (HY2.0-4P) on the Nesso N1:

| Grove wire | Colour | Nesso N1 signal | Function                  |
| ---------- | ------ | --------------- | ------------------------- |
| 1          | Black  | GND             | Ground                    |
| 2          | Red    | 5 V             | Power                     |
| 3          | White  | **G5 (GPIO 5)** | Dash paddle               |
| 4          | Yellow | **G4 (GPIO 4)** | Dot paddle / straight key |

All signals are **active-low**: idle HIGH, key pressed/closed LOW.

For a straight key, connect only G4 (GPIO 4). G5 is ignored in `STRAIGHT` mode.

If your paddle interface is active-high, invert in hardware (or with safe level shifting); do not invert the sketch logic without updating this file and `AGENTS.md`.

## Upload

To enable the LCD, install the library first:

1. Arduino IDE → Library Manager → search `M5Unified` by M5Stack → Install

Then:

1. Open `MorseTrainer.ino`
2. Select the Nesso N1 board profile and your serial port
3. Upload
4. Open Serial Monitor at **115200 baud**

The sketch compiles and runs without `M5Unified`; it falls back to Serial-only output.

## Input Modes

| Mode       | Key(s)                | How it works                                                           |
| ---------- | --------------------- | ---------------------------------------------------------------------- |
| `STRAIGHT` | Single key on G4      | Hold time < 1.5 × DIT = dot; longer = dash                             |
| `PADDLE`   | Dot on G4, Dash on G5 | Symbol registered on paddle release                                    |
| `IAMBIC`   | Dot on G4, Dash on G5 | Keyer clock generates elements; squeezing alternates dot/dash (Mode A) |

Cycle through modes with the `i` serial command or the middle LCD button.

## Timing Model

All timing derives from one number — WPM:

```
DIT_MS   = 1200 / WPM       (element duration at chosen speed)
DASH     = 3 × DIT_MS
GAP      = 1 × DIT_MS       (between elements in iambic mode)
LETTER   = 4 × DIT_MS       (silence before decoding a letter)
WORD     = 9 × DIT_MS       (silence before inserting a space)
```

Default WPM is 15. Change it with `w<n>` (e.g. `w20`).

## Serial Output

The sketch echoes each element as it is confirmed:

- `·` (UTF-8 middle dot) for a dot; optionally followed by `(NNms)` for straight-key hold time
- `—` (UTF-8 em dash) for a dash
- `-> X` when a letter is decoded to character `X`
- `[word]` on a word boundary

Example decode output:

```
  · · · -> S
  - -> T
  [word]
  · - -> A
  - · -> N
```

## LCD Touch Controls

Three buttons appear at the bottom of the display:

| Button                   | Action                        |
| ------------------------ | ----------------------------- |
| Left (`DECODE`/`PRACT`)  | Toggle decode / practice mode |
| Middle (input mode name) | Cycle input mode              |
| Right (`RESET`)          | Reset session                 |

## Serial Commands

| Command | Action                           |
| ------- | -------------------------------- |
| `h`     | Show help                        |
| `d`     | Decode mode (free keying)        |
| `p`     | Practice mode (scored targets)   |
| `i`     | Cycle input mode                 |
| `r`     | Reset session                    |
| `w<n>`  | Set WPM, e.g. `w20` (range 5–40) |

## Nesso N1 Notes

- `LED_BUILTIN` resolves to `ExpanderPinError` on this board; the onboard LED is behind a PI4IOE5V6408 I/O expander and is not usable as a plain GPIO. The sketch provides no LED feedback.
- `A0` is not declared. The sketch uses `esp_random()` for entropy (hardware TRNG).
- If `INPUT_PULLUP` is unavailable, the sketch falls back to plain `INPUT`. Ensure your Grove interface holds the signal lines HIGH when idle.
