// =====================================================================================
//  Real-Time Systems (Savonia 2026) - Final Project
//  Quiz Buzzer System (approved project idea #10) on ESP32-S3 + FreeRTOS
//
//  Board : ESP32-S3-DevKitC-1, Arduino-ESP32 core 3.x (FreeRTOS from ESP-IDF 5)
//  Parts : SSD1306 128x64 OLED (I2C 0x3C), 4 player buttons, START and RESET buttons,
//          4 player LEDs (220 ohm), passive buzzer
//  Serial: Serial0 (UART) 115200 baud. Console commands: h = help, s = statistics,
//          o = queue overflow test (test only, see docs/testing-report.md)
//
//  Tasks (all application tasks pinned to core 1, the Arduino application core)
//    InputTask       prio 5  every 1 ms (vTaskDelayUntil): samples + debounces all 6 buttons,
//                            time-stamps presses, sends GameEvents to gameQueue
//    GameController  prio 4  only owner of the game state (state machine, rounds, scores,
//                            first-press decision, timeout). Reads gameQueue, writes commands
//                            to displayQueue and feedbackQueue
//    FeedbackTask    prio 3  only owner of the 4 LEDs and the buzzer
//    DisplayTask     prio 2  only owner of the OLED / I2C bus
//    loop()          prio 1  (Arduino loopTask) serial console: statistics and tests
//  Software timers (run in the FreeRTOS timer service task)
//    roundTimer  one-shot 10 s  -> EVT_TIMEOUT into gameQueue (answer window ended)
//    tickTimer   auto-reload 1 s -> EVT_TICK into gameQueue (countdown on the OLED)
//  Synchronisation
//    gameQueue     16 x GameEvent    many producers -> GameController
//    displayQueue   1 x DisplayState mailbox (xQueueOverwrite): newest snapshot only
//    feedbackQueue  8 x FeedbackCmd  GameController -> FeedbackTask
//    logMutex      mutex             the UART (Serial0) is shared by several tasks
// =====================================================================================

#include <Arduino.h>
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/timers.h"

// ------------------------------- Pins ------------------------------------------------
static const uint8_t NUM_PLAYERS = 4;
static const uint8_t PLAYER_BTN[NUM_PLAYERS] = {4, 5, 6, 7};      // to GND, INPUT_PULLUP
static const uint8_t PLAYER_LED[NUM_PLAYERS] = {10, 11, 12, 13};  // via 220 ohm to GND
static const uint8_t START_BTN  = 15;
static const uint8_t RESET_BTN  = 16;
static const uint8_t BUZZER_PIN = 14;
static const uint8_t OLED_SDA   = 8;
static const uint8_t OLED_SCL   = 9;
static const uint8_t OLED_ADDR  = 0x3C;

// ------------------------------- Timing / sizes --------------------------------------
static const uint32_t SCAN_PERIOD_MS   = 1;      // InputTask sampling period
static const uint8_t  DEBOUNCE_SAMPLES = 5;      // 5 equal samples = 5 ms stable
static const uint32_t ANSWER_WINDOW_MS = 10000;  // time to buzz after START
static const uint32_t TICK_MS          = 1000;   // countdown refresh
static const uint32_t GRACE_MS         = 10;     // > debounce time, see CLOSING state
static const UBaseType_t GAME_Q_LEN     = 16;
static const UBaseType_t FEEDBACK_Q_LEN = 8;
static const BaseType_t APP_CORE        = 1;

// ------------------------------- Messages --------------------------------------------
enum EventType : uint8_t { EVT_PRESS, EVT_START, EVT_RESET, EVT_TICK, EVT_TIMEOUT, EVT_TEST };

struct GameEvent {
  EventType type;
  uint8_t   mask;       // EVT_PRESS: bit i = player i+1 (more than one bit = same 1 ms scan)
  uint16_t  round;      // EVT_TICK / EVT_TIMEOUT: round that started the timer
  int64_t   pressUs;    // first sample of the stable press (button) / expiry time (timer)
  int64_t   confirmUs;  // time the debouncer confirmed the press
};

enum GameState : uint8_t { ST_READY, ST_OPEN, ST_CLOSING, ST_WINNER, ST_TIE, ST_TIMEOUT };
static const char *STATE_NAME[] = {"READY", "OPEN", "CLOSING", "WINNER", "TIE", "TIMEOUT"};

struct DisplayState {           // complete snapshot, so the display never reads game data
  GameState state;
  uint16_t  round;
  uint8_t   winnerMask;
  uint8_t   remainingS;
  uint16_t  scores[NUM_PLAYERS];
  uint32_t  decisionUs;         // confirm -> decision time of the last winner (for the OLED)
  int64_t   pressUs;            // != 0: measure press -> OLED latency for this snapshot
};

enum FeedbackType : uint8_t { FB_START, FB_WINNER, FB_TIE, FB_TIMEOUT, FB_RESET };
struct FeedbackCmd {
  FeedbackType type;
  uint8_t      mask;
  int64_t      pressUs;         // != 0: measure press -> LED latency
};

// Debounce state of one button (used only inside InputTask). Declared up here because the
// Arduino builder inserts function prototypes before the first function.
struct Debouncer {
  uint8_t pin;
  bool    pressed;     // debounced state
  uint8_t count;       // number of consecutive samples that differ from 'pressed'
  int64_t firstUs;     // time of the first sample of the current change
};

// ------------------------------- RTOS objects ----------------------------------------
QueueHandle_t     gameQueue     = nullptr;
QueueHandle_t     displayQueue  = nullptr;
QueueHandle_t     feedbackQueue = nullptr;
SemaphoreHandle_t logMutex      = nullptr;
TimerHandle_t     roundTimer    = nullptr;
TimerHandle_t     tickTimer     = nullptr;
TaskHandle_t inputTaskHandle = nullptr, gameTaskHandle = nullptr,
             feedbackTaskHandle = nullptr, displayTaskHandle = nullptr;

Adafruit_SSD1306 display(128, 64, &Wire, -1);   // used ONLY by DisplayTask

// ------------------------------- Statistics ------------------------------------------
// Every field has exactly one writer task (noted in the comment); 32-bit reads are
// atomic on the ESP32, so the console can read them without a lock.
struct Stats {
  volatile uint32_t scans, scanMaxPeriodUs, scanMaxExecUs, scanExecSumUs;   // InputTask
  volatile uint32_t gameQDrops;                                             // InputTask
  volatile uint32_t timerQDrops;                                            // timer svc
  volatile uint32_t gameQMaxUsed, events, ignoredPresses, feedbackQDrops;   // Controller
  volatile uint32_t lastDecisionUs, maxDecisionUs;                          // Controller
  volatile uint32_t lastPressToDecisionUs, maxPressToDecisionUs;            // Controller
  volatile uint32_t lastTimeoutUs, timeouts, timeoutMinUs, timeoutMaxUs;    // Controller
  volatile uint32_t lastLedUs, maxLedUs;                                    // Feedback
  volatile uint32_t lastOledUs, maxOledUs, lastDrawUs, maxDrawUs, draws;    // Display
  volatile uint32_t logTimeouts;                                            // any (approx.)
} stats = {};

static inline uint32_t elapsedUs(int64_t since) { return (uint32_t)(esp_timer_get_time() - since); }

// ------------------------------- Logging (shared UART) -------------------------------
// Serial0 is used by several tasks. Without the mutex, lines from different tasks can be
// mixed together. The text is formatted BEFORE taking the mutex, so the mutex is held only
// while the bytes are written. A task never waits for anything else while holding it.
void logf(const char *fmt, ...) {
  char line[160];
  int n = snprintf(line, sizeof(line), "[%7lu ms] ", (unsigned long)(esp_timer_get_time() / 1000));
  va_list args;
  va_start(args, fmt);
  vsnprintf(line + n, sizeof(line) - n, fmt, args);
  va_end(args);
  if (xSemaphoreTake(logMutex, pdMS_TO_TICKS(100)) == pdTRUE) {
    Serial0.println(line);
    xSemaphoreGive(logMutex);
  } else {
    stats.logTimeouts++;                       // never block forever on logging
  }
}

// =====================================================================================
//  Software timer callbacks (timer service task). Short and non-blocking: they only post
//  an event. The round number is stored as the timer ID so stale events can be detected.
// =====================================================================================
static void postTimerEvent(TimerHandle_t t, EventType type) {
  GameEvent ev = {};
  ev.type = type;
  ev.round = (uint16_t)(uintptr_t)pvTimerGetTimerID(t);
  ev.pressUs = ev.confirmUs = esp_timer_get_time();
  if (xQueueSend(gameQueue, &ev, 0) != pdTRUE) stats.timerQDrops++;   // never block here
}
void roundTimerCallback(TimerHandle_t t) { postTimerEvent(t, EVT_TIMEOUT); }
void tickTimerCallback(TimerHandle_t t)  { postTimerEvent(t, EVT_TICK); }

// =====================================================================================
//  InputTask - periodic 1 ms sampling with vTaskDelayUntil, debouncing, time stamps
// =====================================================================================
// Returns true once when a debounced PRESS is confirmed.
static bool updateDebouncer(Debouncer &d, int64_t now) {
  bool low = (digitalRead(d.pin) == LOW);          // active low (INPUT_PULLUP)
  if (low == d.pressed) { d.count = 0; return false; }
  if (d.count == 0) d.firstUs = now;               // a bounce restarts the count
  if (++d.count < DEBOUNCE_SAMPLES) return false;
  d.pressed = low;
  d.count = 0;
  return d.pressed;                                // report presses, not releases
}

static void sendInputEvent(EventType type, uint8_t mask, int64_t pressUs, int64_t confirmUs) {
  GameEvent ev = {type, mask, 0, pressUs, confirmUs};
  if (xQueueSend(gameQueue, &ev, 0) != pdTRUE) stats.gameQDrops++;    // never block here
}

void inputTask(void *) {
  Debouncer players[NUM_PLAYERS];
  for (uint8_t i = 0; i < NUM_PLAYERS; i++) players[i] = {PLAYER_BTN[i], false, 0, 0};
  Debouncer startBtn = {START_BTN, false, 0, 0};
  Debouncer resetBtn = {RESET_BTN, false, 0, 0};

  TickType_t lastWake = xTaskGetTickCount();
  int64_t prevScan = esp_timer_get_time();
  while (true) {
    vTaskDelayUntil(&lastWake, pdMS_TO_TICKS(SCAN_PERIOD_MS));   // fixed-rate sampling
    int64_t now = esp_timer_get_time();
    uint32_t period = (uint32_t)(now - prevScan);
    prevScan = now;
    if (stats.scans > 10 && period > stats.scanMaxPeriodUs) stats.scanMaxPeriodUs = period;

    // All four player buttons are sampled in the same scan. Presses confirmed in the same
    // scan cannot be ordered (1 ms resolution) and are sent together as one event (a tie).
    uint8_t mask = 0;
    int64_t firstPress = INT64_MAX;
    for (uint8_t i = 0; i < NUM_PLAYERS; i++) {
      if (updateDebouncer(players[i], now)) {
        mask |= (1 << i);
        if (players[i].firstUs < firstPress) firstPress = players[i].firstUs;
      }
    }
    if (mask) sendInputEvent(EVT_PRESS, mask, firstPress, now);
    if (updateDebouncer(startBtn, now)) sendInputEvent(EVT_START, 0, startBtn.firstUs, now);
    if (updateDebouncer(resetBtn, now)) sendInputEvent(EVT_RESET, 0, resetBtn.firstUs, now);

    uint32_t exec = elapsedUs(now);
    stats.scanExecSumUs += exec;
    if (exec > stats.scanMaxExecUs) stats.scanMaxExecUs = exec;
    stats.scans++;
  }
}

// =====================================================================================
//  GameControllerTask - the only task that reads or changes the game state
// =====================================================================================
static GameState state = ST_READY;            // owned by GameControllerTask only
static uint16_t  roundNo = 0;
static uint16_t  scores[NUM_PLAYERS] = {0};
static uint8_t   winnerMask = 0;
static int64_t   roundStartUs = 0, deadlineUs = 0;

static uint8_t remainingSeconds() {
  int64_t left = deadlineUs - esp_timer_get_time();
  if (left <= 0) return 0;
  return (uint8_t)((left + 999999) / 1000000);    // round up: 10..1
}

static void publishDisplay(int64_t pressUs = 0) {
  DisplayState s = {};
  s.state = state;
  s.round = roundNo;
  s.winnerMask = winnerMask;
  s.remainingS = (state == ST_OPEN) ? remainingSeconds() : 0;
  for (uint8_t i = 0; i < NUM_PLAYERS; i++) s.scores[i] = scores[i];
  s.decisionUs = stats.lastDecisionUs;
  s.pressUs = pressUs;
  xQueueOverwrite(displayQueue, &s);              // mailbox: never blocks, keeps newest
}

static void sendFeedback(FeedbackType type, uint8_t mask, int64_t pressUs = 0) {
  FeedbackCmd c = {type, mask, pressUs};
  if (xQueueSend(feedbackQueue, &c, 0) != pdTRUE) stats.feedbackQDrops++;
}

static void stopRoundTimers() {
  xTimerStop(roundTimer, pdMS_TO_TICKS(10));
  xTimerStop(tickTimer, pdMS_TO_TICKS(10));
}

static uint8_t lowestPlayer(uint8_t mask) {
  for (uint8_t i = 0; i < NUM_PLAYERS; i++) if (mask & (1 << i)) return i;
  return 0;
}

static void maskText(uint8_t mask, char *out, size_t len) {
  out[0] = 0;
  for (uint8_t i = 0; i < NUM_PLAYERS; i++)
    if (mask & (1 << i)) {
      size_t n = strlen(out);
      snprintf(out + n, len - n, "%sP%u", n ? "+" : "", i + 1);
    }
}

static void startRound() {
  roundNo++;
  winnerMask = 0;
  vTimerSetTimerID(roundTimer, (void *)(uintptr_t)roundNo);
  vTimerSetTimerID(tickTimer, (void *)(uintptr_t)roundNo);
  roundStartUs = esp_timer_get_time();
  deadlineUs = roundStartUs + (int64_t)ANSWER_WINDOW_MS * 1000;
  if (xTimerStart(roundTimer, pdMS_TO_TICKS(10)) != pdPASS ||
      xTimerStart(tickTimer, pdMS_TO_TICKS(10)) != pdPASS) {
    stopRoundTimers();
    roundNo--;
    logf("ERROR: timer command queue full, round not started");
    return;
  }
  state = ST_OPEN;
  sendFeedback(FB_START, 0);
  publishDisplay();
  logf("START round %u: answer window %lu ms open", roundNo, (unsigned long)ANSWER_WINDOW_MS);
}

static void declareResult(const GameEvent &ev, uint8_t mask) {
  stopRoundTimers();
  uint32_t decision = elapsedUs(ev.confirmUs);            // confirm -> decision
  uint32_t total    = elapsedUs(ev.pressUs);              // first stable sample -> decision
  stats.lastDecisionUs = decision;
  if (decision > stats.maxDecisionUs) stats.maxDecisionUs = decision;
  stats.lastPressToDecisionUs = total;
  if (total > stats.maxPressToDecisionUs) stats.maxPressToDecisionUs = total;

  char who[24];
  maskText(mask, who, sizeof(who));
  winnerMask = mask;
  if (__builtin_popcount(mask) == 1) {
    state = ST_WINNER;
    scores[lowestPlayer(mask)]++;
    sendFeedback(FB_WINNER, mask, ev.pressUs);
    publishDisplay(ev.pressUs);
    logf("WINNER round %u: %s pressed at +%lu ms (decision %lu us after confirm)", roundNo, who,
         (unsigned long)((ev.pressUs - roundStartUs) / 1000), (unsigned long)decision);
  } else {
    state = ST_TIE;                                   // same 1 ms scan: no fair order
    sendFeedback(FB_TIE, mask, ev.pressUs);
    publishDisplay(ev.pressUs);
    logf("TIE round %u: %s confirmed in the same 1 ms scan, no point given", roundNo, who);
  }
  logf("Scores: P1=%u P2=%u P3=%u P4=%u", scores[0], scores[1], scores[2], scores[3]);
}

static void finishTimeout() {
  state = ST_TIMEOUT;
  winnerMask = 0;
  sendFeedback(FB_TIMEOUT, 0);
  publishDisplay();
  logf("TIMEOUT round %u: no response in %lu ms (timer measured %lu.%03lu ms)", roundNo,
       (unsigned long)ANSWER_WINDOW_MS, (unsigned long)(stats.lastTimeoutUs / 1000),
       (unsigned long)(stats.lastTimeoutUs % 1000));
}

static void resetGame() {
  stopRoundTimers();
  bool midRound = (state == ST_OPEN || state == ST_CLOSING);
  state = ST_READY;
  roundNo = 0;
  winnerMask = 0;
  for (uint8_t i = 0; i < NUM_PLAYERS; i++) scores[i] = 0;
  sendFeedback(FB_RESET, 0);
  publishDisplay();
  logf("RESET%s: scores cleared, waiting for START", midRound ? " (round aborted)" : "");
}

static void logIgnored(const GameEvent &ev, const char *why) {
  stats.ignoredPresses++;
  char who[24];
  maskText(ev.mask, who, sizeof(who));
  logf("Press %s ignored: %s (state %s)", who, why, STATE_NAME[state]);
}

void gameControllerTask(void *) {
  GameEvent ev;
  while (true) {
    // In CLOSING the task waits only until the grace period ends; otherwise it sleeps
    // until an event arrives (no polling, no CPU use while idle).
    TickType_t wait = portMAX_DELAY;
    if (state == ST_CLOSING) {
      int64_t left = deadlineUs + (int64_t)GRACE_MS * 1000 - esp_timer_get_time();
      wait = left > 0 ? pdMS_TO_TICKS((left + 999) / 1000) : 0;
    }
    if (xQueueReceive(gameQueue, &ev, wait) != pdTRUE) {
      if (state == ST_CLOSING) finishTimeout();    // grace period over, nobody pressed in time
      continue;
    }
    stats.events++;
    uint32_t used = uxQueueMessagesWaiting(gameQueue) + 1;   // incl. the one just taken
    if (used > stats.gameQMaxUsed) stats.gameQMaxUsed = used;

    switch (ev.type) {
      case EVT_START:
        if (state == ST_OPEN || state == ST_CLOSING) logf("START ignored: round %u is running", roundNo);
        else startRound();
        break;

      case EVT_RESET:
        resetGame();
        break;

      case EVT_PRESS:
        if (state == ST_OPEN) {
          declareResult(ev, ev.mask);
        } else if (state == ST_CLOSING && ev.pressUs < deadlineUs) {
          // Pressed before the deadline, but the 5 ms debounce confirmed it after the timer
          // fired. The press time decides, so this is still a valid (first) answer.
          logf("Press started %lu us before the deadline -> accepted",
               (unsigned long)(deadlineUs - ev.pressUs));
          declareResult(ev, ev.mask);
        } else if (state == ST_READY) {
          logIgnored(ev, "no question open, press START first");
        } else {
          logIgnored(ev, "round already decided / too late");
        }
        break;

      case EVT_TICK:
        if (state == ST_OPEN && ev.round == roundNo) publishDisplay();
        break;

      case EVT_TIMEOUT:
        if (state == ST_OPEN && ev.round == roundNo) {
          uint32_t measured = (uint32_t)(ev.pressUs - roundStartUs);
          stats.lastTimeoutUs = measured;
          stats.timeouts++;
          if (stats.timeoutMinUs == 0 || measured < stats.timeoutMinUs) stats.timeoutMinUs = measured;
          if (measured > stats.timeoutMaxUs) stats.timeoutMaxUs = measured;
          xTimerStop(tickTimer, pdMS_TO_TICKS(10));
          state = ST_CLOSING;                      // wait GRACE_MS for presses still in debounce
        } else {
          logf("Stale timer event (round %u) ignored", ev.round);
        }
        break;

      case EVT_TEST:
        break;                                     // only counted (queue overflow test)
    }
  }
}

// =====================================================================================
//  FeedbackTask - the only task that drives the LEDs and the buzzer
// =====================================================================================
static void setLeds(uint8_t mask) {
  for (uint8_t i = 0; i < NUM_PLAYERS; i++) digitalWrite(PLAYER_LED[i], (mask >> i) & 1);
}
static void buzz(uint32_t freq) { ledcWriteTone(BUZZER_PIN, freq); }   // 0 = silent

// Waits for a pattern step. Returns true if a NEW command arrived, so the current pattern
// is abandoned at once (e.g. RESET during the winner melody) instead of finishing first.
static bool waitOrAbort(uint32_t ms) {
  FeedbackCmd next;
  return xQueuePeek(feedbackQueue, &next, pdMS_TO_TICKS(ms)) == pdTRUE;
}

static void playPattern(const FeedbackCmd &c) {
  switch (c.type) {
    case FB_START:
      setLeds(0);
      buzz(1200); if (waitOrAbort(80)) break;
      break;
    case FB_WINNER:
      setLeds(c.mask);                              // LED first: the important signal
      if (c.pressUs) {
        stats.lastLedUs = elapsedUs(c.pressUs);
        if (stats.lastLedUs > stats.maxLedUs) stats.maxLedUs = stats.lastLedUs;
      }
      buzz(1800); if (waitOrAbort(150)) break;
      buzz(0);    if (waitOrAbort(50))  break;
      buzz(2400); if (waitOrAbort(200)) break;
      break;                                        // winner LED stays on
    case FB_TIE:
      for (int k = 0; k < 3; k++) {
        setLeds(c.mask); buzz(900); if (waitOrAbort(150)) return buzz(0);
        setLeds(0);      buzz(0);   if (waitOrAbort(150)) return;
      }
      setLeds(c.mask);
      break;
    case FB_TIMEOUT:
      for (int k = 0; k < 2; k++) {
        setLeds(0x0F); buzz(300); if (waitOrAbort(200)) return buzz(0);
        setLeds(0);    buzz(0);   if (waitOrAbort(200)) return;
      }
      break;
    case FB_RESET:
      setLeds(0);
      buzz(600); if (waitOrAbort(60)) break;
      buzz(400); if (waitOrAbort(60)) break;
      break;
  }
  buzz(0);
}

void feedbackTask(void *) {
  for (uint8_t i = 0; i < NUM_PLAYERS; i++) { pinMode(PLAYER_LED[i], OUTPUT); digitalWrite(PLAYER_LED[i], LOW); }
  ledcAttach(BUZZER_PIN, 2000, 8);
  buzz(0);
  FeedbackCmd c;
  while (true) {
    if (xQueueReceive(feedbackQueue, &c, portMAX_DELAY) == pdTRUE) playPattern(c);
  }
}

// =====================================================================================
//  DisplayTask - the only task that uses the OLED (and the I2C bus)
// =====================================================================================
static void drawState(const DisplayState &s) {
  char line[32];
  display.clearDisplay();
  display.setTextColor(SSD1306_WHITE);
  display.setTextSize(1);
  display.setCursor(0, 0);
  snprintf(line, sizeof(line), "QUIZ BUZZER  Round %u", s.round);
  display.print(line);
  display.drawFastHLine(0, 10, 128, SSD1306_WHITE);

  display.setCursor(0, 16);
  display.setTextSize(2);
  switch (s.state) {
    case ST_READY:   display.print("READY");   break;
    case ST_OPEN:    snprintf(line, sizeof(line), "GO! %2us", s.remainingS); display.print(line); break;
    case ST_CLOSING: display.print("GO!  0s"); break;
    case ST_WINNER:  snprintf(line, sizeof(line), "P%u FIRST!", lowestPlayer(s.winnerMask) + 1); display.print(line); break;
    case ST_TIE: {
      char who[24];
      maskText(s.winnerMask, who, sizeof(who));
      snprintf(line, sizeof(line), "TIE %s", who);
      if (strlen(line) > 10) display.setTextSize(1);
      display.print(line);
      break;
    }
    case ST_TIMEOUT: display.print("TIME UP"); break;
  }

  display.setTextSize(1);
  display.setCursor(0, 38);
  switch (s.state) {
    case ST_READY:   display.print("Press START"); break;
    case ST_OPEN:    display.print("Buzz now!"); break;
    case ST_WINNER:  snprintf(line, sizeof(line), "decided %lu us", (unsigned long)s.decisionUs); display.print(line); break;
    case ST_TIE:     display.print("Same 1 ms scan"); break;
    default:         display.print("START = next round"); break;
  }
  display.setCursor(0, 54);
  snprintf(line, sizeof(line), "%u  %u  %u  %u", s.scores[0], s.scores[1], s.scores[2], s.scores[3]);
  display.print("Sc ");
  display.print(line);
  display.display();
}

void displayTask(void *) {
  Wire.begin(OLED_SDA, OLED_SCL);
  Wire.setClock(400000);                              // 400 kHz: full frame ~25 ms
  bool oledOk = display.begin(SSD1306_SWITCHCAPVCC, OLED_ADDR);
  if (!oledOk) logf("ERROR: SSD1306 not found at 0x3C - game continues with LEDs only");

  DisplayState s;
  while (true) {
    if (xQueueReceive(displayQueue, &s, portMAX_DELAY) != pdTRUE || !oledOk) continue;
    int64_t t0 = esp_timer_get_time();
    drawState(s);
    uint32_t draw = elapsedUs(t0);
    stats.lastDrawUs = draw;
    if (draw > stats.maxDrawUs) stats.maxDrawUs = draw;
    stats.draws++;
    if (s.pressUs) {
      stats.lastOledUs = elapsedUs(s.pressUs);
      if (stats.lastOledUs > stats.maxOledUs) stats.maxOledUs = stats.lastOledUs;
    }
  }
}

// =====================================================================================
//  Console (Arduino loopTask, priority 1) - statistics and the queue overflow test
// =====================================================================================
static void printStack(const char *name, TaskHandle_t h) {
  logf("  stack %-10s min free %5u bytes", name, (unsigned)uxTaskGetStackHighWaterMark(h));
}

static void printStats() {
  uint32_t scans = stats.scans ? stats.scans : 1;
  logf("---- statistics (measured in this run) ----");
  logf("  rounds %u, scores P1=%u P2=%u P3=%u P4=%u, state %s", roundNo, scores[0], scores[1],
       scores[2], scores[3], STATE_NAME[state]);
  logf("  InputTask: %lu scans, max period %lu us, exec avg %lu us max %lu us (CPU ~%lu.%02lu %%)",
       (unsigned long)stats.scans, (unsigned long)stats.scanMaxPeriodUs,
       (unsigned long)(stats.scanExecSumUs / scans), (unsigned long)stats.scanMaxExecUs,
       (unsigned long)(stats.scanExecSumUs / (scans * 10)), (unsigned long)((stats.scanExecSumUs * 10 / scans) % 100));
  logf("  gameQueue: max used %lu/%u, input drops %lu, timer drops %lu, events %lu, ignored presses %lu",
       (unsigned long)stats.gameQMaxUsed, (unsigned)GAME_Q_LEN, (unsigned long)stats.gameQDrops,
       (unsigned long)stats.timerQDrops, (unsigned long)stats.events, (unsigned long)stats.ignoredPresses);
  logf("  feedbackQueue drops %lu, log mutex timeouts %lu", (unsigned long)stats.feedbackQDrops,
       (unsigned long)stats.logTimeouts);
  logf("  latency confirm->decision last %lu us max %lu us", (unsigned long)stats.lastDecisionUs,
       (unsigned long)stats.maxDecisionUs);
  logf("  latency press->decision   last %lu us max %lu us (includes 5 ms debounce)",
       (unsigned long)stats.lastPressToDecisionUs, (unsigned long)stats.maxPressToDecisionUs);
  logf("  latency press->LED        last %lu us max %lu us", (unsigned long)stats.lastLedUs,
       (unsigned long)stats.maxLedUs);
  logf("  latency press->OLED done  last %lu us max %lu us, OLED frame last %lu us max %lu us (%lu frames)",
       (unsigned long)stats.lastOledUs, (unsigned long)stats.maxOledUs, (unsigned long)stats.lastDrawUs,
       (unsigned long)stats.maxDrawUs, (unsigned long)stats.draws);
  logf("  timeout timer: %lu timeouts, min %lu us, max %lu us (nominal %lu000 us)",
       (unsigned long)stats.timeouts, (unsigned long)stats.timeoutMinUs, (unsigned long)stats.timeoutMaxUs,
       (unsigned long)ANSWER_WINDOW_MS);
  printStack("Input", inputTaskHandle);
  printStack("Game", gameTaskHandle);
  printStack("Feedback", feedbackTaskHandle);
  printStack("Display", displayTaskHandle);
  printStack("loop", nullptr);
  logf("  free heap %lu bytes (min ever %lu)", (unsigned long)ESP.getFreeHeap(),
       (unsigned long)ESP.getMinFreeHeap());
}

// Test only: a producer with a HIGHER priority than the GameController sends a burst of
// 40 events without blocking. The controller cannot run in between, so the 16-slot queue
// fills and the remaining sends fail immediately (they are counted, nothing blocks).
static void queueOverflowTest() {
  const int BURST = 40;
  UBaseType_t oldPrio = uxTaskPriorityGet(nullptr);
  vTaskPrioritySet(nullptr, 6);
  int ok = 0, full = 0;
  GameEvent ev = {EVT_TEST, 0, 0, esp_timer_get_time(), esp_timer_get_time()};
  for (int i = 0; i < BURST; i++) {
    if (xQueueSend(gameQueue, &ev, 0) == pdTRUE) ok++; else full++;
  }
  vTaskPrioritySet(nullptr, oldPrio);     // controller runs now and drains the queue
  vTaskDelay(pdMS_TO_TICKS(20));
  logf("OVERFLOW TEST: burst %d -> accepted %d, rejected (queue full) %d, queue now %u",
       BURST, ok, full, (unsigned)uxQueueMessagesWaiting(gameQueue));
}

static void printHelp() {
  logf("Buttons: P1..P4 = players, START = new question (10 s), RESET = clear game");
  logf("Console: h = help, s = statistics, o = queue overflow test");
}

static void fatal(const char *msg) {
  Serial0.println(msg);
  while (true) vTaskDelay(pdMS_TO_TICKS(1000));
}

void setup() {
  Serial0.begin(115200);
  delay(200);                                       // only once at boot, before the RTOS work
  Serial0.println();
  Serial0.println("Quiz Buzzer System - ESP32-S3 + FreeRTOS");

  for (uint8_t i = 0; i < NUM_PLAYERS; i++) pinMode(PLAYER_BTN[i], INPUT_PULLUP);
  pinMode(START_BTN, INPUT_PULLUP);
  pinMode(RESET_BTN, INPUT_PULLUP);

  logMutex      = xSemaphoreCreateMutex();
  gameQueue     = xQueueCreate(GAME_Q_LEN, sizeof(GameEvent));
  displayQueue  = xQueueCreate(1, sizeof(DisplayState));
  feedbackQueue = xQueueCreate(FEEDBACK_Q_LEN, sizeof(FeedbackCmd));
  roundTimer = xTimerCreate("round", pdMS_TO_TICKS(ANSWER_WINDOW_MS), pdFALSE, nullptr, roundTimerCallback);
  tickTimer  = xTimerCreate("tick", pdMS_TO_TICKS(TICK_MS), pdTRUE, nullptr, tickTimerCallback);
  if (!logMutex || !gameQueue || !displayQueue || !feedbackQueue || !roundTimer || !tickTimer)
    fatal("ERROR: could not create RTOS objects");

  // Consumers first, producers last: the InputTask starts only when its queue has a reader.
  if (xTaskCreatePinnedToCore(displayTask, "Display", 4096, nullptr, 2, &displayTaskHandle, APP_CORE) != pdPASS ||
      xTaskCreatePinnedToCore(feedbackTask, "Feedback", 3072, nullptr, 3, &feedbackTaskHandle, APP_CORE) != pdPASS ||
      xTaskCreatePinnedToCore(gameControllerTask, "Game", 4096, nullptr, 4, &gameTaskHandle, APP_CORE) != pdPASS ||
      xTaskCreatePinnedToCore(inputTask, "Input", 3072, nullptr, 5, &inputTaskHandle, APP_CORE) != pdPASS)
    fatal("ERROR: task creation failed");

  TaskHandle_t timerTask = xTimerGetTimerDaemonTaskHandle();
  logf("Tasks: Input p5, Game p4, Feedback p3, Display p2, loop p%u (core %d); timer service p%u core %d",
       (unsigned)uxTaskPriorityGet(nullptr), xPortGetCoreID(), (unsigned)uxTaskPriorityGet(timerTask),
       (int)xTaskGetCoreID(timerTask));
  logf("Tick rate %u Hz, scan %lu ms, debounce %u samples, answer window %lu ms",
       (unsigned)configTICK_RATE_HZ, (unsigned long)SCAN_PERIOD_MS, DEBOUNCE_SAMPLES,
       (unsigned long)ANSWER_WINDOW_MS);
  publishDisplay();                                   // first READY screen
  printHelp();
}

void loop() {
  while (Serial0.available() > 0) {
    char c = (char)Serial0.read();
    if (c == 's') printStats();
    else if (c == 'o') queueOverflowTest();
    else if (c == 'h') printHelp();
  }
  vTaskDelay(pdMS_TO_TICKS(50));                      // console needs no faster response
}
