#include <LedControl.h>

// ---------------------------------------------------------
//  Snake + Breakout on an 8x8 MAX7219 matrix
//  Press the button (D2 -> GND) to switch games.
// ---------------------------------------------------------

//Define The Snake as a Struct
typedef struct Snake Snake;
struct Snake{
  int head[2];     // the (row, column) of the snake head
  int body[40][2]; // An array that contains the (row, column) coordinates
  int len;         // The length of the snake
  int dir[2];      // A direction to move the snake along
};

//Define The Apple as a Struct
typedef struct Apple Apple;
struct Apple{
  int rPos; //The row index of the apple
  int cPos; //The column index of the apple
};

//MAX72XX led Matrix
const int DIN = 12;
const int CS  = 11;
const int CLK = 10;
LedControl lc = LedControl(DIN, CLK, CS, 1);

const int varXPin = A3;   // X value from Joystick
const int varYPin = A4;   // Y value from Joystick
const int buttonPin = 2;  // Mode-switch button (other leg to GND)

byte pic[8] = {0,0,0,0,0,0,0,0}; // The 8 rows of the LED Matrix

// ---------- Game mode ----------
enum GameMode { SNAKE_GAME, BREAKOUT_GAME };
GameMode mode = SNAKE_GAME;

// ---------- Snake data ----------
Snake snake;
Apple apple;

// ---------- Breakout data ----------
const int PADDLE_W = 3;
const int BRICK_ROWS = 3;
bool bricks[BRICK_ROWS][8];
int paddleCol;          // left-most column of the paddle (0..5)
int ballR, ballC;       // ball position
int ballDR, ballDC;     // ball direction
int bricksLeft;
float ballTimer = 0;
float paddleTimer = 0;
const float BALL_STEP_MS = 200;   // lower = faster ball
const float PADDLE_STEP_MS = 90;  // lower = faster paddle

// ---------- Timing ----------
float oldTime = 0;
float timer = 0;
float updateRate = 3;   // snake speed (steps per second)

// ---------- Button debounce ----------
int lastButtonReading = HIGH;
int buttonState = HIGH;
unsigned long lastDebounceTime = 0;
const unsigned long DEBOUNCE_MS = 50;

int i, j; // Counters

// =========================================================
void setup() {
  lc.shutdown(0, false);    // wake up the MAX72XX
  lc.setIntensity(0, 8);    // medium brightness
  lc.clearDisplay(0);

  pinMode(varXPin, INPUT);
  pinMode(varYPin, INPUT);
  pinMode(buttonPin, INPUT_PULLUP);

  randomSeed(analogRead(A0)); // A0 is unconnected -> random noise

  startGame(mode);
}

// =========================================================
void loop() {
  float deltaTime = calculateDeltaTime();

  checkButton();

  if (mode == SNAKE_GAME) {
    snakeLoop(deltaTime);
  } else {
    breakoutLoop(deltaTime);
  }

  Render();
}

float calculateDeltaTime(){
  float currentTime = millis();
  float dt = currentTime - oldTime;
  oldTime = currentTime;
  return dt;
}

// =========================================================
//  Button / mode switching
// =========================================================
void checkButton() {
  int reading = digitalRead(buttonPin);

  if (reading != lastButtonReading) {
    lastDebounceTime = millis();
  }

  if ((millis() - lastDebounceTime) > DEBOUNCE_MS) {
    if (reading != buttonState) {
      buttonState = reading;
      if (buttonState == LOW) {          // button pressed
        mode = (mode == SNAKE_GAME) ? BREAKOUT_GAME : SNAKE_GAME;
        startGame(mode);
      }
    }
  }
  lastButtonReading = reading;
}

void startGame(GameMode m) {
  clearPic();
  lc.clearDisplay(0);
  timer = 0;
  ballTimer = 0;
  paddleTimer = 0;

  if (m == SNAKE_GAME) {
    resetSnake();
  } else {
    resetBreakout();
  }
}

void clearPic(){
  for (int r = 0; r < 8; r++) {
    pic[r] = 0;
  }
}

void Render(){
  for (i = 0; i < 8; i++) {
    lc.setRow(0, i, pic[i]);
  }
}

// =========================================================
//  SNAKE
// =========================================================
void resetSnake() {
  snake = {{1,5},{{0,5}, {1,5}}, 2, {1,0}};
  apple = {(int)random(0,8),(int)random(0,8)};
  // draw the first frame right away
  clearPic();
  for (j = 0; j < snake.len; j++) {
    pic[snake.body[j][0]] |= 128 >> snake.body[j][1];
  }
  pic[apple.rPos] |= 128 >> apple.cPos;
}

void snakeLoop(float deltaTime) {
  timer += deltaTime;

  //Check For Inputs
  int xVal = analogRead(varXPin);
  int yVal = analogRead(varYPin);

  if (xVal < 100 && snake.dir[1] == 0) {
    snake.dir[0] = 0;
    snake.dir[1] = -1;
  } else if (xVal > 920 && snake.dir[1] == 0) {
    snake.dir[0] = 0;
    snake.dir[1] = 1;
  } else if (yVal < 100 && snake.dir[0] == 0) {
    snake.dir[0] = -1;
    snake.dir[1] = 0;
  } else if (yVal > 920 && snake.dir[0] == 0) {
    snake.dir[0] = 1;
    snake.dir[1] = 0;
  }

  //Update
  if (timer > 1000 / updateRate) {
    timer = 0;
    snakeUpdate();
  }
}

void snakeUpdate(){
  clearPic();

  int newHead[2] = {snake.head[0] + snake.dir[0], snake.head[1] + snake.dir[1]};

  //Handle Borders
  if (newHead[0] == 8) {
    newHead[0] = 0;
  } else if (newHead[0] == -1) {
    newHead[0] = 7;
  } else if (newHead[1] == 8) {
    newHead[1] = 0;
  } else if (newHead[1] == -1) {
    newHead[1] = 7;
  }

  //Check If The Snake hits itself
  for (j = 0; j < snake.len; j++) {
    if (snake.body[j][0] == newHead[0] && snake.body[j][1] == newHead[1]) {
      delay(1000);
      resetSnake();
      return;
    }
  }

  //Check if The snake ate the apple
  if (newHead[0] == apple.rPos && newHead[1] == apple.cPos) {
    if (snake.len < 40) {            // don't overflow the body array
      snake.len = snake.len + 1;
    }
    apple.rPos = (int)random(0,8);
    apple.cPos = (int)random(0,8);
  } else {
    removeFirst(); // Shifting the array to the left
  }

  snake.body[snake.len-1][0] = newHead[0];
  snake.body[snake.len-1][1] = newHead[1];

  snake.head[0] = newHead[0];
  snake.head[1] = newHead[1];

  //Update the pic Array to Display(snake and apple)
  for (j = 0; j < snake.len; j++) {
    pic[snake.body[j][0]] |= 128 >> snake.body[j][1];
  }
  pic[apple.rPos] |= 128 >> apple.cPos;
}

void removeFirst(){
  for (j = 1; j < snake.len; j++) {
    snake.body[j-1][0] = snake.body[j][0];
    snake.body[j-1][1] = snake.body[j][1];
  }
}

// =========================================================
//  BREAKOUT
//  - Bricks: top 3 rows
//  - Paddle: bottom row (3 LEDs), moved left/right with joystick X
//  - Ball: bounces off walls, bricks and paddle
//  - Miss the ball -> flash + restart.  Clear all bricks -> flash + new round.
// =========================================================
void resetBreakout() {
  bricksLeft = 0;
  for (int r = 0; r < BRICK_ROWS; r++) {
    for (int c = 0; c < 8; c++) {
      bricks[r][c] = true;
      bricksLeft++;
    }
  }
  paddleCol = 2;
  ballR = 5;
  ballC = 3;
  ballDR = -1;
  ballDC = (random(0, 2) == 0) ? -1 : 1;
}

void breakoutLoop(float deltaTime) {
  paddleTimer += deltaTime;
  ballTimer += deltaTime;

  // --- Paddle movement (joystick X) ---
  if (paddleTimer > PADDLE_STEP_MS) {
    paddleTimer = 0;
    int xVal = analogRead(varXPin);
    if (xVal < 300 && paddleCol > 0) {
      paddleCol--;
    } else if (xVal > 700 && paddleCol < 8 - PADDLE_W) {
      paddleCol++;
    }
  }

  // --- Ball movement ---
  if (ballTimer > BALL_STEP_MS) {
    ballTimer = 0;
    breakoutStep();
  }

  breakoutDraw();
}

void breakoutStep() {
  int nr = ballR + ballDR;
  int nc = ballC + ballDC;

  // Side walls
  if (nc < 0 || nc > 7) {
    ballDC = -ballDC;
    nc = ballC + ballDC;
  }

  // Ceiling
  if (nr < 0) {
    ballDR = -ballDR;
    nr = ballR + ballDR;
  }

  // Bricks
  if (nr >= 0 && nr < BRICK_ROWS && bricks[nr][nc]) {
    bricks[nr][nc] = false;
    bricksLeft--;
    ballDR = -ballDR;
    nr = ballR;            // stay in this row for the step
    if (bricksLeft == 0) {
      flashScreen(3);
      resetBreakout();
      return;
    }
  }

  // Paddle row
  if (nr >= 7) {
    if (nc >= paddleCol && nc < paddleCol + PADDLE_W) {
      // Bounce up; angle depends on where the ball hit the paddle
      ballDR = -1;
      if (nc == paddleCol) {
        ballDC = -1;
      } else if (nc == paddleCol + PADDLE_W - 1) {
        ballDC = 1;
      }
      nr = ballR + ballDR;
      nc = ballC + ballDC;
      if (nc < 0) nc = 0;
      if (nc > 7) nc = 7;
    } else {
      // Missed!
      flashScreen(3);
      resetBreakout();
      return;
    }
  }

  ballR = nr;
  ballC = nc;
}

void breakoutDraw() {
  clearPic();

  // bricks
  for (int r = 0; r < BRICK_ROWS; r++) {
    for (int c = 0; c < 8; c++) {
      if (bricks[r][c]) {
        pic[r] |= 128 >> c;
      }
    }
  }

  // paddle (bottom row)
  for (int p = 0; p < PADDLE_W; p++) {
    pic[7] |= 128 >> (paddleCol + p);
  }

  // ball
  pic[ballR] |= 128 >> ballC;
}

void flashScreen(int times) {
  for (int t = 0; t < times; t++) {
    for (int r = 0; r < 8; r++) lc.setRow(0, r, 255);
    delay(150);
    lc.clearDisplay(0);
    delay(150);
  }
}
