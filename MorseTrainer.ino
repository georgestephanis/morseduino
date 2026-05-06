/*
  MorseTrainer.ino

  Two-paddle Morse code trainer for Arduino-compatible boards.
  - DOT paddle: pulls DOT_PIN HIGH while pressed
  - DASH paddle: pulls DASH_PIN HIGH while pressed

  Open Serial Monitor at 115200 baud.

  Learning sketch goals:
  1) Show how to read two physical inputs reliably (with debouncing).
  2) Show how to collect symbols over time and decide when a letter is complete.
  3) Show a table-driven way to map Morse patterns to characters.
  4) Keep logic readable enough that you can change timing and behavior safely.
*/

#include <Arduino.h>

#if __has_include(<M5Unified.h>)
#include <M5Unified.h>
#define HAVE_M5UNIFIED 1
#else
#define HAVE_M5UNIFIED 0
#endif

// Update these pin numbers for your Nesso N1 wiring.
// DOT_PIN and DASH_PIN should be connected to signal lines that are:
// - LOW when idle
// - HIGH while that paddle is pressed
const uint8_t DOT_PIN = 2;
const uint8_t DASH_PIN = 3;

// Note: the Nesso N1's onboard LED is behind a PI4IOE5V6408 I/O expander and
// is NOT accessible as a plain GPIO number. LED_BUILTIN resolves to
// ExpanderPinError on this board, so we cannot use it with pinMode/digitalWrite.
// Symbol feedback is provided through Serial and the display instead.

// Debounce window: ignore very fast transitions that are likely contact bounce.
const unsigned long DEBOUNCE_MS = 12;

// Timing model for decoding:
// - If no symbols arrive for LETTER_GAP_MS, finalize/decode the current letter.
// - If silence extends to WORD_GAP_MS, emit a space.
const unsigned long LETTER_GAP_MS = 650;
const unsigned long WORD_GAP_MS = 1400;

// Longest Morse patterns in our table are smaller than this; this cap prevents
// accidental runaway input from filling memory.
const size_t MAX_SYMBOLS = 9;

enum TrainerMode {
  // Free keying mode: everything you send is decoded and printed.
  MODE_DECODE = 0,
  // Quiz mode: sketch prompts a target and scores your attempt.
  MODE_PRACTICE = 1,
};

// Simple lookup row: Morse pattern string -> resulting character.
struct MorseMap {
  const char *pattern;
  char value;
};

// The decode table: edit here to add/remove symbols.
// Keeping this data in one place makes decode/encode logic very small.
const MorseMap MORSE_TABLE[] = {
  {".-", 'A'}, {"-...", 'B'}, {"-.-.", 'C'}, {"-..", 'D'}, {".", 'E'},
  {"..-.", 'F'}, {"--.", 'G'}, {"....", 'H'}, {"..", 'I'}, {".---", 'J'},
  {"-.-", 'K'}, {".-..", 'L'}, {"--", 'M'}, {"-.", 'N'}, {"---", 'O'},
  {".--.", 'P'}, {"--.-", 'Q'}, {".-.", 'R'}, {"...", 'S'}, {"-", 'T'},
  {"..-", 'U'}, {"...-", 'V'}, {".--", 'W'}, {"-..-", 'X'}, {"-.--", 'Y'},
  {"--..", 'Z'},

  {"-----", '0'}, {".----", '1'}, {"..---", '2'}, {"...--", '3'}, {"....-", '4'},
  {".....", '5'}, {"-....", '6'}, {"--...", '7'}, {"---..", '8'}, {"----.", '9'},

  {".-.-.-", '.'}, {"--..--", ','}, {"..--..", '?'}, {"-..-.", '/'},
  {".-..-.", '"'}, {"-.-.--", '!'}, {"-....-", '-'}, {"-.--.", '('}, {"-.--.-", ')'},
};

const size_t MORSE_TABLE_COUNT = sizeof(MORSE_TABLE) / sizeof(MORSE_TABLE[0]);

struct PaddleState {
  // Hardware pin and symbol represented by this paddle.
  uint8_t pin;
  char symbol;

  // Debounce state:
  // - lastReading changes immediately with raw GPIO reads
  // - stablePressed only updates after DEBOUNCE_MS of stability
  bool stablePressed;
  bool lastReading;
  unsigned long lastTransition;
};

PaddleState dotPaddle = {DOT_PIN, '.', false, false, 0};
PaddleState dashPaddle = {DASH_PIN, '-', false, false, 0};

TrainerMode currentMode = MODE_DECODE;

// Buffer of dots/dashes for the *current* letter being entered.
// Example: user keys ".-" then pauses -> buffer decodes to 'A'.
char symbolBuffer[MAX_SYMBOLS + 1] = {0};
size_t symbolLen = 0;

// Timestamp of last accepted symbol; used for gap timing decisions.
unsigned long lastSymbolAt = 0;

// Once a letter is completed, this tells us to watch for a longer silence and
// insert a word-space if appropriate.
bool pendingWordSpace = false;

// Practice mode score counters.
unsigned long practiceCorrect = 0;
unsigned long practiceWrong = 0;
char practiceTarget = 'A';

// A short on-screen text window for decoded output (rolling line).
const size_t DECODED_LINE_MAX = 40;
char decodedLine[DECODED_LINE_MAX + 1] = {0};
size_t decodedLineLen = 0;

// Latest grading feedback for practice mode display.
char lastPracticeResult[28] = "Ready";

// Dirty-flag rendering keeps display updates efficient.
bool displayDirty = true;
unsigned long lastDisplayRefreshAt = 0;

// Touch UI state for simple tap handling.
bool touchWasDown = false;
unsigned long lastTouchActionAt = 0;
const unsigned long TOUCH_ACTION_COOLDOWN_MS = 250;

void setMode(TrainerMode mode) {
  if (currentMode == mode) {
    return;
  }

  currentMode = mode;
  clearSymbolBuffer();
  setPracticeResultText("Ready");

  if (currentMode == MODE_DECODE) {
    Serial.println();
    Serial.println(F("Switched to decode mode."));
  } else {
    Serial.println();
    Serial.println(F("Switched to practice mode."));
    nextPracticeTarget();
  }

  markDisplayDirty();
}

void markDisplayDirty() {
  displayDirty = true;
}

void appendDecodedLine(char c) {
  if (decodedLineLen < DECODED_LINE_MAX) {
    decodedLine[decodedLineLen++] = c;
    decodedLine[decodedLineLen] = '\0';
    return;
  }

  // Sliding window: drop oldest char and append newest.
  memmove(decodedLine, decodedLine + 1, DECODED_LINE_MAX - 1);
  decodedLine[DECODED_LINE_MAX - 1] = c;
  decodedLine[DECODED_LINE_MAX] = '\0';
}

void setPracticeResultText(const char *text) {
  strncpy(lastPracticeResult, text, sizeof(lastPracticeResult) - 1);
  lastPracticeResult[sizeof(lastPracticeResult) - 1] = '\0';
}

void renderDisplay(bool force = false) {
#if HAVE_M5UNIFIED
  // Throttle redraws to avoid unnecessary SPI work.
  unsigned long now = millis();
  if (!force && !displayDirty && (now - lastDisplayRefreshAt) < 60) {
    return;
  }

  M5.Display.startWrite();
  M5.Display.fillScreen(0x0000);
  M5.Display.setTextColor(0xFFFF, 0x0000);
  M5.Display.setTextSize(1);

  M5.Display.setCursor(4, 4);
  M5.Display.print("Morse Trainer");

  M5.Display.setCursor(4, 20);
  M5.Display.print("Mode: ");
  if (currentMode == MODE_DECODE) {
    M5.Display.setTextColor(0x07FF, 0x0000);
    M5.Display.print("Decode");
  } else {
    M5.Display.setTextColor(0xFFE0, 0x0000);
    M5.Display.print("Practice");
  }

  M5.Display.setTextColor(0xFFFF, 0x0000);
  M5.Display.setCursor(4, 36);
  M5.Display.print("Input: ");
  M5.Display.print(symbolBuffer);

  M5.Display.setCursor(4, 52);
  M5.Display.print("Decoded:");
  M5.Display.setCursor(4, 64);
  M5.Display.print(decodedLine);

  if (currentMode == MODE_PRACTICE) {
    M5.Display.setCursor(4, 80);
    M5.Display.print("Target: ");
    M5.Display.print(practiceTarget);
    M5.Display.print(" ");
    M5.Display.print(encodeMorse(practiceTarget));

    M5.Display.setCursor(4, 96);
    M5.Display.print("Score: ");
    M5.Display.print(practiceCorrect);
    M5.Display.print("/");
    M5.Display.print(practiceCorrect + practiceWrong);

    M5.Display.setCursor(4, 112);
    M5.Display.print("Last: ");
    M5.Display.print(lastPracticeResult);
  }

  // Bottom touch buttons: Decode / Practice / Reset.
  // Nesso display is small, so we keep controls compact and always visible.
  int w = M5.Display.width();
  int h = M5.Display.height();
  int buttonY = h - 16;
  int buttonH = 14;
  int buttonW = w / 3;

  uint16_t decodeColor = (currentMode == MODE_DECODE) ? 0x07FF : 0x39E7;
  uint16_t practiceColor = (currentMode == MODE_PRACTICE) ? 0xFFE0 : 0x39E7;

  M5.Display.fillRect(0, buttonY, buttonW - 2, buttonH, decodeColor);
  M5.Display.fillRect(buttonW, buttonY, buttonW - 2, buttonH, practiceColor);
  M5.Display.fillRect(buttonW * 2, buttonY, w - (buttonW * 2), buttonH, 0xF800);

  M5.Display.setTextColor(0x0000, decodeColor);
  M5.Display.setCursor(4, buttonY + 3);
  M5.Display.print("DECODE");

  M5.Display.setTextColor(0x0000, practiceColor);
  M5.Display.setCursor(buttonW + 4, buttonY + 3);
  M5.Display.print("PRACT");

  M5.Display.setTextColor(0xFFFF, 0xF800);
  M5.Display.setCursor((buttonW * 2) + 10, buttonY + 3);
  M5.Display.print("RESET");

  M5.Display.endWrite();
  lastDisplayRefreshAt = now;
  displayDirty = false;
#else
  (void)force;
#endif
}

void setInputMode(uint8_t pin) {
  // Some MCU cores provide INPUT_PULLDOWN, some do not.
  // If unavailable, we use plain INPUT and expect external pull-down behavior.
#if defined(INPUT_PULLDOWN)
  pinMode(pin, INPUT_PULLDOWN);
#else
  pinMode(pin, INPUT);
#endif
}

char decodeMorse(const char *pattern) {
  // Linear search is simple and sufficient for this table size.
  for (size_t i = 0; i < MORSE_TABLE_COUNT; ++i) {
    if (strcmp(pattern, MORSE_TABLE[i].pattern) == 0) {
      return MORSE_TABLE[i].value;
    }
  }
  // '#' means "unknown pattern" so users can see decode failures.
  return '#';
}

const char *encodeMorse(char c) {
  // Practice mode prints helper text, so we also support reverse lookup.
  char upper = (char)toupper((int)c);
  for (size_t i = 0; i < MORSE_TABLE_COUNT; ++i) {
    if (MORSE_TABLE[i].value == upper) {
      return MORSE_TABLE[i].pattern;
    }
  }
  return "";
}

void printHelp() {
  // Compact command menu for Serial Monitor control.
  Serial.println();
  Serial.println(F("Commands:"));
  Serial.println(F("  h : show help"));
  Serial.println(F("  d : decode mode (free keying)"));
  Serial.println(F("  p : practice mode (target char prompts)"));
  Serial.println(F("  r : reset score and clear buffer"));
  Serial.println();
}

void clearSymbolBuffer() {
  // Reset current-letter state.
  symbolLen = 0;
  symbolBuffer[0] = '\0';
  markDisplayDirty();
}

void nextPracticeTarget() {
  // Fixed pool keeps practice focused on common alphanumerics.
  const char targets[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789";
  const size_t targetCount = sizeof(targets) - 1;

  // random(max) gives a value in [0, max).
  practiceTarget = targets[random(targetCount)];

  Serial.print(F("Target: "));
  Serial.print(practiceTarget);
  Serial.print(F("  ("));
  Serial.print(encodeMorse(practiceTarget));
  Serial.println(F(")"));

  markDisplayDirty();
}

void resetSession() {
  // Clears timing/input state and score counters.
  clearSymbolBuffer();
  pendingWordSpace = false;
  lastSymbolAt = 0;
  practiceCorrect = 0;
  practiceWrong = 0;
  setPracticeResultText("Ready");
  decodedLineLen = 0;
  decodedLine[0] = '\0';
  Serial.println(F("Session reset."));
  if (currentMode == MODE_PRACTICE) {
    nextPracticeTarget();
  }

  markDisplayDirty();
}

void handleDecodedChar(char c) {
  if (currentMode == MODE_DECODE) {
    // In decode mode we stream plain decoded text directly.
    if (c == ' ') {
      Serial.print(' ');
      appendDecodedLine(' ');
    } else {
      Serial.print(c);
      appendDecodedLine(c);
    }
    markDisplayDirty();
    return;
  }

  if (c == ' ' || c == '#') {
    // Ignore spaces/unknown symbols when grading in practice mode.
    return;
  }

  char upper = (char)toupper((int)c);
  bool ok = (upper == practiceTarget);
  if (ok) {
    ++practiceCorrect;
    Serial.print(F("Correct: "));
    Serial.print(upper);
    Serial.print(F("   score "));
    Serial.print(practiceCorrect);
    Serial.print(F("/"));
    Serial.println(practiceCorrect + practiceWrong);
    setPracticeResultText("Correct");
  } else {
    ++practiceWrong;
    Serial.print(F("Wrong: got "));
    Serial.print(upper);
    Serial.print(F(" expected "));
    Serial.print(practiceTarget);
    Serial.print(F(" ("));
    Serial.print(encodeMorse(practiceTarget));
    Serial.println(F(")"));
    setPracticeResultText("Wrong");
  }

  appendDecodedLine(upper);
  markDisplayDirty();

  nextPracticeTarget();
}

void flushLetterIfNeeded(unsigned long nowMs) {
  // Rule 1: if user paused long enough after entering symbols, finalize letter.
  if (symbolLen > 0 && (nowMs - lastSymbolAt) >= LETTER_GAP_MS) {
    char decoded = decodeMorse(symbolBuffer);
    handleDecodedChar(decoded);

    clearSymbolBuffer();
    pendingWordSpace = true;
    return;
  }

  // Rule 2: after a finalized letter, a longer pause means word boundary.
  if (symbolLen == 0 && pendingWordSpace && lastSymbolAt > 0 && (nowMs - lastSymbolAt) >= WORD_GAP_MS) {
    handleDecodedChar(' ');
    pendingWordSpace = false;
  }
}

void appendSymbol(char symbol) {
  // Add this paddle symbol to the current Morse letter.
  if (symbolLen < MAX_SYMBOLS) {
    symbolBuffer[symbolLen++] = symbol;
    symbolBuffer[symbolLen] = '\0';
  } else {
    // Safety path: if something goes wrong, recover cleanly.
    Serial.println(F("[warn] Symbol buffer overflow, clearing."));
    clearSymbolBuffer();
  }

  // This symbol resets our silence timers.
  lastSymbolAt = millis();
  pendingWordSpace = false;

  // Immediate feedback for learning: symbol echo on Serial (and display via dirty flag).
  Serial.print(symbol);
  markDisplayDirty();
}

void updatePaddle(PaddleState &paddle, unsigned long nowMs) {
  // Raw read from GPIO.
  bool readingPressed = (digitalRead(paddle.pin) == HIGH);

  // Any raw transition restarts debounce timer.
  if (readingPressed != paddle.lastReading) {
    paddle.lastReading = readingPressed;
    paddle.lastTransition = nowMs;
  }

  // Wait until signal has remained stable long enough.
  if ((nowMs - paddle.lastTransition) < DEBOUNCE_MS) {
    return;
  }

  // No stable state change; nothing to do.
  if (paddle.stablePressed == readingPressed) {
    return;
  }

  // Stable edge accepted.
  bool wasPressed = paddle.stablePressed;
  paddle.stablePressed = readingPressed;

  // We register symbol on release edge (pressed -> not pressed).
  // This tends to feel natural for paddles and avoids repeated symbol spam
  // while someone holds a paddle down.
  if (wasPressed && !paddle.stablePressed) {
    appendSymbol(paddle.symbol);
  }
}

void handleSerialCommands() {
  // Non-blocking command parsing keeps input handling responsive.
  while (Serial.available() > 0) {
    char cmd = (char)tolower(Serial.read());

    if (cmd == 'h') {
      printHelp();
    } else if (cmd == 'd') {
      setMode(MODE_DECODE);
    } else if (cmd == 'p') {
      setMode(MODE_PRACTICE);
    } else if (cmd == 'r') {
      resetSession();
    }
  }
}

void handleTouchUI(unsigned long nowMs) {
#if HAVE_M5UNIFIED
  int32_t x = -1;
  int32_t y = -1;
  bool touchDown = M5.Display.getTouch(&x, &y);

  // Trigger actions only on touch-down edge for single-action taps.
  bool risingEdge = (touchDown && !touchWasDown);
  touchWasDown = touchDown;

  if (!risingEdge) {
    return;
  }

  if ((nowMs - lastTouchActionAt) < TOUCH_ACTION_COOLDOWN_MS) {
    return;
  }

  int w = M5.Display.width();
  int h = M5.Display.height();
  int buttonY = h - 16;
  int buttonW = w / 3;

  if (y < buttonY) {
    return;
  }

  lastTouchActionAt = nowMs;

  if (x < buttonW) {
    setMode(MODE_DECODE);
  } else if (x < (buttonW * 2)) {
    setMode(MODE_PRACTICE);
  } else {
    resetSession();
  }
#else
  (void)nowMs;
#endif
}

void setup() {
  // Serial is used as our user interface for this learning sketch.
  Serial.begin(115200);
  while (!Serial) {
    // On boards with native USB serial, wait for monitor attachment.
    ;
  }

  // Seed pseudo-random target selection for practice mode.
  // A0 is not available on the Nesso N1 (ESP32-C6 variant has no Arduino analog
  // pin aliases). Use the ESP32 hardware TRNG instead — it provides real entropy.
  randomSeed(esp_random());

#if HAVE_M5UNIFIED
  // Initialize Nesso-compatible M5Unified stack and LCD.
  M5.begin();
  if (M5.Display.width() < M5.Display.height()) {
    M5.Display.setRotation(1);
  }
#endif

  setInputMode(DOT_PIN);
  setInputMode(DASH_PIN);

  // Initialize GPIO states and debounce baselines.
  dotPaddle.lastReading = (digitalRead(dotPaddle.pin) == HIGH);
  dotPaddle.stablePressed = dotPaddle.lastReading;
  dotPaddle.lastTransition = millis();

  dashPaddle.lastReading = (digitalRead(dashPaddle.pin) == HIGH);
  dashPaddle.stablePressed = dashPaddle.lastReading;
  dashPaddle.lastTransition = millis();

  Serial.println();
  Serial.println(F("Morse Trainer Ready"));
  Serial.println(F("Key with paddles; letters print after a short gap."));
#if HAVE_M5UNIFIED
  Serial.println(F("Display output enabled (M5Unified detected)."));
#else
  Serial.println(F("Display output disabled (M5Unified not found at compile time)."));
#endif
  printHelp();
  renderDisplay(true);
}

void loop() {
  // Main loop is intentionally tiny:
  // 1) Handle user commands from serial
  // 2) Poll and debounce both paddles
  // 3) Apply timing rules for letter/word boundaries
  unsigned long nowMs = millis();

#if HAVE_M5UNIFIED
  M5.update();
#endif

  handleSerialCommands();
  handleTouchUI(nowMs);
  updatePaddle(dotPaddle, nowMs);
  updatePaddle(dashPaddle, nowMs);
  flushLetterIfNeeded(nowMs);
  renderDisplay(false);
}
