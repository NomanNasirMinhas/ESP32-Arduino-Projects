/*
 * Project 04 — LCD1602 Kinetic Lyric Animator ("Dracula" — Music-Synced Edition)
 * Board: Arduino Nano ESP32 (ABX00083, FQBN: arduino:esp32:nano_nora)
 *
 * Synced to: dracula_snippet.mp4 / dracula_snippet.mp3
 *   Cut from official video at t = 27.380s (duration = 22.500s, 120 BPM grid)
 *   Uses an absolute millis() timeline so there is ZERO cumulative timing drift!
 *
 * Verified Circuit Pins (matches 04_lcd_lyric_animator/circuit.md):
 *   LCD RS -> A0
 *   LCD E  -> A1
 *   LCD D4 -> A3  [A2 skipped - strapping pin]
 *   LCD D5 -> A4
 *   LCD D6 -> A5
 *   LCD D7 -> A6
 *   Optional Button -> D2 (INPUT_PULLUP)
 *   Onboard RGB LED -> LED_RED, LED_GREEN, LED_BLUE (active-LOW)
 *
 * Serial Sync Commands (115200 baud):
 *   "GO" -> Instantly locks t = 0ms to start in sync with dracula_snippet.mp4/.mp3
 */

#include <Arduino.h>
#include <LiquidCrystal.h>

// -------------------- Pin Definitions --------------------
constexpr uint8_t PIN_LCD_RS = A0;
constexpr uint8_t PIN_LCD_E  = A1;
constexpr uint8_t PIN_LCD_D4 = A3;
constexpr uint8_t PIN_LCD_D5 = A4;
constexpr uint8_t PIN_LCD_D6 = A5;
constexpr uint8_t PIN_LCD_D7 = A6;
constexpr uint8_t PIN_BTN    = D2;

LiquidCrystal lcd(PIN_LCD_RS, PIN_LCD_E, PIN_LCD_D4, PIN_LCD_D5, PIN_LCD_D6, PIN_LCD_D7);

// -------------------- CGRAM Slots (0..7) --------------------
constexpr uint8_t CH_EQ1    = 0;
constexpr uint8_t CH_EQ2    = 1;
constexpr uint8_t CH_EQ3    = 2;
constexpr uint8_t CH_BLOCK  = 3;
constexpr uint8_t CH_EMOJI1 = 4;
constexpr uint8_t CH_EMOJI2 = 5;
constexpr uint8_t CH_WING_L = 6;
constexpr uint8_t CH_WING_R = 7;

const uint8_t GLYPH_EQ1[8]   = {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x1F, 0x1F};
const uint8_t GLYPH_EQ2[8]   = {0x00, 0x00, 0x00, 0x00, 0x1F, 0x1F, 0x1F, 0x1F};
const uint8_t GLYPH_EQ3[8]   = {0x00, 0x00, 0x1F, 0x1F, 0x1F, 0x1F, 0x1F, 0x1F};
const uint8_t GLYPH_BLOCK[8] = {0x1F, 0x1F, 0x1F, 0x1F, 0x1F, 0x1F, 0x1F, 0x1F};
const uint8_t GLYPH_WINGL[8] = {0x02, 0x06, 0x0E, 0x1E, 0x0E, 0x06, 0x02, 0x00};
const uint8_t GLYPH_WINGR[8] = {0x08, 0x0C, 0x0E, 0x0F, 0x0E, 0x0C, 0x08, 0x00};

enum EmojiId : uint8_t {
  EM_NOTE = 0,
  EM_SPARKLE,
  EM_STAR,
  EM_MOON,
  EM_BOLT,
  EM_FANGS,
  EM_HEART,
  EM_BAT
};

const uint8_t EMOJI_BITMAPS[][8] = {
  // EM_NOTE
  {0x04, 0x06, 0x05, 0x04, 0x0C, 0x1C, 0x18, 0x00},
  // EM_SPARKLE
  {0x04, 0x04, 0x0E, 0x1F, 0x0E, 0x04, 0x04, 0x00},
  // EM_STAR
  {0x04, 0x0E, 0x1F, 0x0E, 0x0E, 0x15, 0x11, 0x00},
  // EM_MOON
  {0x06, 0x0C, 0x18, 0x18, 0x18, 0x0C, 0x06, 0x00},
  // EM_BOLT
  {0x02, 0x06, 0x0C, 0x1F, 0x06, 0x0C, 0x08, 0x00},
  // EM_FANGS
  {0x1F, 0x1F, 0x15, 0x11, 0x11, 0x00, 0x0E, 0x00},
  // EM_HEART
  {0x00, 0x0A, 0x1F, 0x1F, 0x1F, 0x0E, 0x04, 0x00},
  // EM_BAT (flying bat silhouette)
  {0x00, 0x11, 0x1B, 0x1F, 0x0E, 0x04, 0x00, 0x00}
};

// -------------------- Visual Modes per Cue --------------------
enum CueMode : uint8_t {
  MODE_MATRIX = 0,     // Matrix rain intro / glitch bridge
  MODE_POP,            // Instant punchy beat-locked word + live bottom EQ
  MODE_POP_WINGS,      // Word framed with glowing chevron wings + live EQ
  MODE_GLITCH_BUILD,   // Progressive word build / glitch reveal (e.g., BIZ -> BIZAR -> BIZARRE)
  MODE_CURTAIN,        // Fast center-out block curtain reveal
  MODE_DROP_STROBE,    // High-energy beat drop (BLUE, STAR, DRACULA) + RGB strobe + full EQ
  MODE_LIGHTNING,      // Dark flash with lightning bolts before "Daylight"
  MODE_BATS            // Flying bats across screen after "DRACULA"
};

struct SyncedCue {
  uint16_t startMs;    // Exact absolute millisecond from t=0 of dracula_snippet!
  const char* text;    // Row 0 kinetic lyric (max 14 chars so emojis fit on sides)
  CueMode mode;
  EmojiId emL;
  EmojiId emR;
  uint8_t r, g, b;     // Onboard RGB LED color
  uint8_t eqLevel;     // 0=off, 1=smooth wave, 2=heavy beat spectrum
};

// Exact 120-BPM millisecond timeline locked to dracula_snippet.mp4 / .mp3 (22.500s)
constexpr uint32_t SONG_DURATION_MS = 22500;

const SyncedCue TIMELINE[] = {
  // 0.00s - 1.70s: Matrix rain intro (matches video 00:00 - 00:01.7)
  {    0, "",            MODE_MATRIX,       EM_SPARKLE, EM_NOTE,      0, 180,  90, 0},

  // "The morning light is turning BLUE"
  { 1700, "The",         MODE_POP_WINGS,    EM_MOON,    EM_SPARKLE,  30,  90, 200, 1},
  { 1950, "morning",     MODE_POP,          EM_MOON,    EM_SPARKLE,  40, 120, 220, 1},
  { 2200, "light",       MODE_POP_WINGS,    EM_SPARKLE, EM_STAR,    160, 220, 255, 2},
  { 2450, "is",          MODE_POP,          EM_NOTE,    EM_SPARKLE,  30, 130, 255, 1},
  { 2700, "turning",     MODE_POP_WINGS,    EM_SPARKLE, EM_BOLT,     15,  90, 255, 1},
  { 3200, "B L U E",     MODE_DROP_STROBE,  EM_SPARKLE, EM_BOLT,      0,  60, 255, 2},

  // "the feeling is BIZARRE"
  { 3700, "the",         MODE_POP,          EM_STAR,    EM_NOTE,    120,  20, 220, 1},
  { 3950, "feeling",     MODE_POP_WINGS,    EM_NOTE,    EM_SPARKLE, 150,   0, 240, 1},
  { 4200, "is",          MODE_POP,          EM_SPARKLE, EM_BOLT,    170,   0, 255, 2},
  { 4700, "BIZARRE",     MODE_GLITCH_BUILD, EM_BOLT,    EM_SPARKLE, 200,   0, 255, 2},
  { 5450, "",            MODE_MATRIX,       EM_SPARKLE, EM_BOLT,     90,   0, 180, 0},

  // "The night is almost over"
  { 5700, "The",         MODE_POP_WINGS,    EM_MOON,    EM_STAR,     40,  30, 170, 1},
  { 5950, "night",       MODE_POP,          EM_MOON,    EM_STAR,     30,  20, 190, 1},
  { 6200, "is",          MODE_POP_WINGS,    EM_STAR,    EM_MOON,     20,  80, 210, 2},
  { 6450, "almost",      MODE_POP,          EM_MOON,    EM_SPARKLE,  20, 120, 220, 2},
  { 6700, "over",        MODE_POP_WINGS,    EM_MOON,    EM_STAR,     10, 150, 230, 2},

  // "I still don't know where you ARE"
  { 7450, "I",           MODE_POP,          EM_SPARKLE, EM_NOTE,     20, 180, 220, 1},
  { 7700, "still",       MODE_POP_WINGS,    EM_NOTE,    EM_SPARKLE,  20, 200, 230, 1},
  { 8200, "don't",       MODE_POP,          EM_BOLT,    EM_NOTE,     10, 190, 240, 1},
  { 8450, "know",        MODE_POP_WINGS,    EM_NOTE,    EM_BOLT,      0, 210, 255, 1},
  { 8700, "where",       MODE_POP,          EM_SPARKLE, EM_STAR,      0, 230, 255, 2},
  { 8950, "you",         MODE_POP_WINGS,    EM_STAR,    EM_SPARKLE,  30, 240, 255, 2},
  { 9200, "A R E",       MODE_CURTAIN,      EM_STAR,    EM_BOLT,      0, 255, 255, 2},
  { 9750, "",            MODE_LIGHTNING,    EM_BOLT,    EM_SPARKLE, 120, 180, 255, 0},

  // "The shadows, yeah they keep me pretty like a movie STAR"
  { 9950, "The",         MODE_POP,          EM_MOON,    EM_FANGS,   100,   0, 180, 1},
  {10200, "shadows",     MODE_GLITCH_BUILD, EM_FANGS,   EM_MOON,    120,   0, 210, 1},
  {10700, "yeah",        MODE_POP_WINGS,    EM_NOTE,    EM_SPARKLE, 150,  20, 220, 1},
  {10950, "they",        MODE_POP,          EM_SPARKLE, EM_NOTE,    170,  40, 230, 1},
  {11200, "keep",        MODE_POP_WINGS,    EM_STAR,    EM_SPARKLE, 190,  70, 220, 1},
  {11450, "me",          MODE_POP,          EM_SPARKLE, EM_STAR,    210, 100, 200, 1},
  {11700, "pretty",      MODE_POP_WINGS,    EM_SPARKLE, EM_HEART,   230, 120, 180, 2},
  {12200, "like",        MODE_POP,          EM_STAR,    EM_SPARKLE, 240, 160,  80, 1},
  {12450, "a",           MODE_POP,          EM_SPARKLE, EM_STAR,    250, 180,  60, 1},
  {12700, "movie",       MODE_POP_WINGS,    EM_STAR,    EM_SPARKLE, 255, 200,  50, 2},
  {12950, "S T A R",     MODE_DROP_STROBE,  EM_STAR,    EM_SPARKLE, 255, 230, 140, 2},

  // Lightning crack pause -> "Daylight makes me feel like DRACULA"
  {13750, "",            MODE_LIGHTNING,    EM_BOLT,    EM_STAR,    255, 255, 255, 0},
  {14200, "Daylight",    MODE_GLITCH_BUILD, EM_SPARKLE, EM_BOLT,    255, 160,  30, 1},
  {14700, "makes",       MODE_POP,          EM_NOTE,    EM_SPARKLE, 255, 100,  30, 1},
  {14950, "me",          MODE_POP_WINGS,    EM_SPARKLE, EM_NOTE,    255,  60,  40, 1},
  {15200, "feel",        MODE_POP,          EM_FANGS,   EM_BOLT,    255,  25,  40, 2},
  {15450, "like",        MODE_POP_WINGS,    EM_BOLT,    EM_FANGS,   255,   0,  30, 2},
  {15700, "DRACULA",     MODE_DROP_STROBE,  EM_FANGS,   EM_BAT,     255,   0,  20, 2},

  // Flying bats transition -> "In the end I hope it's you and me"
  {18700, "",            MODE_BATS,         EM_BAT,     EM_MOON,    180,   0,  80, 0},
  {19300, "in the end",  MODE_POP_WINGS,    EM_HEART,   EM_NOTE,    220,  20, 140, 1},
  {20100, "I hope it's", MODE_POP,          EM_NOTE,    EM_HEART,   240,  30, 160, 1},
  {20900, "YOU & ME",    MODE_CURTAIN,      EM_HEART,   EM_SPARKLE, 255,  50, 190, 2}
};

constexpr size_t NUM_CUES = sizeof(TIMELINE) / sizeof(TIMELINE[0]);

// -------------------- Runtime State --------------------
uint32_t songStartMs = 0;
int currentCueIdx = -1;
uint32_t lastFrameMs = 0;
uint16_t animTick = 0;
String serialCmd = "";

// -------------------- Helpers --------------------
void setRgb(uint8_t r, uint8_t g, uint8_t b) {
  analogWrite(LED_RED,   255 - r);
  analogWrite(LED_GREEN, 255 - g);
  analogWrite(LED_BLUE,  255 - b);
}

void loadBaseGlyphs() {
  lcd.createChar(CH_EQ1,    const_cast<uint8_t*>(GLYPH_EQ1));
  lcd.createChar(CH_EQ2,    const_cast<uint8_t*>(GLYPH_EQ2));
  lcd.createChar(CH_EQ3,    const_cast<uint8_t*>(GLYPH_EQ3));
  lcd.createChar(CH_BLOCK,  const_cast<uint8_t*>(GLYPH_BLOCK));
  lcd.createChar(CH_WING_L, const_cast<uint8_t*>(GLYPH_WINGL));
  lcd.createChar(CH_WING_R, const_cast<uint8_t*>(GLYPH_WINGR));
}

void setSceneEmojis(EmojiId leftEm, EmojiId rightEm) {
  lcd.createChar(CH_EMOJI1, const_cast<uint8_t*>(EMOJI_BITMAPS[leftEm]));
  lcd.createChar(CH_EMOJI2, const_cast<uint8_t*>(EMOJI_BITMAPS[rightEm]));
}

String centerPad14(const char* text) {
  String s(text);
  if (s.length() >= 14) return s.substring(0, 14);
  int leftPad = (14 - s.length()) / 2;
  String out = "";
  for (int i = 0; i < leftPad; i++) out += ' ';
  out += s;
  while (out.length() < 14) out += ' ';
  return out;
}

void drawTopRow(const char* text, bool wings) {
  String mid = centerPad14(text);
  lcd.setCursor(0, 0);
  lcd.write(wings ? CH_WING_L : CH_EMOJI1);
  lcd.print(mid);
  lcd.write(wings ? CH_WING_R : CH_EMOJI2);
}

void drawEqualizerRow(uint8_t energy, uint16_t tick) {
  lcd.setCursor(0, 1);
  if (energy == 0) {
    lcd.print("                ");
    return;
  }
  for (uint8_t c = 0; c < 16; c++) {
    if (c == 0) {
      lcd.write(CH_EMOJI1);
    } else if (c == 15) {
      lcd.write(CH_EMOJI2);
    } else {
      uint8_t dist = (c < 8) ? (7 - c) : (c - 8);
      uint8_t wave = (uint8_t)((sin((tick * 0.45f) + dist * 0.75f) + 1.0f) * 2.0f);
      uint8_t h = (wave + random(0, energy + 1)) % 5;
      if (energy == 1 && h > 3) h = 3;
      if (h == 0)      lcd.print(' ');
      else if (h == 1) lcd.write(CH_EQ1);
      else if (h == 2) lcd.write(CH_EQ2);
      else if (h == 3) lcd.write(CH_EQ3);
      else             lcd.write(CH_BLOCK);
    }
  }
}

void drawMatrixFrame(uint16_t tick) {
  const char chars[] = "01#$%@*+/:;<>";
  const uint8_t n = sizeof(chars) - 1;
  for (uint8_t r = 0; r < 2; r++) {
    lcd.setCursor(0, r);
    for (uint8_t c = 0; c < 16; c++) {
      uint8_t v = random(0, 10);
      if (v < 2)       lcd.write(CH_EQ1 + random(0, 4));
      else if (v < 5)  lcd.print(chars[random(0, n)]);
      else if (v == 5) lcd.write(CH_EMOJI1);
      else             lcd.print(' ');
    }
  }
  setRgb(0, (tick * 25) % 200, 90);
}

void drawLightningFrame(uint32_t cueElapsed, uint8_t r, uint8_t g, uint8_t b) {
  bool flash = ((cueElapsed / 55) % 2) == 0;
  lcd.setCursor(0, 0);
  if (flash) {
    lcd.print("    ");
    lcd.write(CH_EMOJI1);
    lcd.print("  ");
    lcd.write(CH_EMOJI1);
    lcd.print("  ");
    lcd.write(CH_EMOJI1);
    lcd.print("    ");
    lcd.setCursor(0, 1);
    lcd.print("   ");
    lcd.write(CH_EMOJI2);
    lcd.print("   ");
    lcd.write(CH_EMOJI1);
    lcd.print("   ");
    lcd.write(CH_EMOJI2);
    lcd.print("    ");
    setRgb(r, g, b);
  } else {
    lcd.print("                ");
    lcd.setCursor(0, 1);
    lcd.print("                ");
    setRgb(0, 0, 0);
  }
}

void drawBatsFrame(uint16_t tick) {
  lcd.setCursor(0, 0);
  for (uint8_t c = 0; c < 16; c++) {
    bool bat = ((c + tick) % 4 == 0);
    if (bat) lcd.write(CH_EMOJI1);
    else     lcd.print(' ');
  }
  lcd.setCursor(0, 1);
  for (uint8_t c = 0; c < 16; c++) {
    bool bat = ((c + tick + 2) % 5 == 0);
    if (bat) lcd.write(CH_EMOJI1);
    else     lcd.print(' ');
  }
}

// -------------------- Start / Reset Sync --------------------
void startSyncedShow() {
  songStartMs = millis();
  currentCueIdx = -1;
  lastFrameMs = 0;
  animTick = 0;
  lcd.clear();
  Serial.println("SYNC_STARTED");
}

void pollSerialAndButton() {
  while (Serial.available()) {
    char c = (char)Serial.read();
    if (c == '\n' || c == '\r') {
      serialCmd.trim();
      serialCmd.toUpperCase();
      if (serialCmd == "GO" || serialCmd == "START" || serialCmd == "SYNC") {
        startSyncedShow();
      }
      serialCmd = "";
    } else if (serialCmd.length() < 32) {
      serialCmd += c;
    }
  }

  // Optional button press on D2 restarts synced show immediately
  if (digitalRead(PIN_BTN) == LOW) {
    delay(25);
    if (digitalRead(PIN_BTN) == LOW) {
      startSyncedShow();
      while (digitalRead(PIN_BTN) == LOW) delay(10);
    }
  }
}

// -------------------- Render Active Cue (Non-Blocking, Drift-Free!) --------------------
void enterCue(const SyncedCue& cue) {
  setSceneEmojis(cue.emL, cue.emR);
  setRgb(cue.r, cue.g, cue.b);

  switch (cue.mode) {
    case MODE_POP:
      drawTopRow(cue.text, false);
      drawEqualizerRow(cue.eqLevel, animTick);
      break;
    case MODE_POP_WINGS:
      drawTopRow(cue.text, true);
      drawEqualizerRow(cue.eqLevel, animTick);
      break;
    case MODE_DROP_STROBE:
      // Immediate bright white hit on exact beat millisecond!
      setRgb(255, 255, 255);
      lcd.setCursor(0, 0);
      for (uint8_t i = 0; i < 16; i++) lcd.write(CH_BLOCK);
      drawEqualizerRow(2, animTick);
      break;
    case MODE_CURTAIN:
      lcd.setCursor(0, 0);
      for (uint8_t i = 0; i < 16; i++) lcd.write(CH_BLOCK);
      drawEqualizerRow(cue.eqLevel, animTick);
      break;
    case MODE_GLITCH_BUILD:
      drawEqualizerRow(cue.eqLevel, animTick);
      break;
    default:
      break;
  }
}

void updateCueFrame(const SyncedCue& cue, uint32_t cueElapsed, uint32_t cueDur) {
  animTick++;
  switch (cue.mode) {
    case MODE_MATRIX:
      drawMatrixFrame(animTick);
      break;

    case MODE_LIGHTNING:
      drawLightningFrame(cueElapsed, cue.r, cue.g, cue.b);
      break;

    case MODE_BATS:
      drawBatsFrame(animTick);
      break;

    case MODE_POP:
    case MODE_POP_WINGS:
      drawEqualizerRow(cue.eqLevel, animTick);
      break;

    case MODE_GLITCH_BUILD: {
      // Locks letters left-to-right during first 55% of cue duration
      String mid = centerPad14(cue.text);
      uint32_t lockWindow = min((uint32_t)380, (cueDur * 55) / 100);
      int revealed = (cueElapsed >= lockWindow) ? 14 : (int)((cueElapsed * 14) / max((uint32_t)1, lockWindow));
      const char noise[] = "!@#%*&<>01";
      lcd.setCursor(0, 0);
      lcd.write(CH_EMOJI1);
      for (int i = 0; i < 14; i++) {
        if (i < revealed || mid[i] == ' ') lcd.print(mid[i]);
        else lcd.print(noise[random(0, 10)]);
      }
      lcd.write(CH_EMOJI2);
      drawEqualizerRow(cue.eqLevel, animTick);
      break;
    }

    case MODE_CURTAIN: {
      // Fast center-out block reveal over first 200ms
      String mid = centerPad14(cue.text);
      int span = (cueElapsed >= 200) ? 7 : (int)((cueElapsed * 7) / 200);
      lcd.setCursor(0, 0);
      lcd.write(span >= 7 ? CH_EMOJI1 : CH_BLOCK);
      for (int i = 0; i < 14; i++) {
        int dist = abs(i - 6);
        if (dist <= span) lcd.print(mid[i]);
        else              lcd.write(CH_BLOCK);
      }
      lcd.write(span >= 7 ? CH_EMOJI2 : CH_BLOCK);
      drawEqualizerRow(cue.eqLevel, animTick);
      break;
    }

    case MODE_DROP_STROBE: {
      // Crisp double-hit flash in first 120ms, then strobing borders + pulsing RGB & EQ
      if (cueElapsed < 50) {
        setRgb(255, 255, 255);
      } else {
        bool alt = ((cueElapsed / 125) % 2) == 0; // synced to 120 BPM eighth-notes!
        drawTopRow(cue.text, alt);
        drawEqualizerRow(2, animTick);
        if (alt) setRgb(cue.r, cue.g, cue.b);
        else     setRgb(cue.r / 4, cue.g / 4, cue.b / 4);
      }
      break;
    }
  }
}

// -------------------- Arduino Setup & Loop --------------------
void setup() {
  Serial.begin(115200);
  pinMode(PIN_BTN, INPUT_PULLUP);
  pinMode(LED_RED, OUTPUT);
  pinMode(LED_GREEN, OUTPUT);
  pinMode(LED_BLUE, OUTPUT);
  setRgb(0, 0, 0);

  randomSeed(analogRead(A7) ^ micros());

  lcd.begin(16, 2);
  loadBaseGlyphs();

  startSyncedShow();
}

void loop() {
  pollSerialAndButton();

  uint32_t elapsed = millis() - songStartMs;
  if (elapsed >= SONG_DURATION_MS) {
    startSyncedShow();
    elapsed = 0;
  }

  // Find which cue should be active at this exact millisecond
  int targetIdx = 0;
  for (int i = (int)NUM_CUES - 1; i >= 0; i--) {
    if (elapsed >= TIMELINE[i].startMs) {
      targetIdx = i;
      break;
    }
  }

  uint32_t cueEndMs = (targetIdx + 1 < (int)NUM_CUES) ? TIMELINE[targetIdx + 1].startMs : SONG_DURATION_MS;
  uint32_t cueDur   = cueEndMs - TIMELINE[targetIdx].startMs;
  uint32_t cueElap  = elapsed - TIMELINE[targetIdx].startMs;

  if (targetIdx != currentCueIdx) {
    currentCueIdx = targetIdx;
    enterCue(TIMELINE[currentCueIdx]);
    lastFrameMs = millis();
  } else if (millis() - lastFrameMs >= 45) {
    lastFrameMs = millis();
    updateCueFrame(TIMELINE[currentCueIdx], cueElap, cueDur);
  }
}
