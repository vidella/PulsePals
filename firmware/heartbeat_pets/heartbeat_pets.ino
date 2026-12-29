// BT21 Coder Care Pets
// ESP32 + MAX30102 + 0.96" SSD1306 OLED (128x64, I2C). Nothing else.
// The only button is the BOOT button that is already on the ESP32 board (GPIO0).
// A BT21 pet looks after you while you code:
//   - break reminders (eyes, stretch, walk, water, squats, breathe, heart check)
//   - stress check from your heart rate (learns YOUR calm level)
//   - breathing trainer (watch your heart rate settle)
//   - pomodoro 25/5 (15 after every 4th)
//   - stats that survive power-off
// Not a medical device. The sensor is a hobby sensor: use it for trends, not diagnosis.
//
// Wiring (3.3V only):
//   OLED      VCC -> 3V3   GND -> GND   SDA -> D21   SCL -> D22
//   MAX30102  VIN -> 3V3   GND -> GND   SDA -> D21   SCL -> D22
//
// Controls (one button, the BOOT button on the ESP32): TAP = next / later, HOLD (1 s) = select / go back.
// Hands-free: put your finger on the sensor for a stress check. Break reminders start by themselves.

#include <Arduino.h>
#include <Wire.h>
#include <Preferences.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include "MAX30105.h"
#include "pets.h"

#define SDA_PIN 21
#define SCL_PIN 22
#define OLED_ADDR 0x3C
#define BTN_PIN 0          // the BOOT button on the ESP32 board

// Types are declared up here on purpose: Arduino IDE adds function prototypes above the first function.
#define EV_NONE 0
#define EV_TAP  1
#define EV_HOLD 2
enum Screen { S_HOME, S_MENU, S_POMO, S_BREATH, S_CHECK, S_ALERT, S_BREAK, S_RESULT, S_STATS };

// Set to 1 to test quickly: minutes become seconds and short timers run 10x faster.
#ifndef DEMO_FAST
#define DEMO_FAST 0
#endif

static const unsigned long MIN_MS = DEMO_FAST ? 1000UL : 60000UL;
static const unsigned long SEC_MS = DEMO_FAST ? 100UL : 1000UL;
static const unsigned long BREAK_EVERY = 30 * MIN_MS;   // reminder interval
static const unsigned long SNOOZE_MS   = 5 * MIN_MS;
static const unsigned long POMO_WORK   = 25 * MIN_MS;
static const unsigned long POMO_SHORT  = 5 * MIN_MS;
static const unsigned long POMO_LONG   = 15 * MIN_MS;
static const unsigned long CHECK_MS    = 20000UL;       // stress check length (20 s, needs real beats)
static const unsigned long BREATH_IN = 4000, BREATH_HOLD = 4000, BREATH_OUT = 6000;
static const int BREATH_CYCLES = 6;                      // about 84 seconds

static const long FINGER_THRESHOLD = 30000;
static const int  FAST_BPM = 100;
static const int  MIN_BPM = 40, MAX_BPM = 180;
static const unsigned long BEAT_POSE_MS = 220;
static const unsigned long FRAME_MS = 70;
static const int AVG_N = 5;

Adafruit_SSD1306 oled(128, 64, &Wire, -1);
MAX30105 sensor;
Preferences prefs;

// ---------- heart sensor ----------
int  petIndex = 0;
bool fingerOn = false;
unsigned long fingerLostAt = 0, fingerSince = 0, lastBeat = 0, beatPoseUntil = 0, lastFrame = 0;
float bpmHistory[AVG_N];
int   bpmCount = 0, bpmPos = 0, bpmShown = 0;
long  lastIr = 0;
uint8_t ledPower = 0x1F;        // sensor LED brightness (the code dims it by itself if the signal clips)

// stress-check accumulator (filled by addBpm while a check is measuring)
bool  chkCollect = false;
float chkSum = 0;
int   chkN = 0;

void addBpm(float v) {
  bpmHistory[bpmPos] = v;
  bpmPos = (bpmPos + 1) % AVG_N;
  if (bpmCount < AVG_N) bpmCount++;
  float sum = 0;
  for (int i = 0; i < bpmCount; i++) sum += bpmHistory[i];
  bpmShown = (int)(sum / bpmCount + 0.5f);
  if (chkCollect) { chkSum += v; chkN++; }
}

void resetMeasurement() { bpmCount = 0; bpmPos = 0; bpmShown = 0; lastBeat = 0; }
bool measuring() { return fingerOn && bpmCount < 3; }
void nextPet() { petIndex = (petIndex + 1) % PET_COUNT; prefs.putInt("pet", petIndex); }   // remembered after power-off

// ---------- own heart-rate detector ----------
// The library's checkForBeat() only accepts a pulse height of 20..1000 counts, so with the wrong
// LED brightness or finger pressure it never fires. This one adapts to any signal size:
//  - beats (for the bounce animation) = upward crossings of the cleaned signal
//  - BPM = autocorrelation of the last 5 seconds (robust against noise and the double hump of a pulse)
static const unsigned long SAMPLE_MS = 10;      // 400 samples/s averaged by 4 = 100 samples/s
static const int BUF_N = 500;                   // 5 seconds
float dcEst = 0, dcEst2 = 0, lpS = 0, env = 0, periodSamples = 0;
float sigBuf[BUF_N];
int bufPos = 0, bufCount = 0;
bool armed = false;
unsigned long sampleIdx = 0, lastBeatIdx = 0, lastEstIdx = 0;

bool detectBeat(long ir) {
  sampleIdx++;
  float x = (float)ir;
  if (dcEst == 0) dcEst = x;
  dcEst += (x - dcEst) * 0.04f;                  // remove the slow baseline (finger pressure, breathing) ...
  float h1 = x - dcEst;
  dcEst2 += (h1 - dcEst2) * 0.04f;               // ... twice, so slow drift can't hide the pulse
  float hp = h1 - dcEst2;
  lpS += (hp - lpS) * 0.3f;                      // smooth out noise
  sigBuf[bufPos] = lpS;
  bufPos = (bufPos + 1) % BUF_N;
  if (bufCount < BUF_N) bufCount++;
  float a = lpS < 0 ? -lpS : lpS;
  env = a > env ? a : env * 0.995f;              // pulse height, forgets slowly
  if (env < 12.0f) return false;                 // too weak: nothing to detect
  if (lpS < -0.15f * env) armed = true;          // wait for the signal to go clearly low first
  unsigned long gap = 35;                        // at least 350 ms apart ...
  if (periodSamples > 0) { unsigned long g = (unsigned long)(periodSamples * 0.65f); if (g > gap) gap = g; }  // ... or 65% of your beat length
  if (armed && lpS > 0.35f * env && sampleIdx - lastBeatIdx > gap) {
    armed = false;
    return true;
  }
  return false;
}

// BPM from the last seconds of signal, or 0 if there is no clear pulse yet
float estimateBpm() {
  int n = bufCount;
  if (n < 400) return 0;
  static float v[BUF_N];
  static float r[160];
  for (int i = 0; i < n; i++) v[i] = sigBuf[(bufPos - n + i + BUF_N) % BUF_N];
  float e0 = 0;
  for (int i = 0; i < n; i++) e0 += v[i] * v[i];
  e0 /= n;
  if (e0 < 4.0f) return 0;
  for (int lag = 28; lag <= 152; lag++) {        // 395 ... 40 BPM
    float sum = 0;
    for (int i = lag; i < n; i++) sum += v[i] * v[i - lag];
    r[lag] = sum / (n - lag) / e0;
  }
  float rmax = 0;
  for (int lag = 30; lag <= 150; lag++) if (r[lag] > rmax) rmax = r[lag];
  if (rmax < 0.3f) return 0;                     // no clear rhythm
  for (int lag = 30; lag <= 150; lag++) {        // first strong repeat = one heartbeat
    if (r[lag] >= 0.85f * rmax && r[lag] >= r[lag - 1] && r[lag] >= r[lag + 1]) {
      float den = r[lag - 1] - 2 * r[lag] + r[lag + 1];
      float d = den != 0 ? 0.5f * (r[lag - 1] - r[lag + 1]) / den : 0;
      float lagf = lag + d;
      periodSamples = lagf;
      return 60.0f * (1000.0f / SAMPLE_MS) / lagf;
    }
  }
  return 0;
}

void resetDetector() { dcEst = 0; dcEst2 = 0; lpS = 0; env = 0; armed = false; bufCount = 0; bufPos = 0; periodSamples = 0; }

void handleSample(long ir) {
  lastIr = ir;
  unsigned long now = millis();
  if (ir < FINGER_THRESHOLD) {
    if (fingerOn && now - fingerLostAt > 1200) {
      fingerOn = false; resetMeasurement(); resetDetector();
      if (ledPower != 0x1F) { ledPower = 0x1F; sensor.setPulseAmplitudeIR(ledPower); sensor.setPulseAmplitudeRed(ledPower); }   // undo auto-dimming
    }
    return;
  }
  fingerLostAt = now;
  if (!fingerOn) { fingerOn = true; fingerSince = now; resetMeasurement(); }
  if (detectBeat(ir)) {
    lastBeat = now;
    lastBeatIdx = sampleIdx;
    beatPoseUntil = now + BEAT_POSE_MS;
  }
  if (sampleIdx - lastEstIdx >= 100) {           // a new BPM estimate every second
    lastEstIdx = sampleIdx;
    float bpm = estimateBpm();
    bool plausible = bpm >= MIN_BPM && bpm <= MAX_BPM;
    static int jumpRun = 0;
    if (plausible && bpmCount >= 3 && (bpm > bpmShown * 1.4f || bpm < bpmShown * 0.6f)) {
      if (++jumpRun < 4) plausible = false;      // ignore a one-off wild jump, but believe it if it keeps happening
    } else jumpRun = 0;
    if (plausible) {
      if (jumpRun >= 4) { resetMeasurement(); jumpRun = 0; }   // your heart rate really changed: start the average fresh
      addBpm(bpm);
    }
  }
}

// ---------- one-button input (BOOT button, GPIO0, pressed = LOW) ----------

int readInput() {
  static bool down = false, fired = false;
  static unsigned long since = 0;
  int ev = EV_NONE;
  unsigned long now = millis();
  bool t = digitalRead(BTN_PIN) == LOW;
  if (t && !down) { down = true; fired = false; since = now; }
  else if (t && down && !fired && now - since >= 800) { fired = true; ev = EV_HOLD; }
  else if (!t && down) {
    down = false;
    if (!fired && now - since >= 40) ev = EV_TAP;
  }
  return ev;
}

// ---------- app state ----------
Screen screen = S_HOME;

unsigned long lastBreakAt = 0, flashUntil = 0;
int menuSel = 0, snoozes = 0;

// saved stats
int stBreaks = 0, stPomos = 0, stChecks = 0, stBase = 0, stCalib = 0, stLast = 0;

void saveStats() {
  prefs.putInt("breaks", stBreaks); prefs.putInt("pomos", stPomos);
  prefs.putInt("checks", stChecks); prefs.putInt("base", stBase);
  prefs.putInt("calib", stCalib);   prefs.putInt("last", stLast);
}

// break activities: kind 0 = timed, 1 = breathing, 2 = heart check
struct Act { const char *l1, *l2; int secs; int kind; };
const Act ACTS[] = {
  { "Look far away", "20 seconds",  20, 0 },
  { "Stand up and", "stretch",      60, 0 },
  { "Go for a",     "short walk",  180, 0 },
  { "Drink a big",  "glass water",  30, 0 },
  { "10 squats or", "push-ups",     60, 0 },
  { "Breathe",      "1 minute",      0, 1 },
  { "Wrists, neck", "and back",     60, 0 },
  { "Heart check",  "finger on",     0, 2 },
};
const int ACT_N = sizeof(ACTS) / sizeof(ACTS[0]);
const int WALK_ACT = 2;
int actIdx = 0, curAct = 0;
unsigned long actEnd = 0;

// result card
char rl[3][16];
int rPose = 0, rAction = 0;
unsigned long rUntil = 0, rAutoAt = 0, alertSince = 0, noFingerSince = 0;
bool fingerArmed = true;

// pomodoro
int pPhase = 0, pCount = 0;      // 0 work, 1 short break, 2 long break
unsigned long pEnd = 0, pRemain = 0;
bool pPaused = false;

// breathing
unsigned long breathStart = 0;
int breathStartBpm = 0;

// check
int chkPhase = 0;                // 0 waiting for finger, 1 measuring
unsigned long chkStart = 0;

void goHome() {
  screen = S_HOME;
  chkCollect = false;
  unsigned long now = millis();
  // if a break is due and was not taken, snooze instead of nagging instantly
  if (now - lastBreakAt >= BREAK_EVERY) lastBreakAt = now - BREAK_EVERY + SNOOZE_MS;
}

void creditBreak() {
  unsigned long now = millis();
  if (now - lastBreakAt < 30 * SEC_MS && stBreaks > 0) return;   // already credited just now
  stBreaks++;
  lastBreakAt = now;
  snoozes = 0;
  saveStats();
}

void showResult(int pose, const char *a, const char *b, const char *c, int action) {
  strncpy(rl[0], a, 15); rl[0][15] = 0;
  strncpy(rl[1], b, 15); rl[1][15] = 0;
  strncpy(rl[2], c, 15); rl[2][15] = 0;
  rPose = pose; rAction = action;
  rUntil = millis() + (action ? 60000UL : 9000UL);
  rAutoAt = millis() + 8000UL;       // hands-free: the suggestion starts by itself
  screen = S_RESULT;
}

void raiseAlert() { screen = S_ALERT; alertSince = millis(); }

void startBreath() { screen = S_BREATH; breathStart = millis(); breathStartBpm = 0; }
void startCheck()  { screen = S_CHECK; chkPhase = 0; chkCollect = false; noFingerSince = 0; }

void startActivity(int idx) {
  curAct = idx;
  const Act &a = ACTS[idx];
  if (a.kind == 1) startBreath();
  else if (a.kind == 2) startCheck();
  else { screen = S_BREAK; actEnd = millis() + a.secs * SEC_MS; }
}

void startPomo() {
  screen = S_POMO; pPhase = 0; pCount = 0; pPaused = false;
  pEnd = millis() + POMO_WORK;
}

void finishCheck() {
  chkCollect = false;
  if (chkN < 6) { showResult(0, "Not enough", "beats. Try", "again, still", 0); return; }
  int bpm = (int)(chkSum / chkN + 0.5f);
  stLast = bpm; stChecks++;
  int verdict;                       // 0 calm, 1 tense, 2 stressed
  bool learning = (stCalib < 3 || stBase == 0);
  if (learning) {
    verdict = bpm > 100 ? 2 : (bpm > 85 ? 1 : 0);
    if (bpm <= 100) { stBase = stBase ? (stBase * stCalib + bpm) / (stCalib + 1) : bpm; stCalib++; }
  } else {
    int d = bpm - stBase;
    verdict = (bpm > 100 || d > 18) ? 2 : (d > 9 ? 1 : 0);
    if (d <= 5 && d >= -15) stBase = (stBase * 9 + bpm + 5) / 10;   // slowly follow your calm level
  }
  saveStats();
  creditBreak();
  char b[16], c[16];
  snprintf(b, sizeof b, "%d BPM", bpm);
  if (verdict == 0) {
    if (learning) snprintf(c, sizeof c, "learning %d/3", stCalib); else snprintf(c, sizeof c, "keep going!");
    showResult(1, "CALM :)", b, c, 0);
  } else if (verdict == 1) {
    showResult(0, "A bit tense", b, "breathe 1 min?", 1);
  } else {
    showResult(2, "STRESSED!", b, "take a break", 2);
  }
}

// ---------- drawing ----------
void txtSize(int x, int y, const char *s, int size) {
  oled.setTextSize(size); oled.setCursor(x, y); oled.print(s);
}
void txt(int x, int y, const char *s) { txtSize(x, y, s, 1); }
void txtNum(int x, int y, long v, int size) {
  oled.setTextSize(size); oled.setCursor(x, y); oled.print(v);
}

// pet on the left with beat bounce + hearts when the sensor sees a pulse
void petBeat(int basePose) {
  unsigned long now = millis();
  bool beating = fingerOn && now < beatPoseUntil;
  int pose = basePose;
  if (beating && basePose != 2) pose = 1;
  int lift = beating ? (int)((beatPoseUntil - now) * 4 / BEAT_POSE_MS) : ((now / 500) % 2 ? 1 : 0);
  const int px = 4, py = 17;
  oled.drawBitmap(px, py - lift, PET_FRAMES[petIndex][pose], PET_W, PET_H, SSD1306_WHITE);
  if (beating) {
    unsigned long age = BEAT_POSE_MS - (beatPoseUntil - now);
    oled.setTextSize(1);
    oled.setCursor(px + PET_W - 4, py - 2 - (int)(age / 40)); oled.write(3);
    if (age > 70) { oled.setCursor(px + 2, py + 2 - (int)((age - 70) / 40)); oled.write(3); }
  }
}

void clockText(char *buf, size_t n, unsigned long ms) {
  unsigned long s = ms / 1000;
  snprintf(buf, n, "%02lu:%02lu", s / 60, s % 60);
}

// tells you how to fix a bad reading
void listeningHint(int y) {
  if (lastIr > 235000L) { txt(56, y, "too bright:"); txt(56, y + 10, "press lighter"); }
  else if (lastIr < 60000L) { txt(56, y, "press a bit"); txt(56, y + 10, "harder"); }
  else { txt(56, y, "hold still"); }
}

void drawBpmPanel() {
  unsigned long now = millis();
  if (measuring()) {
    txt(56, 16, "Listening");
    oled.setCursor(56, 26);
    int dots = (now / 350) % 4;
    for (int i = 0; i < dots; i++) oled.print('.');
    listeningHint(38);
  } else {
    oled.setTextSize(3);
    oled.setCursor(bpmShown >= 100 ? 52 : 60, 16);
    oled.print(bpmShown);
    txt(60, 44, "BPM");
    txt(60, 54, bpmShown > FAST_BPM ? "whoa, fast" : (bpmShown < 60 ? "so calm" : "nice, easy"));
  }
}

void drawHome() {
  unsigned long now = millis();
  unsigned long since = now - lastBreakAt;
  bool worried = since > BREAK_EVERY * 8 / 10;
  int base = 0;
  if (fingerOn && !measuring() && bpmShown > FAST_BPM) base = 2;
  else if (!fingerOn && worried) base = 2;
  petBeat(base);
  txt(2, 0, PET_NAMES[petIndex]);
  txt(68, 0, "BOOT=menu");
  if (fingerOn) { drawBpmPanel(); return; }
  txt(56, 16, "Last break");
  oled.setTextSize(3);
  oled.setCursor(56, 27);
  oled.print((long)(since / MIN_MS));
  oled.print('m');
  int w = (int)(66UL * (since > BREAK_EVERY ? BREAK_EVERY : since) / BREAK_EVERY);
  oled.drawRect(56, 56, 70, 7, SSD1306_WHITE);
  oled.fillRect(58, 58, w, 3, SSD1306_WHITE);
}

void drawMenu() {
  static const char *items[] = { "Pomodoro 25/5", "Stress check", "Breathe", "Break now", "Change pet", "My stats", "Back" };
  for (int i = 0; i < 7; i++) {
    int y = 1 + i * 9;
    if (i == menuSel) {
      oled.fillRect(0, y - 1, 128, 9, SSD1306_WHITE);
      oled.setTextColor(SSD1306_BLACK);
    } else oled.setTextColor(SSD1306_WHITE);
    txt(8, y, items[i]);
    if (i == menuSel) txt(100, y, "hold");
  }
  oled.setTextColor(SSD1306_WHITE);
}

void drawStats() {
  char b[24];
  snprintf(b, sizeof b, "Breaks taken  %d", stBreaks); txt(2, 2, b);
  snprintf(b, sizeof b, "Pomodoros     %d", stPomos);  txt(2, 14, b);
  snprintf(b, sizeof b, "Stress checks %d", stChecks); txt(2, 26, b);
  if (stBase) snprintf(b, sizeof b, "Calm level    %d", stBase); else snprintf(b, sizeof b, "Calm level    --");
  txt(2, 38, b);
  if (stLast) snprintf(b, sizeof b, "Last check    %d", stLast); else snprintf(b, sizeof b, "Last check    --");
  txt(2, 50, b);
}

void drawAlert() {
  unsigned long now = millis();
  petBeat((now / 600) % 2 ? 2 : 1);
  txt(2, 0, "BREAK TIME!");
  const Act &a = ACTS[actIdx];
  txt(56, 16, a.l1);
  txt(56, 26, a.l2);
  if (snoozes >= 2) txt(56, 36, "last call!");
  txt(56, 46, "hold=do it");
  txt(56, 56, "tap=later");
}

void drawBreak() {
  unsigned long now = millis();
  petBeat(1);
  const Act &a = ACTS[curAct];
  txt(2, 0, "BREAK");
  txt(56, 8, a.l1);
  txt(56, 18, a.l2);
  unsigned long left = actEnd > now ? actEnd - now : 0;
  char b[8];
  clockText(b, sizeof b, left * (1000 / SEC_MS));
  txtSize(56, 32, b, 2);
  txt(56, 56, "hold=stop");
  if (now >= actEnd) {
    creditBreak();
    showResult(1, "Great job!", "break done", "see you soon", 0);
  }
}

void drawResult() {
  petBeat(rPose);
  txt(2, 0, PET_NAMES[petIndex]);
  txt(56, 12, rl[0]);
  txt(56, 24, rl[1]);
  txt(56, 36, rl[2]);
  if (rAction == 1) { txt(56, 46, "starting soon:"); txt(56, 56, "breathing"); }
  else if (rAction == 2) { txt(56, 46, "starting soon:"); txt(56, 56, "a short walk"); }
  else txt(56, 56, "tap=close");
}

void drawCheck() {
  unsigned long now = millis();
  petBeat(fingerOn ? 0 : 3);
  txt(2, 0, "STRESS CHECK");
  if (!fingerOn) {
    txt(56, 20, "Put finger");
    txt(56, 30, "on sensor");
    txt(56, 44, "keep still");
  } else if (chkPhase == 0) {
    txt(56, 16, "Listening");
    oled.setCursor(56, 26);
    int dots = (now / 350) % 4;
    for (int i = 0; i < dots; i++) oled.print('.');
    listeningHint(38);
  } else {
    unsigned long left = CHECK_MS > now - chkStart ? CHECK_MS - (now - chkStart) : 0;
    txt(56, 16, "Hold still");
    txtNum(64, 28, (long)(left / 1000UL) + 1, 3);
    txt(56, 54, "seconds left");
  }
}

void drawBreath() {
  unsigned long now = millis();
  unsigned long cyc = BREATH_IN + BREATH_HOLD + BREATH_OUT;
  unsigned long t = now - breathStart;
  int idx = t / cyc;
  unsigned long c = t % cyc;
  int r; const char *label; int pose;
  if (c < BREATH_IN)                 { r = 4 + (int)(18UL * c / BREATH_IN); label = "IN"; pose = 0; }
  else if (c < BREATH_IN + BREATH_HOLD) { r = 22; label = "HOLD"; pose = 1; }
  else                                { r = 22 - (int)(18UL * (c - BREATH_IN - BREATH_HOLD) / BREATH_OUT); label = "OUT"; pose = 3; }
  petBeat(pose);
  txt(2, 0, "BREATHE");
  txt(78, 0, label);
  oled.drawCircle(96, 36, r, SSD1306_WHITE);
  oled.drawCircle(96, 36, r > 3 ? r - 3 : 1, SSD1306_WHITE);
  char b[16];
  snprintf(b, sizeof b, "%d/%d", min(idx + 1, BREATH_CYCLES), BREATH_CYCLES);
  txt(104, 56, b);
  if (fingerOn && !measuring()) {
    if (!breathStartBpm) breathStartBpm = bpmShown;
    snprintf(b, sizeof b, "HR %d", bpmShown);
    txt(60, 56, b);
  }
  if (idx >= BREATH_CYCLES) {
    char l2[16], l3[16];
    if (breathStartBpm && fingerOn && !measuring()) {
      snprintf(l2, sizeof l2, "HR %d>%d", breathStartBpm, bpmShown);
      snprintf(l3, sizeof l3, bpmShown < breathStartBpm ? "calmer!" : "keep going");
    } else { snprintf(l2, sizeof l2, "feel calmer?"); snprintf(l3, sizeof l3, "nice work"); }
    creditBreak();
    showResult(1, "Well done!", l2, l3, 0);
  }
}

void drawPomo() {
  unsigned long now = millis();
  unsigned long left = pPaused ? pRemain : (pEnd > now ? pEnd - now : 0);
  petBeat(pPaused ? 3 : (pPhase == 0 ? 0 : 1));
  txt(2, 0, PET_NAMES[petIndex]);
  char b[20];
  if (pPhase == 0) snprintf(b, sizeof b, "FOCUS %d/4", pCount + 1);
  else snprintf(b, sizeof b, pPhase == 2 ? "LONG BREAK" : "BREAK!");
  txt(56, 12, b);
  clockText(b, sizeof b, left);
  txtSize(56, 24, b, 2);
  if (pPaused) txt(56, 46, "paused");
  else txt(56, 46, pPhase == 0 ? "stay focused" : "stand up, walk");
  txt(56, 56, "tap=pause");

  if (!pPaused && now >= pEnd) {
    if (pPhase == 0) {
      stPomos++; pCount++; saveStats();
      pPhase = (pCount % 4 == 0) ? 2 : 1;
      pEnd = now + (pPhase == 2 ? POMO_LONG : POMO_SHORT);
    } else {
      creditBreak();
      pPhase = 0;
      pEnd = now + POMO_WORK;
    }
    flashUntil = now + 3000;
  }
}

void drawFrame() {
  unsigned long now = millis();
  oled.clearDisplay();
  oled.setTextColor(SSD1306_WHITE);
  oled.setTextSize(1);
  switch (screen) {
    case S_HOME:   drawHome(); break;
    case S_MENU:   drawMenu(); break;
    case S_STATS:  drawStats(); break;
    case S_ALERT:  drawAlert(); break;
    case S_BREAK:  drawBreak(); break;
    case S_RESULT: drawResult(); break;
    case S_CHECK:  drawCheck(); break;
    case S_BREATH: drawBreath(); break;
    case S_POMO:   drawPomo(); break;
  }
  static bool inverted = false;
  bool want = ((screen == S_ALERT) || now < flashUntil) && ((now / 350) % 2 == 0);
  if (want != inverted) { inverted = want; oled.invertDisplay(want); }
  oled.display();
}

// ---------- logic per loop ----------
void handleInput(int ev) {
  if (ev == EV_NONE) return;
  switch (screen) {
    case S_HOME:
      if (ev == EV_TAP) { screen = S_MENU; menuSel = 0; }
      else nextPet();                          // hold on the home screen = next BT21 character
      break;
    case S_MENU:
      if (ev == EV_TAP) menuSel = (menuSel + 1) % 7;
      else {                                   // hold = select
        if (menuSel == 0) startPomo();
        else if (menuSel == 1) startCheck();
        else if (menuSel == 2) startBreath();
        else if (menuSel == 3) raiseAlert();
        else if (menuSel == 4) { nextPet(); goHome(); }
        else if (menuSel == 5) screen = S_STATS;
        else goHome();
      }
      break;
    case S_STATS:
      goHome();
      break;
    case S_ALERT:
      if (ev == EV_HOLD) { startActivity(actIdx); actIdx = (actIdx + 1) % ACT_N; }
      else {                                   // tap = later
        snoozes++;
        lastBreakAt = millis() - BREAK_EVERY + SNOOZE_MS;
        screen = S_HOME;
      }
      break;
    case S_POMO:
      if (ev == EV_HOLD) goHome();
      else {
        unsigned long now = millis();
        if (pPaused) { pPaused = false; pEnd = now + pRemain; }
        else { pPaused = true; pRemain = pEnd > now ? pEnd - now : 0; }
      }
      break;
    case S_RESULT:
      goHome();                                // any press closes; the suggestion is skipped
      break;
    case S_BREAK: case S_BREATH: case S_CHECK:
      if (ev == EV_HOLD) goHome();
      break;
  }
}

void updateLogic() {
  unsigned long now = millis();
  static unsigned long lastGain = 0;
  if (fingerOn && now - lastGain > 400) {        // too bright = signal clips flat = no pulse visible
    lastGain = now;
    if (lastIr > 235000L && ledPower >= 12) {
      ledPower -= 4;
      sensor.setPulseAmplitudeIR(ledPower);
      sensor.setPulseAmplitudeRed(ledPower);
    }
  }
  if (screen == S_RESULT) {
    if (rAction && now > rAutoAt) { if (rAction == 1) startBreath(); else startActivity(WALK_ACT); }
    else if (now > rUntil) goHome();
  }
  if (screen == S_ALERT && now - alertSince > 20000UL) { startActivity(actIdx); actIdx = (actIdx + 1) % ACT_N; }
  if (!fingerOn) fingerArmed = true;
  if (screen == S_HOME && fingerOn && fingerArmed && now - fingerSince > 1500) { fingerArmed = false; startCheck(); }
  if (screen == S_CHECK) {
    if (!fingerOn) {
      chkPhase = 0; chkCollect = false;
      if (noFingerSince == 0) noFingerSince = now;
      if (now - noFingerSince > 12000UL) goHome();      // nobody came: go back
    } else {
      noFingerSince = 0;
      if (chkPhase == 0 && !measuring()) {
        chkPhase = 1; chkStart = now; chkSum = 0; chkN = 0; chkCollect = true;
      } else if (chkPhase == 1 && now - chkStart >= CHECK_MS) finishCheck();
    }
  }
  if ((screen == S_HOME || screen == S_MENU || screen == S_STATS) && now - lastBreakAt >= BREAK_EVERY) raiseAlert();
}

void setup() {
  Serial.begin(115200);
  Wire.begin(SDA_PIN, SCL_PIN);
  Wire.setClock(400000);

  if (!oled.begin(SSD1306_SWITCHCAPVCC, OLED_ADDR)) {
    Serial.println("OLED not found at 0x3C. Check wiring (try address 0x3D).");
    while (true) delay(1000);
  }
  oled.setTextColor(SSD1306_WHITE);
  oled.clearDisplay();
  txt(14, 20, "BT21 coder care");
  txt(14, 34, "starting...");
  oled.display();

  if (!sensor.begin(Wire, I2C_SPEED_FAST)) {
    oled.clearDisplay();
    txt(0, 16, "MAX30102 not found.");
    txt(0, 28, "Check SDA/SCL/3V3.");
    oled.display();
    Serial.println("MAX30102 not found at 0x57. Check wiring.");
    while (true) delay(1000);
  }
  sensor.setup(ledPower, 4, 2, 400, 411, 4096);   // 400 samples/s, averaged by 4 = 100/s
  sensor.setPulseAmplitudeGreen(0);

  prefs.begin("pets", false);
  stBreaks = prefs.getInt("breaks", 0); stPomos = prefs.getInt("pomos", 0);
  stChecks = prefs.getInt("checks", 0); stBase = prefs.getInt("base", 0);
  stCalib = prefs.getInt("calib", 0);   stLast = prefs.getInt("last", 0);

  pinMode(BTN_PIN, INPUT_PULLUP);
  randomSeed(micros());
  petIndex = prefs.getInt("pet", (int)random(PET_COUNT));
  if (petIndex < 0 || petIndex >= PET_COUNT) petIndex = 0;
  lastBreakAt = millis();
  delay(800);
}

void loop() {
  sensor.check();
  while (sensor.available()) {
    handleSample(sensor.getFIFOIR());
    sensor.nextSample();
  }

  handleInput(readInput());
  updateLogic();

  unsigned long now = millis();
  if (now - lastFrame >= FRAME_MS) {
    lastFrame = now;
    drawFrame();
  }

  static unsigned long lastPrint = 0;
  if (now - lastPrint > 100) {
    lastPrint = now;
    Serial.print("IR:"); Serial.print(lastIr);
    Serial.print(",BPM:"); Serial.println(bpmShown);
  }
}
