# Morse Trainer for Nesso N1 (Two-Paddle Grove Input)

This project lets you practice Morse code with a two-paddle input:

- Dot paddle drives one GPIO HIGH while pressed
- Dash paddle drives another GPIO HIGH while pressed

The sketch decodes your keyed sequence into characters and also includes a practice mode with randomized target characters.

Output is shown in two places:

- Serial Monitor (always)
- Nesso N1 onboard LCD (when `M5Unified` is installed)

## Files

- `MorseTrainer.ino` - Arduino sketch

## Wiring

Use your Grove cable/breakout so the two signal wires map to two GPIOs on the Nesso N1.

1. Connect Grove GND to board GND
2. Connect Grove VCC as required by your paddle interface
3. Connect Dot signal to GPIO used by `DOT_PIN` (default `2`)
4. Connect Dash signal to GPIO used by `DASH_PIN` (default `3`)

Important:

- The sketch expects each signal to be LOW when idle and HIGH when pressed.
- If your interface is active-low, invert in hardware or adjust logic in code.

## Upload

Before upload, install the display support library:

1. In Arduino IDE, open Library Manager
2. Install `M5Unified` by M5Stack

Then:

1. Open `MorseTrainer.ino` in Arduino IDE
2. Select your Nesso N1 board profile and serial port
3. Upload
4. Open Serial Monitor at `115200` baud

At boot, the sketch prints whether LCD output is enabled or disabled.

## How It Works

- Each paddle release appends `.` or `-`
- After `LETTER_GAP_MS` of silence, the current sequence is decoded into a character
- After a longer `WORD_GAP_MS`, a space is emitted

On the LCD you will see:

- Current mode (`Decode` or `Practice`)
- Current symbol buffer (`Input`)
- Rolling decoded text (`Decoded`)
- Practice target and score (in practice mode)

Touch controls are shown as three buttons at the bottom of the LCD:

- `DECODE` switches to decode mode
- `PRACT` switches to practice mode
- `RESET` clears score and current buffers

Tune these constants in `MorseTrainer.ino` if needed:

- `LETTER_GAP_MS`
- `WORD_GAP_MS`
- `DEBOUNCE_MS`

## Serial Commands

- `h` help
- `d` decode mode (free keying)
- `p` practice mode (prompts random target character)
- `r` reset score and clear buffers

You can use either touch controls or serial commands; both drive the same internal mode/reset logic.

## Notes for Nesso N1

If your board core does not support `INPUT_PULLDOWN`, the sketch falls back to plain `INPUT`.
In that case, ensure your paddle interface provides a defined idle LOW level (external pulldown or driven logic).

If `M5Unified` is not installed, the sketch still runs in Serial-only mode.
