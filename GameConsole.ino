#include "Arduino_LED_Matrix.h"

// ---------------------------------------------------------
//  2-Joystick Arcade for the Uno R4 WiFi built-in 12x8 matrix
//
//  Joystick 1: X = A3, Y = A4, SW (click) = D2
//  Joystick 2: X = A1, Y = A2, SW (click) = D3
//  Click EITHER joystick to switch to the next game.
//  (A separate pushbutton from D2 to GND also still works.)
//
//  Snake    : either joystick steers
//  Breakout : co-op, one 3-wide paddle per joystick (X axis), one ball
//  Pong     : 2 players, 3-long paddles. J1 Y = left, J2 Y = right
//  Tetris   : upright, 8x8 playfield with walls.
//             J1 = direction (left/right slide, down = drop faster)
//                      J2 = orientation (left / right = rotate)
//
//  Game bar shown on switch: 3 = Snake, 6 = Breakout, 9 = Pong, 12 = Tetris
// ---------------------------------------------------------

ArduinoLEDMatrix matrix;

const int ROWS = 8;
const int COLS = 12;

const int J1X = A3;
const int J1Y = A4;
const int J2X = A1;
const int J2Y = A2;
const int sw1Pin = 2;     // joystick 1 click
const int sw2Pin = 3;     // joystick 2 click

byte frame[ROWS][COLS];   // 1 = LED on

// ---------- Game mode ----------
enum GameMode { SNAKE_GAME, BREAKOUT_GAME, PONG_GAME, TETRIS_GAME, GAME_COUNT };
GameMode mode = SNAKE_GAME;

// ---------- Timing ----------
unsigned long oldTime = 0;

// ---------- Click debounce ----------
int lastButtonReading = HIGH;
int buttonState = HIGH;
unsigned long lastDebounceTime = 0;
const unsigned long DEBOUNCE_MS = 50;

// =========================================================
//  SNAKE data
// =========================================================
const int MAX_LEN = ROWS * COLS;

struct Snake {
  int head[2];
  int body[MAX_LEN][2];
  int len;
  int dir[2];
};

struct Apple {
  int rPos;
  int cPos;
};

Snake snake;
Apple apple;
int lastDir[2];           // direction used on the last step (blocks 180 turns)
float snakeTimer = 0;
float updateRate = 3;     // snake steps per second

// =========================================================
//  BREAKOUT data (co-op: two 3-wide paddles, one ball)
// =========================================================
const int PADDLE_W = 3;
const int BRICK_ROWS = 3;
bool bricks[BRICK_ROWS][COLS];
int paddleCol[2];
int ballR, ballC;
int ballDR, ballDC;
int bricksLeft;
float ballTimer = 0;
float paddleTimer = 0;
const float BALL_STEP_MS = 200;
const float PADDLE_STEP_MS = 90;

// =========================================================
//  PONG data (2 players)
//  Left paddle (col 0) = Joystick 1, right paddle (col 11) = Joystick 2
// =========================================================
const int PONG_PW = 3;    // paddle length
const int WIN_SCORE = 5;
int pPaddle[2];           // top row of each paddle
int score[2];
int pBallR, pBallC, pDR, pDC;
float pongMs;             // ball step time, speeds up each paddle hit
float pongBallTimer = 0;
float pongPaddleTimer = 0;

// =========================================================
//  TETRIS data (upright: pieces fall DOWN, board is 12 wide x 8 tall)
//  A full "line" is a full row of 12 LEDs.
// =========================================================
const int T_LEFT = 2;               // first playfield column
const int T_W = 8;                  // playfield width (8 wide x 8 tall)
const bool T_DRAW_WALLS = true;     // light up the boundary columns
byte tBoard[ROWS][COLS];  // [y = row][x = column], only T_LEFT..T_LEFT+T_W-1 used
int tType, tRot, tX, tY;
int tLines;
float tFallMs = 1000;
float tFallTimer = 0;
float tMoveTimer = 0;
bool rotLatch = false;

// each piece = 4 cells (dx, dy) relative to a pivot; dx = across, dy = down
const int8_t SHAPES[7][4][2] = {
  {{-1,0},{0,0},{1,0},{2,0}},   // I
  {{0,0},{1,0},{0,1},{1,1}},    // O
  {{-1,0},{0,0},{1,0},{0,1}},   // T
  {{0,0},{1,0},{-1,1},{0,1}},   // S
  {{-1,0},{0,0},{0,1},{1,1}},   // Z
  {{-1,0},{0,0},{1,0},{-1,1}},  // J
  {{-1,0},{0,0},{1,0},{1,1}}    // L
};

// =========================================================
void setup() {
  matrix.begin();

  pinMode(J1X, INPUT);
  pinMode(J1Y, INPUT);
  pinMode(J2X, INPUT);
  pinMode(J2Y, INPUT);
  pinMode(sw1Pin, INPUT_PULLUP);
  pinMode(sw2Pin, INPUT_PULLUP);

  randomSeed(analogRead(A0));

  startGame(mode);
}

void loop() {
  float dt = calculateDeltaTime();

  checkButton();

  switch (mode) {
    case SNAKE_GAME:    snakeLoop(dt);    break;
    case BREAKOUT_GAME: breakoutLoop(dt); break;
    case PONG_GAME:     pongLoop(dt);     break;
    case TETRIS_GAME:   tetrisLoop(dt);   break;
    default: break;
  }

  Render();
}

float calculateDeltaTime() {
  unsigned long now = millis();
  float dt = (float)(now - oldTime);
  oldTime = now;
  return dt;
}

// =========================================================
//  Display helpers
// =========================================================
void clearFrame() {
  for (int r = 0; r < ROWS; r++) {
    for (int c = 0; c < COLS; c++) {
      frame[r][c] = 0;
    }
  }
}

void Render() {
  matrix.renderBitmap(frame, ROWS, COLS);
}

void flashScreen(int times) {
  for (int t = 0; t < times; t++) {
    for (int r = 0; r < ROWS; r++) {
      for (int c = 0; c < COLS; c++) frame[r][c] = 1;
    }
    Render();
    delay(150);
    clearFrame();
    Render();
    delay(150);
  }
  oldTime = millis();
}

// lights a horizontal bar n LEDs long in the middle of the screen
void showBar(int n) {
  clearFrame();
  for (int c = 0; c < n && c < COLS; c++) {
    frame[3][c] = 1;
    frame[4][c] = 1;
  }
  Render();
  delay(600);
  clearFrame();
  Render();
  oldTime = millis();
}

// =========================================================
//  Joystick click / mode switching (either joystick's click works)
// =========================================================
void checkButton() {
  int reading = (digitalRead(sw1Pin) == LOW || digitalRead(sw2Pin) == LOW) ? LOW : HIGH;

  if (reading != lastButtonReading) {
    lastDebounceTime = millis();
  }

  if ((millis() - lastDebounceTime) > DEBOUNCE_MS) {
    if (reading != buttonState) {
      buttonState = reading;
      if (buttonState == LOW) {
        mode = (GameMode)((mode + 1) % GAME_COUNT);
        showBar((mode + 1) * 3);
        startGame(mode);
      }
    }
  }
  lastButtonReading = reading;
}

void startGame(GameMode m) {
  clearFrame();
  snakeTimer = 0;
  ballTimer = 0;
  paddleTimer = 0;

  switch (m) {
    case SNAKE_GAME:    resetSnake();    break;
    case BREAKOUT_GAME: resetBreakout(); break;
    case PONG_GAME:     resetPong();     break;
    case TETRIS_GAME:   resetTetris();   break;
    default: break;
  }
}

// =========================================================
//  SNAKE  (either joystick can steer)
// =========================================================
void placeApple() {
  bool onSnake;
  do {
    apple.rPos = random(0, ROWS);
    apple.cPos = random(0, COLS);
    onSnake = false;
    for (int k = 0; k < snake.len; k++) {
      if (snake.body[k][0] == apple.rPos && snake.body[k][1] == apple.cPos) {
        onSnake = true;
        break;
      }
    }
  } while (onSnake);
}

void drawSnake() {
  clearFrame();
  for (int k = 0; k < snake.len; k++) {
    frame[snake.body[k][0]][snake.body[k][1]] = 1;
  }
  frame[apple.rPos][apple.cPos] = 1;
}

void resetSnake() {
  snake.len = 2;
  snake.body[0][0] = 0; snake.body[0][1] = 5;
  snake.body[1][0] = 1; snake.body[1][1] = 5;
  snake.head[0] = 1;    snake.head[1] = 5;
  snake.dir[0] = 1;     snake.dir[1] = 0;
  lastDir[0] = 1;       lastDir[1] = 0;
  placeApple();
  drawSnake();
}

void steerSnake(int xVal, int yVal) {
  if (xVal < 100 && lastDir[1] == 0) {
    snake.dir[0] = 0;  snake.dir[1] = -1;
  } else if (xVal > 920 && lastDir[1] == 0) {
    snake.dir[0] = 0;  snake.dir[1] = 1;
  } else if (yVal < 100 && lastDir[0] == 0) {
    snake.dir[0] = -1; snake.dir[1] = 0;
  } else if (yVal > 920 && lastDir[0] == 0) {
    snake.dir[0] = 1;  snake.dir[1] = 0;
  }
}

void snakeLoop(float dt) {
  snakeTimer += dt;

  steerSnake(analogRead(J1X), analogRead(J1Y));
  steerSnake(analogRead(J2X), analogRead(J2Y));

  if (snakeTimer > 1000 / updateRate) {
    snakeTimer = 0;
    snakeUpdate();
  }
}

void snakeUpdate() {
  lastDir[0] = snake.dir[0];
  lastDir[1] = snake.dir[1];

  int newHead[2] = { snake.head[0] + snake.dir[0], snake.head[1] + snake.dir[1] };

  if (newHead[0] >= ROWS) newHead[0] = 0;
  if (newHead[0] < 0)     newHead[0] = ROWS - 1;
  if (newHead[1] >= COLS) newHead[1] = 0;
  if (newHead[1] < 0)     newHead[1] = COLS - 1;

  for (int k = 0; k < snake.len; k++) {
    if (snake.body[k][0] == newHead[0] && snake.body[k][1] == newHead[1]) {
      flashScreen(2);
      resetSnake();
      return;
    }
  }

  if (newHead[0] == apple.rPos && newHead[1] == apple.cPos) {
    if (snake.len < MAX_LEN) snake.len++;
    snake.body[snake.len - 1][0] = newHead[0];
    snake.body[snake.len - 1][1] = newHead[1];
    snake.head[0] = newHead[0];
    snake.head[1] = newHead[1];
    placeApple();
  } else {
    for (int k = 1; k < snake.len; k++) {
      snake.body[k - 1][0] = snake.body[k][0];
      snake.body[k - 1][1] = snake.body[k][1];
    }
    snake.body[snake.len - 1][0] = newHead[0];
    snake.body[snake.len - 1][1] = newHead[1];
    snake.head[0] = newHead[0];
    snake.head[1] = newHead[1];
  }

  drawSnake();
}

// =========================================================
//  BREAKOUT  (co-op: two 3-wide paddles, one ball)
// =========================================================
void resetBreakout() {
  bricksLeft = 0;
  for (int r = 0; r < BRICK_ROWS; r++) {
    for (int c = 0; c < COLS; c++) {
      bricks[r][c] = true;
      bricksLeft++;
    }
  }
  paddleCol[0] = 1;
  paddleCol[1] = COLS - 1 - PADDLE_W;
  ballR = ROWS - 3;
  ballC = COLS / 2;
  ballDR = -1;
  ballDC = (random(0, 2) == 0) ? -1 : 1;
}

void movePaddle(int idx, int xVal) {
  if (xVal < 300 && paddleCol[idx] > 0) {
    paddleCol[idx]--;
  } else if (xVal > 700 && paddleCol[idx] < COLS - PADDLE_W) {
    paddleCol[idx]++;
  }
}

void breakoutLoop(float dt) {
  paddleTimer += dt;
  ballTimer += dt;

  if (paddleTimer > PADDLE_STEP_MS) {
    paddleTimer = 0;
    movePaddle(0, analogRead(J1X));
    movePaddle(1, analogRead(J2X));
  }

  if (ballTimer > BALL_STEP_MS) {
    ballTimer = 0;
    breakoutStep();
  }

  breakoutDraw();
}

void breakoutStep() {
  int nr = ballR + ballDR;
  int nc = ballC + ballDC;

  if (nc < 0 || nc > COLS - 1) {
    ballDC = -ballDC;
    nc = ballC + ballDC;
  }

  if (nr < 0) {
    ballDR = -ballDR;
    nr = ballR + ballDR;
  }

  if (nr >= 0 && nr < BRICK_ROWS && bricks[nr][nc]) {
    bricks[nr][nc] = false;
    bricksLeft--;
    ballDR = -ballDR;
    nr = ballR;
    if (bricksLeft == 0) {
      flashScreen(3);
      resetBreakout();
      return;
    }
  }

  if (nr >= ROWS - 1) {
    int hit = -1;
    // exact hit first
    for (int p = 0; p < 2; p++) {
      if (nc >= paddleCol[p] && nc < paddleCol[p] + PADDLE_W) {
        hit = p;
        break;
      }
    }
    // edge forgiveness: touching just past a pad's end still counts as a catch
    if (hit < 0) {
      for (int p = 0; p < 2; p++) {
        if (nc == paddleCol[p] - 1 || nc == paddleCol[p] + PADDLE_W) {
          hit = p;
          break;
        }
      }
    }

    if (hit >= 0) {
      ballDR = -1;
      if (nc <= paddleCol[hit]) {
        ballDC = -1;
      } else if (nc >= paddleCol[hit] + PADDLE_W - 1) {
        ballDC = 1;
      }
      nr = ballR + ballDR;
      nc = ballC + ballDC;
      if (nc < 0) nc = 0;
      if (nc > COLS - 1) nc = COLS - 1;
    } else {
      flashScreen(3);
      resetBreakout();
      return;
    }
  }

  ballR = nr;
  ballC = nc;
}

void breakoutDraw() {
  clearFrame();

  for (int r = 0; r < BRICK_ROWS; r++) {
    for (int c = 0; c < COLS; c++) {
      if (bricks[r][c]) frame[r][c] = 1;
    }
  }

  for (int p = 0; p < 2; p++) {
    for (int k = 0; k < PADDLE_W; k++) {
      frame[ROWS - 1][paddleCol[p] + k] = 1;
    }
  }

  frame[ballR][ballC] = 1;
}

// =========================================================
//  PONG  (2 players, 5-long paddles, first to 5 wins)
// =========================================================
// dirToward: -1 = serve toward left player, +1 = serve toward right player
void serveBall(int dirToward) {
  pBallR = random(2, 6);
  pBallC = COLS / 2;
  pDC = dirToward;
  pDR = (random(0, 2) == 0) ? -1 : 1;
  pongMs = 220;
  pongBallTimer = 0;
}

void resetPong() {
  score[0] = 0;
  score[1] = 0;
  pPaddle[0] = (ROWS - PONG_PW) / 2;
  pPaddle[1] = (ROWS - PONG_PW) / 2;
  serveBall((random(0, 2) == 0) ? -1 : 1);
}

void showScore() {
  clearFrame();
  for (int i = 0; i < score[0]; i++) frame[3][i] = 1;              // left player: row 3, from left
  for (int i = 0; i < score[1]; i++) frame[4][COLS - 1 - i] = 1;   // right player: row 4, from right
  Render();
  delay(900);
  oldTime = millis();
}

// scorer: 0 = left player scored, 1 = right player scored
void pongPoint(int scorer) {
  score[scorer]++;
  showScore();
  if (score[scorer] >= WIN_SCORE) {
    flashScreen(4);
    resetPong();
    return;
  }
  serveBall(scorer == 0 ? 1 : -1);   // serve toward the player who just lost
}

void movePongPaddle(int idx, int yVal) {
  if (yVal < 300 && pPaddle[idx] > 0) {
    pPaddle[idx]--;
  } else if (yVal > 700 && pPaddle[idx] < ROWS - PONG_PW) {
    pPaddle[idx]++;
  }
}

void pongLoop(float dt) {
  pongBallTimer += dt;
  pongPaddleTimer += dt;

  if (pongPaddleTimer > 80) {
    pongPaddleTimer = 0;
    movePongPaddle(0, analogRead(J1Y));
    movePongPaddle(1, analogRead(J2Y));
  }

  if (pongBallTimer > pongMs) {
    pongBallTimer = 0;
    pongStep();
  }

  pongDraw();
}

// bounce angle from where the ball hit a 3-long paddle:
// top cell (or just above it) sends it up, bottom cell (or just below) sends it down,
// middle keeps its angle
void paddleAngle(int hitRow, int paddleTop) {
  int offset = hitRow - paddleTop;
  if (offset <= 0) pDR = -1;
  else if (offset >= PONG_PW - 1) pDR = 1;
}

void pongStep() {
  int nr = pBallR + pDR;
  int nc = pBallC + pDC;

  // top / bottom walls
  if (nr < 0 || nr > ROWS - 1) {
    pDR = -pDR;
    nr = pBallR + pDR;
  }

  // left paddle (col 0)
  if (nc <= 0) {
    if (nr >= pPaddle[0] - 1 && nr <= pPaddle[0] + PONG_PW) {   // +/-1 edge forgiveness
      pDC = 1;
      paddleAngle(nr, pPaddle[0]);
      nc = 1;
      if (pongMs > 100) pongMs -= 8;
    } else {
      pongPoint(1);
      return;
    }
  }
  // right paddle (col 11)
  else if (nc >= COLS - 1) {
    if (nr >= pPaddle[1] - 1 && nr <= pPaddle[1] + PONG_PW) {   // +/-1 edge forgiveness
      pDC = -1;
      paddleAngle(nr, pPaddle[1]);
      nc = COLS - 2;
      if (pongMs > 100) pongMs -= 8;
    } else {
      pongPoint(0);
      return;
    }
  }

  pBallR = nr;
  pBallC = nc;
}

void pongDraw() {
  clearFrame();
  for (int p = 0; p < PONG_PW; p++) {
    frame[pPaddle[0] + p][0] = 1;
    frame[pPaddle[1] + p][COLS - 1] = 1;
  }
  frame[pBallR][pBallC] = 1;
}

// =========================================================
//  TETRIS  (upright. J1 = direction, J2 = orientation)
// =========================================================
void pieceCell(int type, int rot, int k, int &dx, int &dy) {
  dx = SHAPES[type][k][0];
  dy = SHAPES[type][k][1];
  for (int n = 0; n < rot; n++) {
    int t = dx;
    dx = -dy;
    dy = t;
  }
}

bool tCollides(int type, int rot, int px, int py) {
  for (int k = 0; k < 4; k++) {
    int dx, dy;
    pieceCell(type, rot, k, dx, dy);
    int x = px + dx;
    int y = py + dy;
    if (x < T_LEFT || x >= T_LEFT + T_W || y >= ROWS) return true;
    if (y >= 0 && tBoard[y][x]) return true;
  }
  return false;
}

void resetTetris() {
  for (int y = 0; y < ROWS; y++) {
    for (int x = 0; x < COLS; x++) tBoard[y][x] = 0;
  }
  tLines = 0;
  tFallMs = 1000;
  tFallTimer = 0;
  tMoveTimer = 0;
  rotLatch = false;
  spawnPiece();
}

void spawnPiece() {
  tType = random(0, 7);
  tRot = 0;
  tX = T_LEFT + T_W / 2 - 1;   // column 5
  tY = 0;
  if (tCollides(tType, tRot, tX, tY)) {
    flashScreen(3);
    resetTetris();
  }
}

void lockPiece() {
  for (int k = 0; k < 4; k++) {
    int dx, dy;
    pieceCell(tType, tRot, k, dx, dy);
    int x = tX + dx;
    int y = tY + dy;
    if (y >= 0 && y < ROWS && x >= 0 && x < COLS) tBoard[y][x] = 1;
  }

  // clear full rows (12 LEDs across)
  int y = ROWS - 1;
  while (y >= 0) {
    bool full = true;
    for (int x = T_LEFT; x < T_LEFT + T_W; x++) {
      if (!tBoard[y][x]) { full = false; break; }
    }
    if (full) {
      for (int yy = y; yy > 0; yy--) {
        for (int x = 0; x < COLS; x++) tBoard[yy][x] = tBoard[yy - 1][x];
      }
      for (int x = 0; x < COLS; x++) tBoard[0][x] = 0;
      tLines++;
    } else {
      y--;
    }
  }

  tFallMs = 1000 - tLines * 20;
  if (tFallMs < 500) tFallMs = 500;

  spawnPiece();
}

void tryRotate(int dirSign) {
  if (tType == 1) return;   // O piece doesn't rotate
  int newRot = (tRot + (dirSign > 0 ? 1 : 3)) % 4;
  if (!tCollides(tType, newRot, tX, tY)) {
    tRot = newRot;
  } else if (!tCollides(tType, newRot, tX - 1, tY)) {
    tRot = newRot; tX--;
  } else if (!tCollides(tType, newRot, tX + 1, tY)) {
    tRot = newRot; tX++;
  }
}

void tetrisLoop(float dt) {
  tFallTimer += dt;
  tMoveTimer += dt;

  int x1 = analogRead(J1X);   // joystick 1: direction
  int y1 = analogRead(J1Y);
  int x2 = analogRead(J2X);   // joystick 2: orientation

  // rotate (joystick 2, left/right, one rotation per push)
  if (x2 < 200 || x2 > 800) {
    if (!rotLatch) {
      rotLatch = true;
      tryRotate(x2 < 200 ? 1 : -1);
    }
  } else if (x2 > 400 && x2 < 600) {
    rotLatch = false;
  }

  // slide left / right (joystick 1 X)
  if ((x1 < 300 || x1 > 700) && tMoveTimer > 130) {
    tMoveTimer = 0;
    int nx = (x1 < 300) ? tX - 1 : tX + 1;
    if (!tCollides(tType, tRot, nx, tY)) tX = nx;
  }

  // fall (joystick 1 down = drop faster)
  float interval = (y1 > 800) ? 70 : tFallMs;
  if (tFallTimer > interval) {
    tFallTimer = 0;
    if (!tCollides(tType, tRot, tX, tY + 1)) {
      tY++;
    } else {
      lockPiece();
    }
  }

  tetrisDraw();
}

void tetrisDraw() {
  clearFrame();

  if (T_DRAW_WALLS) {
    for (int y = 0; y < ROWS; y++) {
      frame[y][T_LEFT - 1] = 1;
      frame[y][T_LEFT + T_W] = 1;
    }
  }

  for (int y = 0; y < ROWS; y++) {
    for (int x = 0; x < COLS; x++) {
      if (tBoard[y][x]) frame[y][x] = 1;
    }
  }

  for (int k = 0; k < 4; k++) {
    int dx, dy;
    pieceCell(tType, tRot, k, dx, dy);
    int x = tX + dx;
    int y = tY + dy;
    if (y >= 0 && y < ROWS && x >= 0 && x < COLS) frame[y][x] = 1;
  }
}
