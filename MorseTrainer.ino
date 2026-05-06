/*
  MorseTrainer.ino

  Morse code practice trainer for the Arduino Nesso N1 (ESP32-C6).

  Supports three input methods selectable at runtime:
    STRAIGHT — single key on G4; press duration decides dot vs dash
    PADDLE   — two-paddle non-iambic on G4 (dot) and G5 (dash)
    IAMBIC   — two-paddle iambic on G4/G5; squeezing both paddles generates
                alternating elements timed by the keyer clock (Mode A)

  Wiring — Grove PORT.A (HY2.0-4P connector) on Nesso N1:
    Wire 1 black : GND
    Wire 2 red   : 5 V
    Wire 3 white : G5  →  DASH paddle (or unused in straight-key mode)
    Wire 4 yellow: G4  →  DOT paddle / straight key

  All signals are active-low: idle HIGH, pressed/closed LOW.

  Open Serial Monitor at 115200 baud. Send 'h' for a command list.

  Learning sketch goals:
  1) Show reliable debounced GPIO reading for multiple input types.
  2) Show timing-based dot/dash discrimination for a straight key.
  3) Show an iambic keyer state machine driven by DIT_MS timing.
  4) Show a table-driven Morse decoder and encoder.
  5) Show how one WPM number drives all element and gap timing.
*/

#include <Arduino.h>
#include <M5Unified.h>
#define HAVE_M5UNIFIED 1

// ─────────────────────────────────────────────────────────────
//  PIN ASSIGNMENTS
// ─────────────────────────────────────────────────────────────
// Nesso N1 Grove PORT.A signal lines are labelled G4 and G5 in the docs,
// which correspond directly to GPIO 4 and GPIO 5 on the ESP32-C6.
// See NESSO-N1.md for the full connector pinout.

const uint8_t DOT_PIN  = 4;   // Grove G4 — dot paddle or straight key
const uint8_t DASH_PIN = 5;   // Grove G5 — dash paddle (PADDLE/IAMBIC only)

// LED_BUILTIN is unusable on this board: it resolves to ExpanderPinError
// because the onboard LED is behind a PI4IOE5V6408 I/O expander.
// Feedback is provided through Serial and the display only.

// ─────────────────────────────────────────────────────────────
//  TIMING
// ─────────────────────────────────────────────────────────────
// Every timing value in standard Morse derives from one "dit unit":
//   DIT_MS = 1200 / WPM   (gives milliseconds per dit at the chosen WPM)
//   Dash length              = 3 × DIT_MS
//   Inter-element gap        = 1 × DIT_MS  (handled inside iambic state machine)
//   Inter-letter gap (std)   = 3 × DIT_MS  (we use 4× for beginners)
//   Inter-word gap   (std)   = 7 × DIT_MS  (we use 9× for beginners)
//
// Changing WPM via the 'w' serial command recalculates all of these instantly.

const uint8_t WPM_MIN     = 5;
const uint8_t WPM_MAX     = 40;
const uint8_t WPM_DEFAULT = 15;

uint8_t       currentWpm          = WPM_DEFAULT;
unsigned long DIT_MS              = 1200UL / WPM_DEFAULT;  // 80 ms at 15 WPM
unsigned long LETTER_GAP_MS       = 4 * (1200UL / WPM_DEFAULT);
unsigned long WORD_GAP_MS         = 9 * (1200UL / WPM_DEFAULT);

// Straight-key threshold: presses shorter than this are dots, longer are dashes.
// 1.5× DIT_MS places the cut-off halfway between a dot (1×) and a dash (3×).
unsigned long STRAIGHT_THRESHOLD_MS = (unsigned long)(1.5f * (1200.0f / WPM_DEFAULT));

// Debounce window — must be much smaller than DIT_MS at the highest WPM.
const unsigned long DEBOUNCE_MS = 12;

void updateTimingFromWpm(uint8_t wpm) {
  currentWpm           = constrain(wpm, WPM_MIN, WPM_MAX);
  DIT_MS               = 1200UL / currentWpm;
  LETTER_GAP_MS        = 4 * DIT_MS;
  WORD_GAP_MS          = 9 * DIT_MS;
  STRAIGHT_THRESHOLD_MS = (unsigned long)(1.5f * (float)DIT_MS);
}

// ─────────────────────────────────────────────────────────────
//  MODES
// ─────────────────────────────────────────────────────────────
enum TrainerMode {
  TRAINER_DECODE   = 0,  // Free keying — every decoded character is printed.
  TRAINER_PRACTICE = 1,  // Quiz — sketch prompts a target and scores attempts.
};

enum InputMode {
  INPUT_STRAIGHT = 0,  // Single key on DOT_PIN; hold time = dot vs dash.
  INPUT_PADDLE   = 1,  // Two paddles, non-iambic; symbol on release.
  INPUT_IAMBIC   = 2,  // Two paddles, iambic squeeze; keyer clock drives elements.
};

TrainerMode trainerMode = TRAINER_DECODE;
InputMode   inputMode   = INPUT_PADDLE;

// Short display names — kept equal-width for tidy screen layout.
const char *const INPUT_MODE_NAMES[] = {"STRAIGHT", "PADDLE  ", "IAMBIC  "};

// ─────────────────────────────────────────────────────────────
//  MORSE TABLE
// ─────────────────────────────────────────────────────────────
// Edit only this table to add or remove symbols.
// decodeMorse() and encodeMorse() are fully table-driven.
struct MorseMap {
  const char *pattern;
  char        value;
};

const MorseMap MORSE_TABLE[] = {
  {".-",   'A'}, {"-...", 'B'}, {"-.-.", 'C'}, {"-..",  'D'}, {".",    'E'},
  {"..-.", 'F'}, {"--.",  'G'}, {"....", 'H'}, {"..",   'I'}, {".---", 'J'},
  {"-.-",  'K'}, {".-..", 'L'}, {"--",   'M'}, {"-.",   'N'}, {"---",  'O'},
  {".--.", 'P'}, {"--.-", 'Q'}, {".-.",  'R'}, {"...",  'S'}, {"-",    'T'},
  {"..-",  'U'}, {"...-", 'V'}, {".--",  'W'}, {"-..-", 'X'}, {"-.--", 'Y'},
  {"--..", 'Z'},

  {"-----", '0'}, {".----", '1'}, {"..---", '2'}, {"...--", '3'}, {"....-", '4'},
  {".....", '5'}, {"-....", '6'}, {"--...", '7'}, {"---..", '8'}, {"----.", '9'},

  {".-.-.-", '.'}, {"--..--", ','}, {"..--..", '?'}, {"-..-.", '/'},
  {".-..-.", '"'}, {"-.-.--", '!'}, {"-....-", '-'}, {"-.--.", '('}, {"-.--.-", ')'},
};

const size_t MORSE_TABLE_COUNT = sizeof(MORSE_TABLE) / sizeof(MORSE_TABLE[0]);

// ─────────────────────────────────────────────────────────────
//  SYMBOL BUFFER
// ─────────────────────────────────────────────────────────────
// Accumulates dots and dashes for the current letter.
// When silence >= LETTER_GAP_MS the buffer is decoded and cleared.

const size_t MAX_SYMBOLS = 9;
char         symbolBuffer[MAX_SYMBOLS + 1] = {0};
size_t       symbolLen                     = 0;
unsigned long lastSymbolAt                 = 0;
bool          pendingWordSpace             = false;

// ─────────────────────────────────────────────────────────────
//  PRACTICE STATE
// ─────────────────────────────────────────────────────────────
unsigned long practiceCorrect = 0;
unsigned long practiceWrong   = 0;
char          practiceTarget  = 'A';

// ─────────────────────────────────────────────────────────────
//  DISPLAY STATE
// ─────────────────────────────────────────────────────────────
// Rolling decoded-output line (fits one text-size-1 row on the 240 px wide display).
const size_t DECODED_LINE_MAX = 36;
char   decodedLine[DECODED_LINE_MAX + 1] = {0};
size_t decodedLineLen                    = 0;

char lastPracticeResult[16] = "Ready";

bool          displayDirty         = true;
unsigned long lastDisplayRefreshAt = 0;
// Hard cap on LCD redraw rate. Full-screen clears can flicker on the ST7789,
// so we batch rapid state changes and draw at a steadier cadence.
const unsigned long DISPLAY_MIN_REDRAW_MS = 100;  // ~10 FPS max
// While keying, prioritize input polling over LCD redraws. Full-screen draws
// can take long enough to miss short paddle events at higher speeds.
const unsigned long DISPLAY_KEYING_PAUSE_MS = 30;

// Touch UI cooldown — prevents double-firing on a single tap.
bool          touchWasDown      = false;
unsigned long lastTouchActionAt = 0;
const unsigned long TOUCH_COOLDOWN_MS = 300;

// ─────────────────────────────────────────────────────────────
//  GPIO DEBUG MODE STATE
// ─────────────────────────────────────────────────────────────
// When active, the sketch polls selected GPIOs and reports level changes on
// Serial. Normal Morse input is paused. Toggle with 'g'.
//
// Keep this watch list conservative. We intentionally avoid UART and internal
// bus pins to prevent interfering with USB serial, LCD, LoRa, or I2C traffic.
// Default: only the Morse input pins (G4/G5).

static const uint8_t DEBUG_SCAN_PINS[] = { DOT_PIN, DASH_PIN };
static const size_t DEBUG_SCAN_COUNT =
    sizeof(DEBUG_SCAN_PINS) / sizeof(DEBUG_SCAN_PINS[0]);

bool    debugGpioMode                    = false;
uint8_t debugPinState[DEBUG_SCAN_COUNT]  = {0};

// ─────────────────────────────────────────────────────────────
//  PADDLE DEBOUNCE STATE
// ─────────────────────────────────────────────────────────────
// Used by all three input modes. Symbol commitment is handled separately
// per mode so the same debounce logic can be shared cleanly.
struct PaddleState {
  uint8_t pin;
  char    symbol;         // '.' or '-', used in PADDLE mode
  bool    stablePressed;  // Current debounced state
  bool    lastReading;    // Raw reading from last poll
  unsigned long lastTransition; // millis() of last raw-state change
};

PaddleState dotPaddle  = {DOT_PIN,  '.', false, false, 0};
PaddleState dashPaddle = {DASH_PIN, '-', false, false, 0};

// ─────────────────────────────────────────────────────────────
//  STRAIGHT KEY STATE
// ─────────────────────────────────────────────────────────────
// Tracks the timestamp of the most recent press edge so release can measure
// how long the key was held.
unsigned long straightKeyPressedAt = 0;
bool          straightKeyPrevStable = false;

// ─────────────────────────────────────────────────────────────
//  IAMBIC KEYER STATE MACHINE
// ─────────────────────────────────────────────────────────────
// The keyer generates elements from timing rather than from paddle releases.
// This is Mode A: the keyer stops at the end of the current element once
// both paddles are released. See IAMBIC-MORSE.md for background and caveats.
//
// State transitions:
//   IK_IDLE  →  IK_DOT or IK_DASH  (when a paddle is held)
//   IK_DOT   →  IK_GAP              (after 1 × DIT_MS)
//   IK_DASH  →  IK_GAP              (after 3 × DIT_MS)
//   IK_GAP   →  IK_DOT/IK_DASH/IK_IDLE  (after 1 × DIT_MS, based on paddles)
enum IambicState { IK_IDLE, IK_DOT, IK_DASH, IK_GAP };

IambicState   ikState      = IK_IDLE;
unsigned long ikStateStart = 0;
char          ikLastSent   = 0;  // Most recently committed element, used to
                                  // decide which element alternates on a squeeze.

// Track squeeze ordering: whichever paddle closes first determines the first
// element when both paddles are held from IK_IDLE.
bool          ikPrevDotHeld   = false;
bool          ikPrevDashHeld  = false;
unsigned long ikDotPressedAt  = 0;
unsigned long ikDashPressedAt = 0;

// ─────────────────────────────────────────────────────────────
//  FORWARD DECLARATIONS
// ─────────────────────────────────────────────────────────────
void markDisplayDirty();
void clearSymbolBuffer();
void appendSymbol(char symbol, unsigned long holdMs = 0);
void nextPracticeTarget();
void setPracticeResultText(const char *text);
const char *encodeMorse(char c);
void setTrainerMode(TrainerMode mode);
void setInputMode(InputMode mode);
// debouncePaddle uses PaddleState by reference; declaring it here keeps the
// prototype AFTER the struct definition so the Arduino IDE preprocessor does
// not auto-generate a forward declaration and place it before PaddleState.
void debouncePaddle(PaddleState &p, unsigned long nowMs);

// ─────────────────────────────────────────────────────────────
//  MORSE DECODE / ENCODE
// ─────────────────────────────────────────────────────────────
char decodeMorse(const char *pattern) {
  for (size_t i = 0; i < MORSE_TABLE_COUNT; ++i) {
    if (strcmp(pattern, MORSE_TABLE[i].pattern) == 0) {
      return MORSE_TABLE[i].value;
    }
  }
  return '#';  // '#' signals an unrecognised pattern.
}

const char *encodeMorse(char c) {
  char upper = (char)toupper((int)c);
  for (size_t i = 0; i < MORSE_TABLE_COUNT; ++i) {
    if (MORSE_TABLE[i].value == upper) return MORSE_TABLE[i].pattern;
  }
  return "";
}

// ─────────────────────────────────────────────────────────────
//  DISPLAY HELPERS
// ─────────────────────────────────────────────────────────────
void markDisplayDirty() { displayDirty = true; }

void appendDecodedLine(char c) {
  if (decodedLineLen < DECODED_LINE_MAX) {
    decodedLine[decodedLineLen++] = c;
    decodedLine[decodedLineLen]   = '\0';
    return;
  }
  // Sliding window: drop oldest character, append newest.
  memmove(decodedLine, decodedLine + 1, DECODED_LINE_MAX - 1);
  decodedLine[DECODED_LINE_MAX - 1] = c;
  decodedLine[DECODED_LINE_MAX]     = '\0';
}

void setPracticeResultText(const char *text) {
  strncpy(lastPracticeResult, text, sizeof(lastPracticeResult) - 1);
  lastPracticeResult[sizeof(lastPracticeResult) - 1] = '\0';
}

void renderDisplay(bool force = false) {
#if HAVE_M5UNIFIED
  // Throttle redraws to avoid excessive SPI bus traffic and visible flicker.
  unsigned long now = millis();
  if (!force) {
    if ((now - lastDisplayRefreshAt) < DISPLAY_MIN_REDRAW_MS) return;
    if (!displayDirty) return;
  }

  M5.Display.startWrite();
  M5.Display.fillScreen(0x0000);
  M5.Display.setTextSize(1);

  // ── Row 1: Title ─────────────────────────────────────────
  M5.Display.setTextColor(0xFFFF, 0x0000);
  M5.Display.setCursor(4, 4);
  M5.Display.print(F("MORSE TRAINER"));

  // ── Row 2: Status — input mode + WPM + trainer mode ──────
  M5.Display.setCursor(4, 16);
  M5.Display.setTextColor(0x07FF, 0x0000);
  M5.Display.print(INPUT_MODE_NAMES[inputMode]);
  M5.Display.setTextColor(0xFFFF, 0x0000);
  M5.Display.print(F("  "));
  M5.Display.print(currentWpm);
  M5.Display.print(F("WPM  "));
  if (trainerMode == TRAINER_DECODE) {
    M5.Display.setTextColor(0x07FF, 0x0000);
    M5.Display.print(F("DECODE"));
  } else {
    M5.Display.setTextColor(0xFFE0, 0x0000);
    M5.Display.print(F("PRACTICE"));
  }

  // ── Row 3: Current symbol input ──────────────────────────
  M5.Display.setTextColor(0xFFFF, 0x0000);
  M5.Display.setCursor(4, 30);
  M5.Display.print(F("Keys: "));
  M5.Display.print(symbolBuffer);

  // ── Rows 4+: Mode-specific content ───────────────────────
  if (trainerMode == TRAINER_DECODE) {
    M5.Display.setCursor(4, 48);
    M5.Display.print(F("Decoded:"));
    M5.Display.setCursor(4, 60);
    M5.Display.print(decodedLine);
  } else {
    M5.Display.setCursor(4, 46);
    M5.Display.print(F("Target: "));
    M5.Display.setTextColor(0xFFE0, 0x0000);
    M5.Display.print(practiceTarget);
    M5.Display.print(F("  "));
    M5.Display.print(encodeMorse(practiceTarget));

    M5.Display.setTextColor(0xFFFF, 0x0000);
    M5.Display.setCursor(4, 58);
    M5.Display.print(F("Score: "));
    M5.Display.print(practiceCorrect);
    M5.Display.print(F("/"));
    M5.Display.print(practiceCorrect + practiceWrong);

    M5.Display.setCursor(4, 70);
    M5.Display.print(F("Last: "));
    if (strcmp(lastPracticeResult, "Correct") == 0) {
      M5.Display.setTextColor(0x07E0, 0x0000);
    } else if (strcmp(lastPracticeResult, "Wrong") == 0) {
      M5.Display.setTextColor(0xF800, 0x0000);
    }
    M5.Display.print(lastPracticeResult);

    M5.Display.setTextColor(0xFFFF, 0x0000);
    M5.Display.setCursor(4, 82);
    M5.Display.print(F("Hist: "));
    M5.Display.print(decodedLine);
  }

  // ── Bottom touch buttons ──────────────────────────────────
  // Left   : toggle DECODE / PRACTICE
  // Middle : cycle input mode (STRAIGHT → PADDLE → IAMBIC)
  // Right  : RESET session
  //
  // The bottom 16 px are reserved for these buttons on the 135 px tall display.
  int w    = M5.Display.width();
  int h    = M5.Display.height();
  int btnY = h - 16;
  int btnH = 14;
  int btnW = w / 3;

  uint16_t modeColor  = (trainerMode == TRAINER_DECODE) ? 0x07FF : 0xFFE0;
  uint16_t inputColor = 0x39E7;
  uint16_t resetColor = 0xF800;

  M5.Display.fillRect(0,        btnY, btnW - 2,        btnH, modeColor);
  M5.Display.fillRect(btnW,     btnY, btnW - 2,        btnH, inputColor);
  M5.Display.fillRect(btnW * 2, btnY, w - (btnW * 2), btnH, resetColor);

  M5.Display.setTextColor(0x0000, modeColor);
  M5.Display.setCursor(8, btnY + 3);
  M5.Display.print(trainerMode == TRAINER_DECODE ? F("DECODE") : F("PRACT "));

  M5.Display.setTextColor(0x0000, inputColor);
  M5.Display.setCursor(btnW + 4, btnY + 3);
  M5.Display.print(INPUT_MODE_NAMES[inputMode]);

  M5.Display.setTextColor(0xFFFF, resetColor);
  M5.Display.setCursor(btnW * 2 + 10, btnY + 3);
  M5.Display.print(F("RESET"));

  M5.Display.endWrite();
  lastDisplayRefreshAt = now;
  displayDirty         = false;
#else
  (void)force;
#endif
}

// ─────────────────────────────────────────────────────────────
//  SYMBOL BUFFER
// ─────────────────────────────────────────────────────────────
void clearSymbolBuffer() {
  symbolLen        = 0;
  symbolBuffer[0]  = '\0';
  markDisplayDirty();
}

// Called whenever a new dot or dash is confirmed from any input mode.
// holdMs is only non-zero in STRAIGHT mode, where it reflects the measured
// press duration — useful feedback for learners calibrating their timing.
void appendSymbol(char symbol, unsigned long holdMs) {
  if (symbolLen < MAX_SYMBOLS) {
    symbolBuffer[symbolLen++] = symbol;
    symbolBuffer[symbolLen]   = '\0';
  } else {
    // Safety path: recover cleanly rather than silently overrunning.
    Serial.println(F(" [buf overflow, cleared]"));
    clearSymbolBuffer();
    symbolBuffer[symbolLen++] = symbol;
    symbolBuffer[symbolLen]   = '\0';
  }

  lastSymbolAt     = millis();
  pendingWordSpace = false;

  // Serial feedback: · for dot, — for dash.
  // In straight-key mode, also print the measured hold time so learners can
  // see whether their dot/dash timing is landing where they intend.
  if (holdMs > 0) {
    Serial.print(symbol == '.' ? F("\xC2\xB7(") : F("\xE2\x80\x94("));
    Serial.print(holdMs);
    Serial.print(F("ms) "));
  } else {
    Serial.print(symbol == '.' ? F("\xC2\xB7 ") : F("\xE2\x80\x94 "));
  }

  markDisplayDirty();
}

// ─────────────────────────────────────────────────────────────
//  PRACTICE HELPERS
// ─────────────────────────────────────────────────────────────
void nextPracticeTarget() {
  const char targets[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789";
  const size_t count   = sizeof(targets) - 1;
  // random() is seeded from the hardware TRNG in setup().
  practiceTarget = targets[random(count)];

  Serial.println();
  Serial.print(F("  Target: "));
  Serial.print(practiceTarget);
  Serial.print(F("  ("));
  Serial.print(encodeMorse(practiceTarget));
  Serial.println(F(")"));
  markDisplayDirty();
}

// ─────────────────────────────────────────────────────────────
//  TRAINER LOGIC
// ─────────────────────────────────────────────────────────────
void handleDecodedChar(char c) {
  // Called once per finalised letter (or when a word gap is detected).
  if (trainerMode == TRAINER_DECODE) {
    if (c == ' ') {
      Serial.println(F(" [word]"));
      Serial.print(F("  "));  // Indent next symbol run.
      appendDecodedLine(' ');
    } else {
      // Show the full symbol sequence then the decoded letter on the same line.
      Serial.print(F("-> "));
      Serial.println(c);
      Serial.print(F("  "));
      appendDecodedLine(c);
    }
    markDisplayDirty();
    return;
  }

  // Practice mode — spaces and unknowns don't count as attempts.
  if (c == ' ' || c == '#') return;

  char upper = (char)toupper((int)c);
  bool ok    = (upper == practiceTarget);

  if (ok) {
    ++practiceCorrect;
    Serial.print(F("-> "));
    Serial.print(upper);
    Serial.print(F("  OK    score "));
    Serial.print(practiceCorrect);
    Serial.print(F("/"));
    Serial.println(practiceCorrect + practiceWrong);
    setPracticeResultText("Correct");
  } else {
    ++practiceWrong;
    Serial.print(F("-> "));
    Serial.print(upper);
    Serial.print(F("  MISS  expected "));
    Serial.print(practiceTarget);
    Serial.print(F(" ("));
    Serial.print(encodeMorse(practiceTarget));
    Serial.print(F(")  score "));
    Serial.print(practiceCorrect);
    Serial.print(F("/"));
    Serial.println(practiceCorrect + practiceWrong);
    setPracticeResultText("Wrong");
  }

  appendDecodedLine(upper);
  markDisplayDirty();
  nextPracticeTarget();
}

void flushLetterIfNeeded(unsigned long nowMs) {
  // Rule 1: silence after symbols long enough → decode the buffered letter.
  if (symbolLen > 0 && (nowMs - lastSymbolAt) >= LETTER_GAP_MS) {
    handleDecodedChar(decodeMorse(symbolBuffer));
    clearSymbolBuffer();
    pendingWordSpace = true;
    return;
  }

  // Rule 2: silence long enough after a completed letter → word boundary.
  if (symbolLen == 0 && pendingWordSpace && lastSymbolAt > 0 &&
      (nowMs - lastSymbolAt) >= WORD_GAP_MS) {
    handleDecodedChar(' ');
    pendingWordSpace = false;
  }
}

void resetSession() {
  clearSymbolBuffer();
  pendingWordSpace     = false;
  lastSymbolAt         = 0;
  practiceCorrect      = 0;
  practiceWrong        = 0;
  decodedLineLen       = 0;
  decodedLine[0]       = '\0';
  ikState              = IK_IDLE;
  ikLastSent           = 0;
  ikPrevDotHeld        = false;
  ikPrevDashHeld       = false;
  ikDotPressedAt       = 0;
  ikDashPressedAt      = 0;
  straightKeyPressedAt = 0;
  straightKeyPrevStable = false;
  setPracticeResultText("Ready");
  Serial.println(F("[reset]"));
  if (trainerMode == TRAINER_PRACTICE) nextPracticeTarget();
  markDisplayDirty();
}

// ─────────────────────────────────────────────────────────────
//  MODE SWITCHING  (single entry point per dimension)
// ─────────────────────────────────────────────────────────────
// Use these functions — never write to trainerMode or inputMode directly.
// They ensure consistent state cleanup every time a mode changes.

void setTrainerMode(TrainerMode mode) {
  if (trainerMode == mode) return;
  trainerMode = mode;
  clearSymbolBuffer();
  setPracticeResultText("Ready");
  ikState    = IK_IDLE;
  ikLastSent = 0;
  ikPrevDotHeld   = false;
  ikPrevDashHeld  = false;
  ikDotPressedAt  = 0;
  ikDashPressedAt = 0;
  if (trainerMode == TRAINER_DECODE) {
    Serial.println(F("[trainer: DECODE]"));
  } else {
    Serial.println(F("[trainer: PRACTICE]"));
    nextPracticeTarget();
  }
  markDisplayDirty();
}

void setInputMode(InputMode mode) {
  inputMode  = mode;
  ikState    = IK_IDLE;
  ikLastSent = 0;
  ikPrevDotHeld   = false;
  ikPrevDashHeld  = false;
  ikDotPressedAt  = 0;
  ikDashPressedAt = 0;
  clearSymbolBuffer();
  Serial.print(F("[input: "));
  Serial.print(INPUT_MODE_NAMES[inputMode]);
  Serial.println(F("]"));
  markDisplayDirty();
}

void cycleInputMode() {
  setInputMode((InputMode)((inputMode + 1) % 3));
}

// ─────────────────────────────────────────────────────────────
//  GPIO SETUP
// ─────────────────────────────────────────────────────────────
void setupInputPin(uint8_t pin) {
  // Use hardware pull-up so lines idle HIGH; a key press pulls LOW.
  // This matches active-low paddle wiring and avoids floating inputs.
  #if defined(INPUT_PULLUP)
    pinMode(pin, INPUT_PULLUP);
#else
  pinMode(pin, INPUT);
#endif
}

// ─────────────────────────────────────────────────────────────
//  SHARED DEBOUNCE
// ─────────────────────────────────────────────────────────────
// Updates PaddleState.stablePressed only — does not commit any symbols.
// All three input modes call this to keep their GPIO state current.
void debouncePaddle(PaddleState &p, unsigned long nowMs) {
  bool reading = (digitalRead(p.pin) == LOW);
  if (reading != p.lastReading) {
    p.lastReading    = reading;
    p.lastTransition = nowMs;
  }
  if ((nowMs - p.lastTransition) < DEBOUNCE_MS) return;
  p.stablePressed = reading;
}

// ─────────────────────────────────────────────────────────────
//  INPUT: STRAIGHT KEY
// ─────────────────────────────────────────────────────────────
// Only DOT_PIN is used. The duration of each press determines whether the
// symbol is a dot or a dash, using STRAIGHT_THRESHOLD_MS as the boundary.
void updateStraightKey(unsigned long nowMs) {
  debouncePaddle(dotPaddle, nowMs);
  bool stableNow = dotPaddle.stablePressed;

  if (!straightKeyPrevStable && stableNow) {
    // Press edge: record when it started.
    // Print an open bracket so the Serial output shows the key is down.
    straightKeyPressedAt = nowMs;
    Serial.print(F("["));
  } else if (straightKeyPrevStable && !stableNow) {
    // Release edge: measure the hold time and decide dot vs dash.
    unsigned long held = nowMs - straightKeyPressedAt;
    char symbol = (held < STRAIGHT_THRESHOLD_MS) ? '.' : '-';
    Serial.print(F("]"));
    appendSymbol(symbol, held);
  }

  straightKeyPrevStable = stableNow;
}

// ─────────────────────────────────────────────────────────────
//  INPUT: NON-IAMBIC PADDLE
// ─────────────────────────────────────────────────────────────
// Symbols are registered on the release edge, not the press edge.
// This is intentional: it lets operators make partial motions without
// accidentally sending, and it avoids symbol spam when holding a paddle.
void updatePaddleInputs(unsigned long nowMs) {
  bool prevDot  = dotPaddle.stablePressed;
  bool prevDash = dashPaddle.stablePressed;

  debouncePaddle(dotPaddle,  nowMs);
  debouncePaddle(dashPaddle, nowMs);

  if (prevDot  && !dotPaddle.stablePressed)  appendSymbol('.');
  if (prevDash && !dashPaddle.stablePressed) appendSymbol('-');
}

// ─────────────────────────────────────────────────────────────
//  INPUT: IAMBIC KEYER STATE MACHINE
// ─────────────────────────────────────────────────────────────
// Generates dot and dash elements from timing (DIT_MS) rather than from
// paddle release events. As long as a paddle is held the keyer keeps
// cycling; when both are released it returns to IK_IDLE and the normal
// letter-gap timer takes over.
//
// This is Mode A: the keyer does NOT add a trailing element after both
// paddles are released. See IAMBIC-MORSE.md for a discussion of why
// iambic keying is less useful than commonly believed.

void startIkElement(char symbol, unsigned long nowMs) {
  ikState      = (symbol == '.') ? IK_DOT : IK_DASH;
  ikStateStart = nowMs;
  ikLastSent   = symbol;
}

void updateIambicKeyer(unsigned long nowMs) {
  debouncePaddle(dotPaddle,  nowMs);
  debouncePaddle(dashPaddle, nowMs);

  bool dotHeld  = dotPaddle.stablePressed;
  bool dashHeld = dashPaddle.stablePressed;

  // Capture debounced press/release edges so we can tell which paddle was
  // pressed first during a squeeze.
  if (!ikPrevDotHeld && dotHeld) {
    ikDotPressedAt = nowMs;
  } else if (ikPrevDotHeld && !dotHeld) {
    ikDotPressedAt = 0;
  }

  if (!ikPrevDashHeld && dashHeld) {
    ikDashPressedAt = nowMs;
  } else if (ikPrevDashHeld && !dashHeld) {
    ikDashPressedAt = 0;
  }

  switch (ikState) {
    case IK_IDLE:
      // Choose the first element based on which paddle(s) are held.
      if      (dotHeld && !dashHeld)  startIkElement('.', nowMs);
      else if (dashHeld && !dotHeld)  startIkElement('-', nowMs);
      else if (dotHeld && dashHeld) {
        if (ikDotPressedAt > 0 && ikDashPressedAt > 0) {
          if (ikDotPressedAt < ikDashPressedAt) {
            startIkElement('.', nowMs);
          } else if (ikDashPressedAt < ikDotPressedAt) {
            startIkElement('-', nowMs);
          } else {
            // Debounce can collapse near-simultaneous presses to the same tick.
            // Use dot-first as a deterministic tie-break.
            startIkElement('.', nowMs);
          }
        } else {
          // Fallback if order timestamps are unavailable.
          startIkElement((ikLastSent == '-') ? '.' : '-', nowMs);
        }
      }
      break;

    case IK_DOT:
      if (nowMs - ikStateStart >= DIT_MS) {
        // Dot complete: commit it and start the inter-element gap.
        appendSymbol('.');
        ikState      = IK_GAP;
        ikStateStart = nowMs;
      }
      break;

    case IK_DASH:
      if (nowMs - ikStateStart >= 3 * DIT_MS) {
        // Dash complete: commit it and start the inter-element gap.
        appendSymbol('-');
        ikState      = IK_GAP;
        ikStateStart = nowMs;
      }
      break;

    case IK_GAP:
      // Wait one dit, then read paddles and decide what comes next.
      if (nowMs - ikStateStart >= DIT_MS) {
        if      (dotHeld && dashHeld)  startIkElement((ikLastSent == '.') ? '-' : '.', nowMs);
        else if (dotHeld)              startIkElement('.', nowMs);
        else if (dashHeld)             startIkElement('-', nowMs);
        else                           ikState = IK_IDLE;  // Both released.
      }
      break;
  }

  ikPrevDotHeld  = dotHeld;
  ikPrevDashHeld = dashHeld;
}

// ─────────────────────────────────────────────────────────────
//  DISPATCH: UPDATE INPUTS
// ─────────────────────────────────────────────────────────────
void updateInputs(unsigned long nowMs) {
  switch (inputMode) {
    case INPUT_STRAIGHT: updateStraightKey(nowMs);  break;
    case INPUT_PADDLE:   updatePaddleInputs(nowMs); break;
    case INPUT_IAMBIC:   updateIambicKeyer(nowMs);  break;
  }
}

// ─────────────────────────────────────────────────────────────
//  GPIO DEBUG MODE FUNCTIONS
// ─────────────────────────────────────────────────────────────
// Called once when 'g' is received. Snapshots watched pin levels so no spurious
// edges are reported at entry, then prints which pins are already HIGH.
void enterGpioDebug() {
  debugGpioMode = true;
  for (size_t i = 0; i < DEBUG_SCAN_COUNT; ++i) {
    debugPinState[i] = (uint8_t)digitalRead(DEBUG_SCAN_PINS[i]);
  }
  Serial.println();
  Serial.println(F("[GPIO DEBUG ON — send 'g' again to exit]"));
  Serial.println(F("  Watching: DOT/DASH pins only (G4/G5 by default)"));
  Serial.println(F("  Changes printed as: Gxx HIGH/LOW (LOW = pressed)"));
  Serial.print(F("  Currently LOW (pressed): "));
  bool any = false;
  for (size_t i = 0; i < DEBUG_SCAN_COUNT; ++i) {
    if (!debugPinState[i]) {
      Serial.print(F("G")); Serial.print(DEBUG_SCAN_PINS[i]); Serial.print(' ');
      any = true;
    }
  }
  if (!any) Serial.print(F("none"));
  Serial.println();
}

// Restores the Grove pins to the correct input mode for Morse use.
void exitGpioDebug() {
  debugGpioMode = false;
  setupInputPin(DOT_PIN);
  setupInputPin(DASH_PIN);
  Serial.println(F("[GPIO DEBUG OFF]"));
  markDisplayDirty();
}

// Called every loop() iteration while debugGpioMode is true.
// Reads each pin and prints a line for any level change.
void updateGpioDebug() {
  for (size_t i = 0; i < DEBUG_SCAN_COUNT; ++i) {
    uint8_t reading = (uint8_t)digitalRead(DEBUG_SCAN_PINS[i]);
    if (reading != debugPinState[i]) {
      Serial.print(F("  G"));
      Serial.print(DEBUG_SCAN_PINS[i]);
      Serial.println(reading ? F(" HIGH") : F(" LOW"));
      debugPinState[i] = reading;
    }
  }
}

// ─────────────────────────────────────────────────────────────
//  SERIAL COMMANDS
// ─────────────────────────────────────────────────────────────
void printHelp() {
  Serial.println();
  Serial.println(F("Commands:"));
  Serial.println(F("  h       show this help"));
  Serial.println(F("  d       decode mode (free keying)"));
  Serial.println(F("  p       practice mode (scored targets)"));
  Serial.println(F("  i       cycle input mode (STRAIGHT / PADDLE / IAMBIC)"));
  Serial.println(F("  r       reset session"));
  Serial.println(F("  w<n>    set WPM, e.g. 'w20'  (range 5-40)"));
  Serial.println(F("  g       toggle GPIO debug mode (G4/G5 level changes)"));
  Serial.println();
}

void handleSerialCommands() {
  while (Serial.available() > 0) {
    char cmd = (char)tolower(Serial.read());

    if (cmd == 'h') {
      printHelp();
    } else if (cmd == 'd') {
      setTrainerMode(TRAINER_DECODE);
    } else if (cmd == 'p') {
      setTrainerMode(TRAINER_PRACTICE);
    } else if (cmd == 'i') {
      cycleInputMode();
    } else if (cmd == 'r') {
      resetSession();
    } else if (cmd == 'w') {
      // Read subsequent digit characters as the WPM value.
      // We allow up to 3 digits (range 5-40) with a 50 ms inter-digit timeout.
      char buf[4]        = {0};
      size_t n           = 0;
      unsigned long stop = millis() + 50;
      while (n < 3 && millis() < stop) {
        if (Serial.available()) {
          char d = Serial.read();
          if (d >= '0' && d <= '9') { buf[n++] = d; stop = millis() + 50; }
          else break;
        }
      }
      if (n > 0) {
        updateTimingFromWpm((uint8_t)atoi(buf));
        Serial.print(F("[WPM="));
        Serial.print(currentWpm);
        Serial.print(F("  DIT="));
        Serial.print(DIT_MS);
        Serial.println(F("ms]"));
        markDisplayDirty();
      }
    } else if (cmd == 'g') {
      if (debugGpioMode) exitGpioDebug(); else enterGpioDebug();
    }
  }
}

// ─────────────────────────────────────────────────────────────
//  TOUCH UI
// ─────────────────────────────────────────────────────────────
void handleTouchUI(unsigned long nowMs) {
#if HAVE_M5UNIFIED
  int32_t x = -1, y = -1;
  bool down = M5.Display.getTouch(&x, &y);
  bool edge = (down && !touchWasDown);
  touchWasDown = down;

  if (!edge) return;
  if ((nowMs - lastTouchActionAt) < TOUCH_COOLDOWN_MS) return;

  int h    = M5.Display.height();
  int w    = M5.Display.width();
  int btnY = h - 16;
  int btnW = w / 3;

  if (y < btnY) return;

  lastTouchActionAt = nowMs;

  if (x < btnW) {
    // Left button: toggle between DECODE and PRACTICE.
    setTrainerMode(trainerMode == TRAINER_DECODE ? TRAINER_PRACTICE : TRAINER_DECODE);
  } else if (x < (btnW * 2)) {
    // Middle button: cycle input mode.
    cycleInputMode();
  } else {
    // Right button: reset the current session.
    resetSession();
  }
#else
  (void)nowMs;
#endif
}

// ─────────────────────────────────────────────────────────────
//  SETUP
// ─────────────────────────────────────────────────────────────
void setup() {
  Serial.begin(115200);
  while (!Serial) { ; }  // Wait for USB serial enumeration.

  // Use the ESP32-C6 hardware TRNG for seeding.
  // A0 is not declared on the Nesso N1 board variant, so analogRead(A0) would
  // fail to compile. esp_random() is the correct entropy source here.
  randomSeed(esp_random());

#if HAVE_M5UNIFIED
  M5.begin();
  // Rotate to landscape (240 × 135) if currently in portrait orientation.
  if (M5.Display.width() < M5.Display.height()) {
    M5.Display.setRotation(1);
  }
#endif

  setupInputPin(DOT_PIN);
  setupInputPin(DASH_PIN);

  // Snapshot real pin levels at startup so the debounce baseline is accurate.
  // Without this, a paddle held at power-on would appear as a spurious release.
  unsigned long now = millis();
  dotPaddle.lastReading   = dotPaddle.stablePressed   = (digitalRead(DOT_PIN)  == LOW);
  dotPaddle.lastTransition = now;
  dashPaddle.lastReading  = dashPaddle.stablePressed  = (digitalRead(DASH_PIN) == LOW);
  dashPaddle.lastTransition = now;
  ikPrevDotHeld   = dotPaddle.stablePressed;
  ikPrevDashHeld  = dashPaddle.stablePressed;
  ikDotPressedAt  = ikPrevDotHeld ? now : 0;
  ikDashPressedAt = ikPrevDashHeld ? now : 0;

  updateTimingFromWpm(WPM_DEFAULT);

  Serial.println();
  Serial.println(F("================================"));
  Serial.println(F("       MORSE TRAINER"));
  Serial.println(F("================================"));
  Serial.print(F("Input : ")); Serial.println(INPUT_MODE_NAMES[inputMode]);
  Serial.print(F("WPM   : ")); Serial.println(currentWpm);
  Serial.print(F("DIT   : ")); Serial.print(DIT_MS); Serial.println(F(" ms"));
  Serial.print(F("Pins  : DOT=G")); Serial.print(DOT_PIN);
  Serial.print(F("  DASH=G")); Serial.println(DASH_PIN);
  Serial.println(F("Logic : active-low (idle HIGH, pressed LOW)"));
#if HAVE_M5UNIFIED
  Serial.println(F("Display: enabled (M5Unified)"));
#else
  Serial.println(F("Display: disabled (M5Unified not found)"));
#endif
  Serial.println(F("================================"));
  printHelp();
  Serial.print(F("  "));  // Indent first symbol run.
  renderDisplay(true);
}

// ─────────────────────────────────────────────────────────────
//  LOOP
// ─────────────────────────────────────────────────────────────
// Intentionally short: read inputs, check timing boundaries, refresh display.
void loop() {
  unsigned long nowMs = millis();

#if HAVE_M5UNIFIED
  M5.update();
#endif

  handleSerialCommands();

  // In GPIO debug mode all Morse input and display updates are paused so the
  // Serial output isn't cluttered by mixed Morse/debug messages.
  if (debugGpioMode) {
    updateGpioDebug();
    return;
  }

  handleTouchUI(nowMs);
  updateInputs(nowMs);
  flushLetterIfNeeded(nowMs);

  // Skip LCD updates while a key is held (or immediately after symbol timing
  // activity) so key sampling stays as responsive as possible.
  bool anyKeyHeld = dotPaddle.stablePressed || dashPaddle.stablePressed;
  bool recentlyKeyed = (lastSymbolAt > 0) && ((nowMs - lastSymbolAt) < DISPLAY_KEYING_PAUSE_MS);
  if (!anyKeyHeld && !recentlyKeyed) {
    renderDisplay(false);
  }
}
