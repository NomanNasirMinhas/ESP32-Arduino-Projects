/*
 * Project 06 — Playable Chrome Dino Jump Game on LCD1602
 * Board: Arduino Nano ESP32 (ABX00083, FQBN: arduino:esp32:nano_nora)
 *
 * Verified Circuit Pins (matches 06_lcd_dino_game/circuit.md):
 *   LCD1602 (Direct 4-bit Write-Only, RW=GND):
 *     RS -> A0, E -> A1, D4 -> A3, D5 -> A4, D6 -> A5, D7 -> A6
 *   XY Joystick (KY-023 — Powered from Nano 3.3V Pin ONLY!):
 *     VRx -> D2 (ADC1_CH4)
 *     VRy -> D3 (ADC1_CH5)
 *     SW  -> D4 (INPUT_PULLUP)
 *   KY-006 Passive Buzzer:
 *     S   -> D5 (via 100Ω series resistor!)
 *   Onboard RGB LED:
 *     LED_RED, LED_GREEN, LED_BLUE (active-LOW)
 *
 * Controls:
 *   - Push Joystick UP (or Click SW): Jump over cacti / Start / Restart
 *   - Push Joystick DOWN: Duck under flying birds (or fast-drop mid-air!)
 */

#include <Arduino.h>
#include <LiquidCrystal.h>

struct ToneNote {
  uint16_t freq;
  uint16_t durMs;
};

struct JoyInput {
  bool up;
  bool down;
  bool click;
};

// -------------------- Pin Definitions --------------------
constexpr uint8_t PIN_LCD_RS = A0;
constexpr uint8_t PIN_LCD_E  = A1;
constexpr uint8_t PIN_LCD_D4 = A3;
constexpr uint8_t PIN_LCD_D5 = A4;
constexpr uint8_t PIN_LCD_D6 = A5;
constexpr uint8_t PIN_LCD_D7 = A6;

constexpr uint8_t PIN_JOY_X  = D2;  // ADC1_CH4
constexpr uint8_t PIN_JOY_Y  = D3;  // ADC1_CH5
constexpr uint8_t PIN_JOY_SW = D4;  // Active-LOW push button
constexpr uint8_t PIN_BUZZER = D5;  // Passive buzzer via 100Ω

LiquidCrystal lcd(PIN_LCD_RS, PIN_LCD_E, PIN_LCD_D4, PIN_LCD_D5, PIN_LCD_D6, PIN_LCD_D7);

// -------------------- Custom 5x8 Pixel Sprites (CGRAM 0..7) --------------------
constexpr uint8_t SP_DINO_1   = 0;  // T-Rex running frame 1
constexpr uint8_t SP_DINO_2   = 1;  // T-Rex running frame 2
constexpr uint8_t SP_DINO_DCK = 2;  // T-Rex ducking/crouching
constexpr uint8_t SP_DINO_DED = 3;  // T-Rex shocked on Game Over
constexpr uint8_t SP_CACTUS_1 = 4;  // Single cactus
constexpr uint8_t SP_CACTUS_2 = 5;  // Twin cactus
constexpr uint8_t SP_BIRD_UP  = 6;  // Pterodactyl wings UP
constexpr uint8_t SP_BIRD_DN  = 7;  // Pterodactyl wings DOWN

uint8_t GLYPH_DINO_1[8] = {
  0b00111,
  0b00101,
  0b00111,
  0b10110,
  0b11111,
  0b01110,
  0b01000,
  0b01100
};

uint8_t GLYPH_DINO_2[8] = {
  0b00111,
  0b00101,
  0b00111,
  0b10110,
  0b11111,
  0b01110,
  0b00010,
  0b00011
};

uint8_t GLYPH_DINO_DUCK[8] = {
  0b00000,
  0b00000,
  0b00000,
  0b10111,
  0b11101,
  0b11111,
  0b01010,
  0b01010
};

uint8_t GLYPH_DINO_DEAD[8] = {
  0b00111,
  0b00101,
  0b00111,
  0b10100,
  0b11111,
  0b01110,
  0b01010,
  0b01010
};

uint8_t GLYPH_CACTUS_1[8] = {
  0b00100,
  0b00101,
  0b10101,
  0b10111,
  0b11100,
  0b00100,
  0b00100,
  0b01110
};

uint8_t GLYPH_CACTUS_2[8] = {
  0b01001,
  0b01001,
  0b11011,
  0b01111,
  0b01001,
  0b01001,
  0b01001,
  0b11111
};

uint8_t GLYPH_BIRD_UP[8] = {
  0b00100,
  0b01100,
  0b11110,
  0b00111,
  0b00010,
  0b00000,
  0b00000,
  0b00000
};

uint8_t GLYPH_BIRD_DN[8] = {
  0b00000,
  0b00000,
  0b11110,
  0b00111,
  0b01110,
  0b00100,
  0b00000,
  0b00000
};

// -------------------- Game State & Constants --------------------
constexpr uint8_t DINO_COL = 2;
constexpr uint8_t COLS = 16;

enum ObstacleType : uint8_t {
  OBS_NONE = 0,
  OBS_CACTUS_SINGLE,
  OBS_CACTUS_TWIN,
  OBS_BIRD_HIGH,   // Flies on Row 0 (stay down / duck!)
  OBS_BIRD_LOW     // Swoops on Row 1 (duck OR jump!)
};

enum GameState : uint8_t {
  STATE_TITLE = 0,
  STATE_PLAYING,
  STATE_GAMEOVER
};

GameState gameState = STATE_TITLE;
ObstacleType track[COLS];

int joyCenterX = 2048;
int joyCenterY = 2048;
constexpr int JOY_DEADZONE = 750;

bool dinoInAir = false;
uint8_t airTicksLeft = 0;
bool dinoDucking = false;
bool jumpQueued = false;
bool animFrame = false;

uint32_t score = 0;
uint32_t highScore = 0;
uint8_t cooldownCols = 0;
uint32_t lastTickMs = 0;
uint32_t lastTitleAnimMs = 0;
uint32_t flashUntilMs = 0;

// Non-blocking sound queue (tiny 4-step tone engine so audio never freezes gameplay!)
ToneNote sfxQueue[4];
uint8_t sfxCount = 0;
uint8_t sfxIndex = 0;
uint32_t sfxNoteEndMs = 0;

// -------------------- Onboard RGB Helper (Active-LOW) --------------------
void setRgb(uint8_t r, uint8_t g, uint8_t b) {
  analogWrite(LED_RED,   255 - r);
  analogWrite(LED_GREEN, 255 - g);
  analogWrite(LED_BLUE,  255 - b);
}

void flashRgb(uint8_t r, uint8_t g, uint8_t b, uint16_t ms) {
  setRgb(r, g, b);
  flashUntilMs = millis() + ms;
}

// -------------------- Non-Blocking Retro 8-Bit SFX --------------------
void playSfx(const ToneNote* notes, uint8_t count) {
  sfxCount = min(count, (uint8_t)4);
  for (uint8_t i = 0; i < sfxCount; i++) sfxQueue[i] = notes[i];
  sfxIndex = 0;
  sfxNoteEndMs = 0;
}

void updateSfx() {
  if (sfxIndex >= sfxCount) return;
  uint32_t now = millis();
  if (sfxNoteEndMs == 0 || now >= sfxNoteEndMs) {
    if (sfxNoteEndMs != 0) sfxIndex++;
    if (sfxIndex >= sfxCount) {
      noTone(PIN_BUZZER);
      sfxCount = 0;
      return;
    }
    ToneNote n = sfxQueue[sfxIndex];
    if (n.freq > 0) tone(PIN_BUZZER, n.freq);
    else            noTone(PIN_BUZZER);
    sfxNoteEndMs = now + n.durMs;
  }
}

void sfxJump() {
  const ToneNote seq[] = {{587, 35}, {880, 55}};
  playSfx(seq, 2);
}

void sfxMilestone() {
  const ToneNote seq[] = {{988, 60}, {1319, 130}};
  playSfx(seq, 2);
}

void sfxDuckBonus() {
  const ToneNote seq[] = {{1175, 40}, {1568, 50}};
  playSfx(seq, 2);
}

void sfxGameOver() {
  const ToneNote seq[] = {{392, 110}, {294, 110}, {196, 260}};
  playSfx(seq, 3);
}

void sfxStart() {
  const ToneNote seq[] = {{523, 55}, {659, 55}, {784, 90}};
  playSfx(seq, 3);
}

// -------------------- Joystick Input --------------------
void calibrateJoystick() {
  long sumX = 0, sumY = 0;
  for (int i = 0; i < 16; i++) {
    sumX += analogRead(PIN_JOY_X);
    sumY += analogRead(PIN_JOY_Y);
    delay(5);
  }
  joyCenterX = (int)(sumX / 16);
  joyCenterY = (int)(sumY / 16);
  Serial.printf("Joystick calibrated: centerX=%d centerY=%d\n", joyCenterX, joyCenterY);
}

JoyInput readJoystick() {
  int dx = analogRead(PIN_JOY_X) - joyCenterX;
  int dy = analogRead(PIN_JOY_Y) - joyCenterY;
  bool sw = (digitalRead(PIN_JOY_SW) == LOW);

  // Supports standard orientation (Y-axis Up/Down) AND click-to-jump
  // Up = dy < -DEADZONE (or dx < -DEADZONE if joystick rotated)
  // Down = dy > +DEADZONE
  bool isUp   = (dy < -JOY_DEADZONE) || (abs(dy) < JOY_DEADZONE && dx < -JOY_DEADZONE);
  bool isDown = (dy >  JOY_DEADZONE);

  return {isUp, isDown, sw};
}

// -------------------- Game Lifecycle --------------------
void loadSprites() {
  lcd.createChar(SP_DINO_1,   GLYPH_DINO_1);
  lcd.createChar(SP_DINO_2,   GLYPH_DINO_2);
  lcd.createChar(SP_DINO_DCK, GLYPH_DINO_DUCK);
  lcd.createChar(SP_DINO_DED, GLYPH_DINO_DEAD);
  lcd.createChar(SP_CACTUS_1, GLYPH_CACTUS_1);
  lcd.createChar(SP_CACTUS_2, GLYPH_CACTUS_2);
  lcd.createChar(SP_BIRD_UP,  GLYPH_BIRD_UP);
  lcd.createChar(SP_BIRD_DN,  GLYPH_BIRD_DN);
}

void showTitleScreen() {
  gameState = STATE_TITLE;
  lcd.clear();
  lcd.setCursor(0, 0);
  lcd.print("  CHROME  DINO  ");
  lcd.setCursor(0, 1);
  lcd.print("  UP / CLICK -> ");
  setRgb(0, 120, 220);
}

void startNewGame() {
  for (uint8_t i = 0; i < COLS; i++) track[i] = OBS_NONE;
  dinoInAir = false;
  airTicksLeft = 0;
  dinoDucking = false;
  jumpQueued = false;
  score = 0;
  cooldownCols = 6;
  gameState = STATE_PLAYING;
  lastTickMs = millis();
  lcd.clear();
  sfxStart();
  flashRgb(0, 220, 80, 200);
}

void triggerGameOver() {
  gameState = STATE_GAMEOVER;
  if (score > highScore) highScore = score;
  sfxGameOver();
  setRgb(255, 0, 20);

  // Show shocked Dino at current position briefly, then Game Over banner
  lcd.setCursor(DINO_COL, dinoInAir ? 0 : 1);
  lcd.write(SP_DINO_DED);
  delay(220);

  lcd.clear();
  lcd.setCursor(0, 0);
  lcd.print(" GAME OVER!  ");
  lcd.write(SP_DINO_DED);
  lcd.setCursor(0, 1);
  char buf[17];
  snprintf(buf, sizeof(buf), "SC:%04lu HI:%04lu", (unsigned long)score, (unsigned long)highScore);
  lcd.print(buf);
}

// -------------------- Speed Curve --------------------
uint16_t currentTickIntervalMs() {
  // Smoothly speeds up from 210ms down to 85ms as score climbs
  uint32_t reduction = (score / 10) * 4;
  if (reduction > 125) reduction = 125;
  return (uint16_t)(210 - reduction);
}

// -------------------- Render Frame --------------------
void renderGame() {
  char scoreBuf[6];
  snprintf(scoreBuf, sizeof(scoreBuf), "%04lu", (unsigned long)(score % 10000));

  // Row 0 (Sky + Jumping Dino + High Birds + Score in cols 12..15)
  lcd.setCursor(0, 0);
  for (uint8_t c = 0; c < COLS; c++) {
    if (c >= 12) {
      lcd.print(scoreBuf[c - 12]);
    } else if (c == DINO_COL && dinoInAir) {
      lcd.write(SP_DINO_1);
    } else if (track[c] == OBS_BIRD_HIGH) {
      lcd.write(animFrame ? SP_BIRD_UP : SP_BIRD_DN);
    } else {
      lcd.print(' ');
    }
  }

  // Row 1 (Ground + Running/Ducking Dino + Cacti + Low Swooping Birds)
  lcd.setCursor(0, 1);
  for (uint8_t c = 0; c < COLS; c++) {
    if (c == DINO_COL && !dinoInAir) {
      if (dinoDucking) {
        lcd.write(SP_DINO_DCK);
      } else {
        lcd.write(animFrame ? SP_DINO_1 : SP_DINO_2);
      }
    } else if (track[c] == OBS_CACTUS_SINGLE) {
      lcd.write(SP_CACTUS_1);
    } else if (track[c] == OBS_CACTUS_TWIN) {
      lcd.write(SP_CACTUS_2);
    } else if (track[c] == OBS_BIRD_LOW) {
      lcd.write(animFrame ? SP_BIRD_UP : SP_BIRD_DN);
    } else {
      lcd.print('_');
    }
  }
}

// -------------------- Physics & Obstacle Step --------------------
void stepGame(const JoyInput& joy) {
  animFrame = !animFrame;

  // Handle mid-air physics & fast-drop
  if (dinoInAir) {
    if (joy.down) {
      // Fast-drop slam!
      dinoInAir = false;
      airTicksLeft = 0;
      dinoDucking = true;
    } else if (airTicksLeft > 0) {
      airTicksLeft--;
      if (airTicksLeft == 0) dinoInAir = false;
    }
  }

  // Handle jump trigger from ground (queued input makes jumping super responsive!)
  if (!dinoInAir && (jumpQueued || joy.up || joy.click)) {
    dinoInAir = true;
    airTicksLeft = 3; // Clears single & twin cacti comfortably
    dinoDucking = false;
    jumpQueued = false;
    sfxJump();
    flashRgb(0, 220, 255, 160);
  } else if (!dinoInAir) {
    dinoDucking = joy.down;
  }

  // Scroll world left by 1 column
  for (uint8_t c = 0; c < COLS - 1; c++) {
    track[c] = track[c + 1];
  }

  // Spawn next obstacle on rightmost column (col 15) with fair spacing
  if (cooldownCols > 0) {
    track[COLS - 1] = OBS_NONE;
    cooldownCols--;
  } else {
    uint8_t roll = random(0, 100);
    if (roll < 38) {
      track[COLS - 1] = OBS_CACTUS_SINGLE;
      cooldownCols = random(4, 7);
    } else if (roll < 62 && score >= 15) {
      track[COLS - 1] = OBS_CACTUS_TWIN;
      cooldownCols = random(5, 8);
    } else if (roll < 80 && score >= 25) {
      track[COLS - 1] = OBS_BIRD_LOW;   // Swoops on Row 1 -> Duck or Jump!
      cooldownCols = random(5, 8);
    } else if (roll < 92 && score >= 40) {
      track[COLS - 1] = OBS_BIRD_HIGH;  // Flies on Row 0 -> Stay down!
      cooldownCols = random(4, 7);
    } else {
      track[COLS - 1] = OBS_NONE;
      cooldownCols = 1;
    }
  }

  // Check collision at DINO_COL
  ObstacleType hit = track[DINO_COL];
  bool crashed = false;
  if (hit == OBS_CACTUS_SINGLE || hit == OBS_CACTUS_TWIN) {
    if (!dinoInAir) crashed = true;
  } else if (hit == OBS_BIRD_HIGH) {
    if (dinoInAir) crashed = true;
  } else if (hit == OBS_BIRD_LOW) {
    if (!dinoInAir && !dinoDucking) {
      crashed = true;
    } else if (!dinoInAir && dinoDucking) {
      // Stylish duck dodge bonus!
      score += 5;
      sfxDuckBonus();
      flashRgb(180, 0, 255, 180);
    }
  }

  if (crashed) {
    triggerGameOver();
    return;
  }

  // Advance score & check 100-point milestone
  uint32_t prevHundred = score / 100;
  score++;
  if ((score / 100) > prevHundred) {
    sfxMilestone();
    flashRgb(255, 200, 0, 350);
  }

  renderGame();
}

// -------------------- Arduino Setup & Loop --------------------
void setup() {
  Serial.begin(115200);
  pinMode(PIN_JOY_SW, INPUT_PULLUP);
  pinMode(PIN_BUZZER, OUTPUT);
  pinMode(LED_RED, OUTPUT);
  pinMode(LED_GREEN, OUTPUT);
  pinMode(LED_BLUE, OUTPUT);

  analogReadResolution(12);
  calibrateJoystick();
  randomSeed(analogRead(PIN_JOY_X) ^ micros());

  lcd.begin(16, 2);
  loadSprites();
  showTitleScreen();
}

void loop() {
  updateSfx();

  // Restore steady green running glow after temporary RGB flash
  if (gameState == STATE_PLAYING && flashUntilMs > 0 && millis() >= flashUntilMs) {
    flashUntilMs = 0;
    setRgb(0, 140, 40);
  }

  JoyInput joy = readJoystick();

  if (gameState == STATE_TITLE) {
    // Animate little Dino running on title screen
    if (millis() - lastTitleAnimMs >= 260) {
      lastTitleAnimMs = millis();
      animFrame = !animFrame;
      lcd.setCursor(0, 1);
      lcd.write(animFrame ? SP_DINO_1 : SP_DINO_2);
      lcd.setCursor(15, 1);
      lcd.write(SP_CACTUS_1);
    }
    if (joy.up || joy.click) {
      startNewGame();
      delay(140); // brief debounce so start click doesn't double-jump
    }
    return;
  }

  if (gameState == STATE_GAMEOVER) {
    if (joy.click || joy.up) {
      startNewGame();
      delay(160);
    }
    return;
  }

  // STATE_PLAYING: Capture quick jumps between ticks so controls feel ultra-snappy!
  if ((joy.up || joy.click) && !dinoInAir) {
    jumpQueued = true;
  }

  if (millis() - lastTickMs >= currentTickIntervalMs()) {
    lastTickMs = millis();
    stepGame(joy);
  }
}
