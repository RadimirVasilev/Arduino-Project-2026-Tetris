#include <LedControl.h>

// =====================
// MAX7219 LED matrices
// DIN = D11, CLK = D13, CS = D10, devices = 2
// =====================
LedControl lc = LedControl(11, 13, 10, 2);

// =====================
// Buttons
// =====================
#define BTN_ROTATE  3
#define BTN_LEFT    4
#define BTN_DOWN    5
#define BTN_RIGHT   6
#define BTN_RESTART 7

// =====================
// Game settings
// =====================
#define WIDTH 8
#define HEIGHT 16

byte field[HEIGHT];

int currentPiece;
int currentRotation;
int pieceX;
int pieceY;

bool gameOver = false;
bool gameOverStarted = false;

unsigned int score = 0;
unsigned int linesClearedTotal = 0;

unsigned long lastFall = 0;

int fallDelay = 650;
int fastFallDelay = 80;

// =====================
// Button debounce / edge detection
// ROTATE and RESTART use one-press logic
// LEFT and RIGHT use hold/repeat logic
// =====================
bool lastRotateState = false;
bool lastRestartState = false;

unsigned long lastRotateDebounce = 0;
unsigned long lastRestartDebounce = 0;

const int debounceDelay = 45;

bool leftWasHeld = false;
bool rightWasHeld = false;

unsigned long leftHoldStart = 0;
unsigned long rightHoldStart = 0;

unsigned long lastLeftRepeat = 0;
unsigned long lastRightRepeat = 0;

const int holdStartDelay = 220;   // pause before auto movement starts
const int holdRepeatDelay = 90;   // movement speed while holding

bool buttonPressedOnce(int pin, bool &lastState, unsigned long &lastDebounce) {
  bool currentState = digitalRead(pin) == LOW;
  unsigned long now = millis();

  if (currentState != lastState && now - lastDebounce > debounceDelay) {
    lastDebounce = now;
    lastState = currentState;

    if (currentState == true) {
      return true;
    }
  }

  return false;
}

// =====================
// 4x4 piece masks
// =====================
#define ROWS(r0, r1, r2, r3) ((r0) | ((r1) << 4) | ((r2) << 8) | ((r3) << 12))

// Pieces: I, O, T, S, Z, J, L
const uint16_t pieces[7][4] = {
  // I
  {
    ROWS(0b0000, 0b1111, 0b0000, 0b0000),
    ROWS(0b0010, 0b0010, 0b0010, 0b0010),
    ROWS(0b0000, 0b1111, 0b0000, 0b0000),
    ROWS(0b0010, 0b0010, 0b0010, 0b0010)
  },

  // O
  {
    ROWS(0b0110, 0b0110, 0b0000, 0b0000),
    ROWS(0b0110, 0b0110, 0b0000, 0b0000),
    ROWS(0b0110, 0b0110, 0b0000, 0b0000),
    ROWS(0b0110, 0b0110, 0b0000, 0b0000)
  },

  // T
  {
    ROWS(0b0010, 0b0111, 0b0000, 0b0000),
    ROWS(0b0010, 0b0110, 0b0010, 0b0000),
    ROWS(0b0000, 0b0111, 0b0010, 0b0000),
    ROWS(0b0010, 0b0011, 0b0010, 0b0000)
  },

  // S
  {
    ROWS(0b0000, 0b0110, 0b0011, 0b0000),
    ROWS(0b0010, 0b0110, 0b0100, 0b0000),
    ROWS(0b0000, 0b0110, 0b0011, 0b0000),
    ROWS(0b0010, 0b0110, 0b0100, 0b0000)
  },

  // Z
  {
    ROWS(0b0000, 0b0011, 0b0110, 0b0000),
    ROWS(0b0100, 0b0110, 0b0010, 0b0000),
    ROWS(0b0000, 0b0011, 0b0110, 0b0000),
    ROWS(0b0100, 0b0110, 0b0010, 0b0000)
  },

  // J
  {
    ROWS(0b0001, 0b0111, 0b0000, 0b0000),
    ROWS(0b0110, 0b0010, 0b0010, 0b0000),
    ROWS(0b0000, 0b0111, 0b0100, 0b0000),
    ROWS(0b0010, 0b0010, 0b0011, 0b0000)
  },

  // L
  {
    ROWS(0b0100, 0b0111, 0b0000, 0b0000),
    ROWS(0b0010, 0b0010, 0b0110, 0b0000),
    ROWS(0b0000, 0b0111, 0b0001, 0b0000),
    ROWS(0b0011, 0b0010, 0b0010, 0b0000)
  }
};

// =====================
// Matrix drawing
// =====================
void drawPixel(int x, int y, bool state) {
  if (x < 0 || x >= WIDTH || y < 0 || y >= HEIGHT) return;

  int device;
  int row;

  if (y < 8) {
    device = 0;
    row = y;
  } else {
    device = 1;
    row = y - 8;
  }

  lc.setLed(device, row, x, state);
}

void clearMatrix() {
  lc.clearDisplay(0);
  lc.clearDisplay(1);
}

bool pieceBlock(int piece, int rotation, int x, int y) {
  uint16_t mask = pieces[piece][rotation];
  int bitIndex = y * 4 + x;
  return (mask & (1 << bitIndex)) != 0;
}

void renderGame() {
  clearMatrix();

  // Draw locked field
  for (int y = 0; y < HEIGHT; y++) {
    for (int x = 0; x < WIDTH; x++) {
      if (field[y] & (1 << x)) {
        drawPixel(x, y, true);
      }
    }
  }

  // Draw current piece
  if (!gameOver) {
    for (int py = 0; py < 4; py++) {
      for (int px = 0; px < 4; px++) {
        if (pieceBlock(currentPiece, currentRotation, px, py)) {
          drawPixel(pieceX + px, pieceY + py, true);
        }
      }
    }
  }
}

// =====================
// Collision and movement
// =====================
bool checkCollision(int newX, int newY, int newRotation) {
  for (int py = 0; py < 4; py++) {
    for (int px = 0; px < 4; px++) {
      if (pieceBlock(currentPiece, newRotation, px, py)) {
        int fx = newX + px;
        int fy = newY + py;

        if (fx < 0 || fx >= WIDTH) return true;
        if (fy >= HEIGHT) return true;

        if (fy >= 0 && (field[fy] & (1 << fx))) {
          return true;
        }
      }
    }
  }

  return false;
}

void moveLeftOnce() {
  if (!checkCollision(pieceX - 1, pieceY, currentRotation)) {
    pieceX--;
    renderGame();
  }
}

void moveRightOnce() {
  if (!checkCollision(pieceX + 1, pieceY, currentRotation)) {
    pieceX++;
    renderGame();
  }
}

void handleHorizontalHold() {
  unsigned long now = millis();

  bool leftHeld = digitalRead(BTN_LEFT) == LOW;
  bool rightHeld = digitalRead(BTN_RIGHT) == LOW;

  // If both are held, stop horizontal movement to avoid conflict
  if (leftHeld && rightHeld) {
    leftWasHeld = false;
    rightWasHeld = false;
    return;
  }

  // LEFT hold movement
  if (leftHeld) {
    if (!leftWasHeld) {
      leftWasHeld = true;
      leftHoldStart = now;
      lastLeftRepeat = now;
      moveLeftOnce(); // first movement immediately
    }
    else if (now - leftHoldStart > holdStartDelay && now - lastLeftRepeat > holdRepeatDelay) {
      moveLeftOnce();
      lastLeftRepeat = now;
    }
  }
  else {
    leftWasHeld = false;
  }

  // RIGHT hold movement
  if (rightHeld) {
    if (!rightWasHeld) {
      rightWasHeld = true;
      rightHoldStart = now;
      lastRightRepeat = now;
      moveRightOnce(); // first movement immediately
    }
    else if (now - rightHoldStart > holdStartDelay && now - lastRightRepeat > holdRepeatDelay) {
      moveRightOnce();
      lastRightRepeat = now;
    }
  }
  else {
    rightWasHeld = false;
  }
}

void lockPiece() {
  for (int py = 0; py < 4; py++) {
    for (int px = 0; px < 4; px++) {
      if (pieceBlock(currentPiece, currentRotation, px, py)) {
        int fx = pieceX + px;
        int fy = pieceY + py;

        if (fx >= 0 && fx < WIDTH && fy >= 0 && fy < HEIGHT) {
          field[fy] |= (1 << fx);
        }
      }
    }
  }
}

void addScore(int lines) {
  if (lines == 1) score += 100;
  else if (lines == 2) score += 300;
  else if (lines == 3) score += 500;
  else if (lines >= 4) score += 800;

  linesClearedTotal += lines;

  // Slight speed increase over time
  if (fallDelay > 250) {
    fallDelay = 650 - (linesClearedTotal * 15);
    if (fallDelay < 250) fallDelay = 250;
  }
}

int clearLines() {
  int cleared = 0;

  for (int y = HEIGHT - 1; y >= 0; y--) {
    if (field[y] == 0b11111111) {
      cleared++;

      for (int yy = y; yy > 0; yy--) {
        field[yy] = field[yy - 1];
      }

      field[0] = 0;
      y++;
    }
  }

  if (cleared > 0) {
    addScore(cleared);

    Serial.print("Lines: ");
    Serial.print(cleared);
    Serial.print(" | Score: ");
    Serial.println(score);
  }

  return cleared;
}

void spawnPiece() {
  currentPiece = random(0, 7);
  currentRotation = 0;
  pieceX = 2;
  pieceY = 0;

  if (checkCollision(pieceX, pieceY, currentRotation)) {
    gameOver = true;
  }
}

void movePieceDown() {
  if (!checkCollision(pieceX, pieceY + 1, currentRotation)) {
    pieceY++;
  } else {
    lockPiece();
    clearLines();
    spawnPiece();
  }

  renderGame();
}

void resetGame() {
  for (int i = 0; i < HEIGHT; i++) {
    field[i] = 0;
  }

  score = 0;
  linesClearedTotal = 0;

  fallDelay = 650;

  gameOver = false;
  gameOverStarted = false;

  lastFall = millis();

  lastRotateState = false;
  lastRestartState = false;

  leftWasHeld = false;
  rightWasHeld = false;

  leftHoldStart = 0;
  rightHoldStart = 0;

  lastLeftRepeat = 0;
  lastRightRepeat = 0;

  spawnPiece();
  renderGame();

  Serial.println("Game restarted");
}

// =====================
// Small font for score
// 3x5 characters
// =====================
byte getCharRow(char c, int row) {
  if (row < 0 || row > 4) return 0;

  switch (c) {
    case '0': {
      byte p[5] = {0b111, 0b101, 0b101, 0b101, 0b111};
      return p[row];
    }
    case '1': {
      byte p[5] = {0b010, 0b110, 0b010, 0b010, 0b111};
      return p[row];
    }
    case '2': {
      byte p[5] = {0b111, 0b001, 0b111, 0b100, 0b111};
      return p[row];
    }
    case '3': {
      byte p[5] = {0b111, 0b001, 0b111, 0b001, 0b111};
      return p[row];
    }
    case '4': {
      byte p[5] = {0b101, 0b101, 0b111, 0b001, 0b001};
      return p[row];
    }
    case '5': {
      byte p[5] = {0b111, 0b100, 0b111, 0b001, 0b111};
      return p[row];
    }
    case '6': {
      byte p[5] = {0b111, 0b100, 0b111, 0b101, 0b111};
      return p[row];
    }
    case '7': {
      byte p[5] = {0b111, 0b001, 0b010, 0b010, 0b010};
      return p[row];
    }
    case '8': {
      byte p[5] = {0b111, 0b101, 0b111, 0b101, 0b111};
      return p[row];
    }
    case '9': {
      byte p[5] = {0b111, 0b101, 0b111, 0b001, 0b111};
      return p[row];
    }
    case 'S': {
      byte p[5] = {0b111, 0b100, 0b111, 0b001, 0b111};
      return p[row];
    }
    default:
      return 0;
  }
}

void drawSmallChar(char c, int startX, int startY) {
  for (int row = 0; row < 5; row++) {
    byte line = getCharRow(c, row);

    for (int col = 0; col < 3; col++) {
      if (line & (1 << (2 - col))) {
        drawPixel(startX + col, startY + row, true);
      }
    }
  }
}

// =====================
// Game over / score display
// =====================
unsigned long lastScoreScroll = 0;
int scoreScrollX = 8;
char scoreText[12];

void startGameOverScreen() {
  clearMatrix();

  // Short X animation
  for (int i = 0; i < 8; i++) {
    drawPixel(i, i + 4, true);
    drawPixel(7 - i, i + 4, true);
  }

  delay(250);

  sprintf(scoreText, "S%u", score);
  scoreScrollX = 8;
  lastScoreScroll = millis();

  Serial.print("GAME OVER | Final score: ");
  Serial.println(score);
}

void updateScoreScreen() {
  unsigned long now = millis();

  if (now - lastScoreScroll < 140) {
    return;
  }

  lastScoreScroll = now;
  clearMatrix();

  int y = 5;

  for (int i = 0; scoreText[i] != '\0'; i++) {
    int charX = scoreScrollX + i * 4;
    drawSmallChar(scoreText[i], charX, y);
  }

  scoreScrollX--;

  int textWidth = strlen(scoreText) * 4;

  if (scoreScrollX < -textWidth) {
    scoreScrollX = 8;
  }
}

// =====================
// Setup
// =====================
void setup() {
  Serial.begin(9600);

  pinMode(BTN_ROTATE, INPUT_PULLUP);
  pinMode(BTN_LEFT, INPUT_PULLUP);
  pinMode(BTN_DOWN, INPUT_PULLUP);
  pinMode(BTN_RIGHT, INPUT_PULLUP);
  pinMode(BTN_RESTART, INPUT_PULLUP);

  lc.shutdown(0, false);
  lc.shutdown(1, false);

  // Brightness: 0 = lowest, 15 = highest
  lc.setIntensity(0, 2);
  lc.setIntensity(1, 2);

  clearMatrix();

  randomSeed(analogRead(A0));

  resetGame();

  Serial.println("Tetris started");
}

// =====================
// Loop
// =====================
void loop() {
  // Restart works always, including after Game Over
  if (buttonPressedOnce(BTN_RESTART, lastRestartState, lastRestartDebounce)) {
    resetGame();
    return;
  }

  if (gameOver) {
    if (!gameOverStarted) {
      startGameOverScreen();
      gameOverStarted = true;
    }

    updateScoreScreen();
    return;
  }

  unsigned long now = millis();

  // LEFT / RIGHT can now be held
  handleHorizontalHold();

  // ROTATE - only one rotation per press
  if (buttonPressedOnce(BTN_ROTATE, lastRotateState, lastRotateDebounce)) {
    int newRotation = (currentRotation + 1) % 4;

    if (!checkCollision(pieceX, pieceY, newRotation)) {
      currentRotation = newRotation;
    }
    else if (!checkCollision(pieceX - 1, pieceY, newRotation)) {
      pieceX--;
      currentRotation = newRotation;
    }
    else if (!checkCollision(pieceX + 1, pieceY, newRotation)) {
      pieceX++;
      currentRotation = newRotation;
    }

    renderGame();
  }

  // DOWN can be held for fast falling
  int currentFallDelay = fallDelay;

  if (digitalRead(BTN_DOWN) == LOW) {
    currentFallDelay = fastFallDelay;
  }

  if (now - lastFall > currentFallDelay) {
    movePieceDown();
    lastFall = now;
  }
}