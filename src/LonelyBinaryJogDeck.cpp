#include "LonelyBinaryJogDeck.h"
#include <sys/time.h>
#include "esp_sleep.h"
#include "driver/gpio.h"
#include "driver/rtc_io.h"
#include "esp_ota_ops.h"

JogDeckClass JogDeck;

// Wi-Fi, only in programs that use it: declared weak, so these stay null (and the
// Wi-Fi code is not pulled into the program) unless something else uses Wi-Fi
extern "C" esp_err_t esp_wifi_disconnect(void) __attribute__((weak));
extern "C" esp_err_t esp_wifi_stop(void) __attribute__((weak));

// A program installed over Wi-Fi (JogDeckApps) starts on trial. It passes once it
// has run for 20 seconds, or goes to sleep; until then a restart goes back to the
// program before. Programs put on over USB are not on trial, so this changes nothing
// for them.
extern "C" bool verifyRollbackLater() { return true; }

static void passTrial() {
  static bool done = false;
  if (done) return;
  done = true;
  esp_ota_img_states_t state;
  const esp_partition_t *running = esp_ota_get_running_partition();
  if (running && esp_ota_get_state_partition(running, &state) == ESP_OK && state == ESP_OTA_IMG_PENDING_VERIFY) {
    esp_ota_mark_app_valid_cancel_rollback();
    Serial.println("JogDeck: this program runs well, it stays");
  }
}

// Stays in memory during deep sleep
RTC_DATA_ATTR static int64_t sleptAt = 0;
RTC_DATA_ATTR static bool poweredOff = false;      // the last sleep was powerOff()
// What the last sleep was waiting for, so that the charging view can sleep the same way again
RTC_DATA_ATTR static uint64_t sleepPins = 0;
RTC_DATA_ATTR static int64_t sleepUntil = 0;       // clockSeconds() of its timer, 0 = none
RTC_DATA_ATTR static uint8_t chargeNext = 0;       // after a restart: 1 the charging view, 2 its test

// Seconds on a clock that keeps going during deep sleep
static int64_t clockSeconds() {
  struct timeval now;
  gettimeofday(&now, nullptr);
  return now.tv_sec;
}

bool JogDeckClass::begin(uint8_t rotation) {
  unlockPins();

  pinMode(JOGDECK_PIN_UP, INPUT);              // the board has the pull-downs
  pinMode(JOGDECK_PIN_DOWN, INPUT);
  pinMode(JOGDECK_PIN_CENTER, INPUT);
  if (!display.begun()) _upAtStart = digitalRead(JOGDECK_PIN_UP);   // only the first begin() after a start
  pinMode(JOGDECK_PIN_CHARGING, INPUT_PULLUP);
  rgb(0, 0, 0);                                // it remembers its colour through a reset
  _lastTouch = millis();

  if (!display.begun()) {
    LB_Wiring pins = LB_WIRING;
    pins.cs = JOGDECK_PIN_CS;
    pins.dc = JOGDECK_PIN_DC;
    pins.rst = JOGDECK_PIN_RST;
    pins.mosi = JOGDECK_PIN_MOSI;
    pins.sclk = JOGDECK_PIN_SCLK;
    pins.backlight = JOGDECK_PIN_BL;
    display.setWiring(pins);
    if (!display.begin(true)) {
      Serial.println("JogDeck: the display did not start.");
      return false;
    }
  }
  display.setRotation(rotation);
  if (_chargeMode) chargeView();     // on a charger while off: returns only to start the program
  return true;
}

// ── Wheel ────────────────────────────────────────────────────────────────────

JogEvent JogDeckClass::jog() {
  const uint32_t DEBOUNCE_MS = 20, FIRST_REPEAT_MS = 400, REPEAT_MS = 120, HOLD_MS = 600;

  uint32_t now = millis();
  if (now > 20000) passTrial();
  if (_menuFn && !_menuQuiet && !_menuOpen) {        // "~menu" on Serial: the settings menu
    const char *cmd = serialCommand();
    if (cmd && !strcmp(cmd, "menu")) {
      openMenu();
      return JOG_NONE;
    }
    if (cmd && !strcmp(cmd, "off")) powerOff();
    if (cmd && !strcmp(cmd, "charge")) showCharging();
  }
  uint8_t  pin = digitalRead(JOGDECK_PIN_UP)       ? JOGDECK_PIN_UP
                 : digitalRead(JOGDECK_PIN_DOWN)   ? JOGDECK_PIN_DOWN
                 : digitalRead(JOGDECK_PIN_CENTER) ? JOGDECK_PIN_CENTER
                                                   : 0;
  if (pin) _lastTouch = now;
  if (_autoOffMs && !_menuOpen && now - _lastTouch >= _autoOffMs) {
    Serial.printf("JogDeck: not touched for %lu minutes\n", (unsigned long)(_autoOffMs / 60000));
    powerOff();
  }

  // The press that woke us is not a command: wait for it to end
  if (_ignore) {
    if (pin) return JOG_NONE;
    _ignore = false;
  }

  if (pin != _candidate) {
    _candidate = pin;
    _candidateAt = now;
  }

  if (_candidate != _pressed && now - _candidateAt >= DEBOUNCE_MS) {
    bool tapped = _pressed == JOGDECK_PIN_CENTER && !_held;
    _pressed = _candidate;
    _pressedAt = now;
    _nextRepeat = now + FIRST_REPEAT_MS;
    _held = false;
    if (_pressed == JOGDECK_PIN_UP)   return JOG_UP;
    if (_pressed == JOGDECK_PIN_DOWN) return JOG_DOWN;
    if (tapped)                       return JOG_CENTER;
    return JOG_NONE;
  }

  if (_pressed == JOGDECK_PIN_CENTER && !_held && now - _pressedAt >= HOLD_MS) {
    _held = true;
    if (_menuFn && !_menuQuiet && !_menuOpen) return holdGauge();   // JOG_HOLD when let go, or the menu
    return JOG_HOLD;
  }
  if ((_pressed == JOGDECK_PIN_UP || _pressed == JOGDECK_PIN_DOWN) &&
      (int32_t)(now - _nextRepeat) >= 0) {
    _nextRepeat = now + REPEAT_MS;
    return _pressed == JOGDECK_PIN_UP ? JOG_UP : JOG_DOWN;
  }
  return JOG_NONE;
}

bool JogDeckClass::held(JogEvent where) {
  const uint32_t DEBOUNCE_MS = 20;
  int i;
  uint8_t pin;
  switch (where) {
    case JOG_UP:   i = 0; pin = JOGDECK_PIN_UP;     break;
    case JOG_DOWN: i = 1; pin = JOGDECK_PIN_DOWN;   break;
    case JOG_CENTER:
    case JOG_HOLD: i = 2; pin = JOGDECK_PIN_CENTER; break;
    default:       return false;
  }
  uint32_t now = millis();
  bool on = digitalRead(pin);
  if (on) _lastTouch = now;
  if (_wakeHeld) {                   // the press that woke us is not "held in at the start"
    if (digitalRead(JOGDECK_PIN_UP) || digitalRead(JOGDECK_PIN_DOWN) || digitalRead(JOGDECK_PIN_CENTER)) return false;
    _wakeHeld = false;
  }
  if (on != _heldNow[i] && now - _heldAt[i] >= DEBOUNCE_MS) {
    _heldNow[i] = on;
    _heldAt[i] = now;
  }
  return _heldNow[i];
}

uint32_t JogDeckClass::idle() {
  if (digitalRead(JOGDECK_PIN_UP) || digitalRead(JOGDECK_PIN_DOWN) || digitalRead(JOGDECK_PIN_CENTER)) {
    _lastTouch = millis();
  }
  return millis() - _lastTouch;
}

// ── The settings menu ────────────────────────────────────────────────────────

static const uint32_t MENU_HOLD_MS = 3000;           // held in this long: the menu
static const uint32_t GAUGE_FROM_MS = 600;           // the ring shows from here (= JOG_HOLD)

// The canvas keeps its text colours to itself; the menu must put them back as
// the program left them. A pointer to a protected member, made in a class
// derived from LB_Canvas, may be used on any canvas.
struct CanvasPeek : LB_Canvas {
  static lb_color_t &fg(LB_Canvas &c) { return c.*(&CanvasPeek::_textFg); }
  static lb_color_t &bg(LB_Canvas &c) { return c.*(&CanvasPeek::_textBg); }
  static bool &opaque(LB_Canvas &c) { return c.*(&CanvasPeek::_textBgOpaque); }
  static uint8_t &size(LB_Canvas &c) { return c.*(&CanvasPeek::_textSize); }
};

void JogDeckClass::saveScreen() {
  if (_screenSaved) return;
  LB_Canvas &c = display;
  uint16_t *fb = display.framebuffer();
  size_t n = (size_t)display.width() * display.height();
  if (fb && !_saved) _saved = (uint16_t *)(psramFound() ? ps_malloc(n * 2) : malloc(n * 2));
  if (fb && _saved) memcpy(_saved, fb, n * 2);
  _savedFont = c.font();
  _savedFg = CanvasPeek::fg(c);
  _savedBg = CanvasPeek::bg(c);
  _savedOpaque = CanvasPeek::opaque(c);
  _savedSize = CanvasPeek::size(c);
  _savedBright = _brightness;
  _screenSaved = true;
}

void JogDeckClass::restoreScreen() {
  if (!_screenSaved) return;
  _screenSaved = false;
  LB_Canvas &c = display;
  uint16_t *fb = display.framebuffer();
  size_t n = (size_t)display.width() * display.height();
  if (fb && _saved) memcpy(fb, _saved, n * 2);
  else display.fillScreen(LB_BLACK);                 // nothing kept: the program draws again
  c.setFont(_savedFont);
  CanvasPeek::fg(c) = _savedFg;
  CanvasPeek::bg(c) = _savedBg;
  CanvasPeek::opaque(c) = _savedOpaque;
  CanvasPeek::size(c) = _savedSize;
  display.flush();
  if (_brightness != _savedBright) brightness(_savedBright);
}

// The ring on the right of the screen, filling from 0.6 s to 3 s
void JogDeckClass::drawGauge(uint32_t heldMs) {
  const lb_color_t TEAL = LB_RGB(0x14, 0x89, 0x8F), DIM = LB_RGB(44, 56, 58), MUTED = LB_RGB(140, 160, 160);
  const int16_t X = 150, CX = 178, CY = 38, RO = 22, RI = 15;
  uint32_t span = MENU_HOLD_MS - GAUGE_FROM_MS;
  uint32_t into = heldMs > GAUGE_FROM_MS ? heldMs - GAUGE_FROM_MS : 0;
  int16_t step = into >= span ? 240 : (int16_t)(into * 240 / span);   // 1.5 degrees each
  if (step == _gaugeShown) return;
  LB_Display &d = display;
  if (_gaugeShown < 0) {                             // first: the panel
    d.fillRect(X, 0, d.width() - X, d.height(), LB_BLACK);
    d.drawFastVLine(X, 0, d.height(), DIM);
    d.fillCircle(CX, CY, RO, DIM);
    d.fillCircle(CX, CY, RI, LB_BLACK);
    d.setFont(&LB_Font8x16);
    d.setTextSize(1);
    d.setTextColor(LB_WHITE);
    d.drawString("SETTINGS", 208, 18);
  }
  for (int16_t a = _gaugeShown < 0 ? 0 : _gaugeShown; a <= step && a < 240; a++) {
    float r = a * 1.5f * PI / 180.0f, s = sinf(r), co = cosf(r);
    d.drawLine(CX + lroundf(s * RI), CY - lroundf(co * RI), CX + lroundf(s * (RO - 1)), CY - lroundf(co * (RO - 1)), TEAL);
  }
  d.fillRect(208, 38, d.width() - 208, 16, LB_BLACK);
  d.setFont(&LB_Font8x16);
  d.setTextSize(1);
  d.setTextColor(MUTED);
  d.drawString(step >= 240 ? "opening" : "hold on", 208, 38);
  _gaugeShown = step;
  d.flush();
}

// Held in for 0.6 s: show the ring until it is let go (JOG_HOLD for the program)
// or 3 s are up (the menu)
JogEvent JogDeckClass::holdGauge() {
  const uint32_t LETGO_MS = 30;                      // let go for this long: really let go
  saveScreen();
  if (_brightness < 25) brightness(60);              // a dark screen still shows the ring
  _gaugeShown = -1;
  uint32_t lowSince = 0;
  for (;;) {
    uint32_t now = millis();
    _lastTouch = now;
    if (!digitalRead(JOGDECK_PIN_CENTER)) {
      if (!lowSince) lowSince = now;
      if (now - lowSince >= LETGO_MS) {
        restoreScreen();
        return JOG_HOLD;
      }
    } else {
      lowSince = 0;
    }
    if (now - _pressedAt >= MENU_HOLD_MS) break;
    drawGauge(now - _pressedAt);
    delay(5);
  }
  drawGauge(MENU_HOLD_MS);
  runMenu();
  return JOG_NONE;
}

void JogDeckClass::runMenu() {
  saveScreen();
  if (_brightness < 25) brightness(60);
  _menuOpen = true;
  _menuQuiet++;
  _menuFn();
  _menuQuiet--;
  _menuOpen = false;
  // The wheel may still be held from the menu's last move: wait, and start afresh
  while (digitalRead(JOGDECK_PIN_UP) || digitalRead(JOGDECK_PIN_DOWN) || digitalRead(JOGDECK_PIN_CENTER)) delay(10);
  delay(30);
  _candidate = _pressed = 0;
  _held = false;
  restoreScreen();
  _lastTouch = millis();
  _menuClosed = true;
  if (_menuAfter) _menuAfter();                      // e.g. the program's onChange
}

bool JogDeckClass::openMenu() {
  if (!_menuFn || _menuOpen) return false;
  runMenu();
  return true;
}

const char *JogDeckClass::serialCommand() {
  static char line[sizeof(_serialLine)];
  while (Serial.available() > 0) {
    if (!_serialLen && Serial.peek() != '~') return nullptr;   // not ours: the program's
    int c = Serial.read();
    if (c < 0) break;
    if (c == '\r' || c == '\n') {
      if (_serialLen <= 1) { _serialLen = 0; continue; }
      _serialLine[_serialLen] = 0;
      strlcpy(line, _serialLine + 1, sizeof(line));            // without the ~
      _serialLen = 0;
      return line;
    }
    if (_serialLen < sizeof(_serialLine) - 1) _serialLine[_serialLen++] = (char)c;
  }
  return nullptr;
}

// ── Lights ───────────────────────────────────────────────────────────────────

void JogDeckClass::brightness(uint8_t percent) {
  _brightness = percent > 100 ? 100 : percent;
  display.backlight((_brightness * 255 + 50) / 100);
}

void JogDeckClass::rgb(uint8_t red, uint8_t green, uint8_t blue) {
  rgbLedWrite(JOGDECK_PIN_RGB, red, green, blue);
}

// ── Battery ──────────────────────────────────────────────────────────────────

float JogDeckClass::batteryVolts() {
  uint32_t mv = 0;
  for (int i = 0; i < 16; i++) mv += analogReadMilliVolts(JOGDECK_PIN_BATTERY);
  return mv / 16.0f * 2 / 1000.0f;
}

int JogDeckClass::batteryPercent() {
  static const float volts[]   = {3.30, 3.60, 3.70, 3.75, 3.80, 3.90, 4.00, 4.10, 4.20};
  static const int   percent[] = {   0,   10,   20,   30,   40,   60,   75,   90,  100};
  float v = batteryVolts();
  if (v <= volts[0]) return 0;
  for (int i = 1; i < 9; i++) {
    if (v <= volts[i]) {
      float f = (v - volts[i - 1]) / (volts[i] - volts[i - 1]);
      return percent[i - 1] + f * (percent[i] - percent[i - 1]);
    }
  }
  return 100;
}

bool JogDeckClass::charging() { return digitalRead(JOGDECK_PIN_CHARGING) == LOW; }

// ── Sleep ────────────────────────────────────────────────────────────────────

// Every pin sleep() locks, so that begin() can unlock them
static const uint8_t lockedPins[] = {
  JOGDECK_PIN_BL, JOGDECK_PIN_RST, JOGDECK_PIN_CS, JOGDECK_PIN_DC, JOGDECK_PIN_MOSI, JOGDECK_PIN_SCLK,
  JOGDECK_PIN_BCLK, JOGDECK_PIN_LRCLK, JOGDECK_PIN_DIN, JOGDECK_PIN_RGB,
  JOGDECK_PIN_BATTERY, JOGDECK_PIN_CHARGING,
};

// Set a pin and lock it, so that it stays like that during deep sleep
static void holdPin(int pin, int level) {
  gpio_reset_pin((gpio_num_t)pin);             // take it back from SPI, PWM, I2S...
  pinMode(pin, OUTPUT);
  digitalWrite(pin, level);
  gpio_hold_en((gpio_num_t)pin);
}

void JogDeckClass::sleep(uint32_t wakeAfterSeconds) {
  deepSleep((1ULL << JOGDECK_PIN_UP) | (1ULL << JOGDECK_PIN_CENTER), wakeAfterSeconds);
}

// Everything off, and deep sleep until one of wakePins goes HIGH (a press: the
// board pulls the wheel's pins down, and the wheel connects them to 3.3 V)
void JogDeckClass::deepSleep(uint64_t wakePins, uint32_t wakeAfterSeconds) {
  speaker.silence();                 // first: not a sound more
  passTrial();                       // it got far enough to sleep: it works
  speaker.end();

  // The screen's light is on when its pin is LOW, so off is HIGH
  display.backlight(0);
  holdPin(JOGDECK_PIN_BL, HIGH);

  // A reset puts the screen's chip to sleep, until begin() wakes it
  digitalWrite(JOGDECK_PIN_RST, LOW);
  delay(10);
  holdPin(JOGDECK_PIN_RST, HIGH);
  holdPin(JOGDECK_PIN_CS, HIGH);
  holdPin(JOGDECK_PIN_DC, LOW);
  holdPin(JOGDECK_PIN_MOSI, LOW);
  holdPin(JOGDECK_PIN_SCLK, LOW);

  // The amplifier has no off switch: with no clock and no data it is silent
  holdPin(JOGDECK_PIN_BCLK, LOW);
  holdPin(JOGDECK_PIN_LRCLK, LOW);
  holdPin(JOGDECK_PIN_DIN, LOW);

  rgb(0, 0, 0);
  delay(1);
  holdPin(JOGDECK_PIN_RGB, LOW);

  // The board drives this one, so just disconnect it
  rtc_gpio_isolate((gpio_num_t)JOGDECK_PIN_BATTERY);

  // Wait until the wheel is let go, or it would wake us straight away
  while (digitalRead(JOGDECK_PIN_UP) || digitalRead(JOGDECK_PIN_CENTER)) delay(10);
  delay(50);

  if (!_chargeMode) sleptAt = clockSeconds();       // back from the charging view: the same sleep
  sleepPins = wakePins;
  sleepUntil = wakeAfterSeconds ? clockSeconds() + wakeAfterSeconds : 0;

  // On a charger now (the charger's CHRG pin is LOW): it would wake at once.
  // There is USB power, so show the charging view instead (a restart, so that
  // nothing of the program is left running).
  pinMode(JOGDECK_PIN_CHARGING, INPUT_PULLUP);
  delay(2);
  if (digitalRead(JOGDECK_PIN_CHARGING) == LOW) {
    chargeNext = 1;
    Serial.println("JogDeck: charging, so the charging view instead of sleep");
    Serial.flush();
    esp_restart();
  }

  Serial.flush();
  gpio_deep_sleep_hold_en();
  esp_sleep_enable_ext1_wakeup(wakePins, ESP_EXT1_WAKEUP_ANY_HIGH);
  // ...and a charger plugged in: CHRG goes LOW (it has no pull-up of its own)
  esp_sleep_enable_ext0_wakeup((gpio_num_t)JOGDECK_PIN_CHARGING, 0);
  rtc_gpio_pullup_en((gpio_num_t)JOGDECK_PIN_CHARGING);
  rtc_gpio_pulldown_dis((gpio_num_t)JOGDECK_PIN_CHARGING);
  if (wakeAfterSeconds) esp_sleep_enable_timer_wakeup(wakeAfterSeconds * 1000000ULL);
  esp_deep_sleep_start();
}

// ── The charging view ────────────────────────────────────────────────────────

static const lb_color_t C_TEAL = LB_RGB(0x14, 0x89, 0x8F), C_TEAL_DARK = LB_RGB(0x11, 0x7A, 0x80),
                        C_MUTED = LB_RGB(140, 160, 160);

// A battery on the left (filled to tenths 0 - 10), the words on the right
void JogDeckClass::drawCharge(bool full, int percent, int tenths) {
  LB_Display &d = display;
  d.fillScreen(LB_BLACK);
  const int16_t X = 14, Y = 16, W = 80, H = 44;
  d.drawRect(X, Y, W, H, C_TEAL_DARK);
  d.drawRect(X + 1, Y + 1, W - 2, H - 2, C_TEAL_DARK);
  d.fillRect(X + W, Y + 13, 6, H - 26, C_TEAL_DARK);
  int16_t inner = W - 8;
  if (tenths > 0) d.fillRect(X + 4, Y + 4, inner * (tenths > 10 ? 10 : tenths) / 10, H - 8, C_TEAL);
  d.drawFastVLine(116, 10, 56, C_TEAL_DARK);
  d.setFont(&LB_Font8x16);
  d.setTextSize(1);
  d.setTextColor(C_TEAL);
  d.drawString(full ? "FULL" : "CHARGING", 128, 6);
  d.setTextSize(2);
  d.setTextColor(LB_WHITE);
  char pct[8];
  snprintf(pct, sizeof pct, "%d%%", full ? 100 : percent);
  d.drawString(pct, 128, 24);
  d.setTextSize(1);
  d.setTextColor(C_MUTED);
  d.drawString(full ? "Unplug any time" : "Press in to start", 128, 58);
  d.flush();
}

// While off on a charger: the battery fills on the screen for 10 s (UP or DOWN
// shows it again), the RGB light breathes. Returns when the wheel is pressed in
// (or the timer of a sleep() is over): the program starts. Charged full: FULL,
// the light green for a minute, then off again; unplugged: off again at once.
void JogDeckClass::chargeView() {
  const uint32_t SHOW_MS = 10000, FULL_SHOW_MS = 4000, FULL_LED_MS = 60000, ENDED_MS = 2000;
  const float FULL_VOLTS = 4.12f;
  const uint8_t LIGHT = 40;                          // the screen's light, percent
  bool demo = _chargeMode == 2;
  uint32_t start = millis(), shownAt = start, endedSince = 0, fullAt = 0, frameAt = 0, readAt = 0, pressSince = 0;
  bool full = false, lit = true;
  int percent = batteryPercent(), tenths = percent / 10;
  Serial.println(demo ? "JogDeck: charging view (test: 20 s as if charging; ~c starts the program)"
                      : "JogDeck: charging (press the wheel in to start the program)");
  brightness(LIGHT);
  drawCharge(false, percent, tenths);

  for (;;) {
    uint32_t now = millis();

    // The program starts: a press in (or "~c"), or the timer of the sleep() is over
    const char *cmd = serialCommand();
    bool go = cmd && !strcmp(cmd, "c");
    if (digitalRead(JOGDECK_PIN_CENTER)) {
      if (!pressSince) pressSince = now;
      if (now - pressSince >= 30) go = true;
    } else {
      pressSince = 0;
    }
    if (go) {
      _wokeBy = WOKE_CENTER;
      break;
    }
    if (sleepUntil && clockSeconds() >= sleepUntil) {
      _wokeBy = WOKE_TIMER;
      break;
    }

    // UP or DOWN: the screen again
    bool look = digitalRead(JOGDECK_PIN_UP) || digitalRead(JOGDECK_PIN_DOWN) ||
                (cmd && (!strcmp(cmd, "u") || !strcmp(cmd, "d")));
    if (look) {
      shownAt = now;
      if (!lit) { brightness(LIGHT); lit = true; frameAt = 0; }
    }

    // Still charging? (CHRG is LOW while it charges; allow it a moment, it may flicker)
    bool charging = digitalRead(JOGDECK_PIN_CHARGING) == LOW || (demo && now - start < 20000);
    if (charging) {
      endedSince = 0;
      if (full) {                                    // it started again
        full = false;
        shownAt = now;
        if (!lit) { brightness(LIGHT); lit = true; }
      }
    } else if (!full) {
      if (!endedSince) endedSince = now;
      if (now - endedSince >= ENDED_MS) {
        float v = batteryVolts();
        if (v >= FULL_VOLTS) {
          Serial.printf("JogDeck: charged (%.2f V)\n", v);
          full = true;
          fullAt = shownAt = now;
          if (!lit) { brightness(LIGHT); lit = true; }
          drawCharge(true, 100, 10);
          rgb(0, 40, 0);
        } else {
          Serial.printf("JogDeck: charger unplugged (%.2f V), off again\n", v);
          break;                                     // to sleep, below
        }
      }
    } else if (now - fullAt >= FULL_LED_MS) {
      break;                                         // to sleep, below
    }

    // The screen: the battery fills from where it is, over and over
    if (lit && now - shownAt >= (full ? FULL_SHOW_MS : SHOW_MS)) {
      brightness(0);
      lit = false;
    }
    if (!full && lit && now - frameAt >= 400) {
      frameAt = now;
      if (now - readAt >= 5000) {
        readAt = now;
        percent = batteryPercent();
      }
      int from = percent / 10;
      tenths = tenths >= 10 ? from : tenths + 1;
      drawCharge(false, percent, tenths);
    }

    // The RGB light breathes slowly while it charges (teal), steady green when full
    if (!full) {
      float k = 0.5f - 0.5f * cosf((now % 4000) * 2 * (float)PI / 4000);
      rgb(0, 4 + 30 * k, 4 + 32 * k);
    }
    delay(10);
  }

  if (_wokeBy == WOKE_NOT) {                         // off again, as before
    rgb(0, 0, 0);
    uint64_t pins = sleepPins ? sleepPins : 1ULL << JOGDECK_PIN_CENTER;
    int64_t left = sleepUntil ? sleepUntil - clockSeconds() : 0;
    deepSleep(pins, sleepUntil ? (uint32_t)(left > 1 ? left : 1) : 0);
  }

  // The program starts, as after a wake: the press is not a command
  Serial.println("JogDeck: starting the program");
  _chargeMode = 0;
  rgb(0, 0, 0);
  display.fillScreen(LB_BLACK);
  display.flush();
  brightness(100);
  _fromOff = poweredOff;
  poweredOff = false;
  _wakeHeld = true;
  int64_t sl = clockSeconds() - sleptAt;
  _slept = sl > 0 ? sl : 0;
  _lastTouch = millis();
}

void JogDeckClass::showCharging() {
  speaker.silence();
  if (esp_wifi_stop) esp_wifi_stop();
  sleepPins = 1ULL << JOGDECK_PIN_CENTER;
  sleepUntil = 0;
  sleptAt = clockSeconds();
  poweredOff = true;
  chargeNext = 2;
  Serial.flush();
  esp_restart();
}

// ── Power off ────────────────────────────────────────────────────────────────

// The last screen: dark, in the brand's teal, like the settings menu
void JogDeckClass::goodbye() {
  const lb_color_t TEAL = LB_RGB(0x14, 0x89, 0x8F), TEAL_DARK = LB_RGB(0x11, 0x7A, 0x80),
                   MUTED = LB_RGB(140, 160, 160);
  if (!display.begun()) return;
  LB_Display &d = display;
  d.fillScreen(LB_BLACK);
  // The power sign: a ring open at the top, and a bar through the gap
  const int16_t CX = 32, CY = 38, RO = 20, RI = 16, X = 74;
  d.fillCircle(CX, CY, RO, TEAL);
  d.fillCircle(CX, CY, RI, LB_BLACK);
  d.fillTriangle(CX, CY, CX - 15, CY - 28, CX + 15, CY - 28, LB_BLACK);
  d.fillRect(CX - 2, CY - 24, 5, 24, TEAL);
  d.drawFastVLine(62, 10, 56, TEAL_DARK);
  d.setFont(&LB_Font8x16);
  d.setTextSize(1);
  d.setTextColor(TEAL);
  d.drawString("POWERING OFF", X, 6);
  d.setTextSize(2);
  d.setTextColor(LB_WHITE);
  d.drawString("Goodbye", X, 24);
  d.setTextSize(1);
  d.setTextColor(MUTED);
  d.drawString("Press the wheel to start", X, 58);
  d.flush();
}

void JogDeckClass::powerOff() {
  static bool going = false;         // once, even if onPowerOff calls jog()
  if (going) return;
  going = true;
  speaker.silence();                            // first: not a sound more, even from other tasks
  Serial.println("JogDeck: powering off (press the wheel in to start again)");
  if (_offFn) _offFn();

  uint8_t was = _brightness;
  if (was < 25) brightness(was = 60);           // a dark screen still shows the goodbye
  goodbye();
  delay(900);
  for (int i = 10; i >= 0; i--) {               // fade out
    display.backlight((was * i * 255 / 10 + 50) / 100);
    delay(30);
  }
  rgb(0, 0, 0);

  if (esp_wifi_stop) {                          // Wi-Fi: say goodbye to the router, then off
    if (esp_wifi_disconnect) esp_wifi_disconnect();
    delay(20);
    esp_wifi_stop();
  }

  // All of the wheel let go, so that letting go does not count as the press that wakes it
  uint32_t lowSince = millis();
  while (millis() - lowSince < 100) {
    if (digitalRead(JOGDECK_PIN_UP) || digitalRead(JOGDECK_PIN_DOWN) || digitalRead(JOGDECK_PIN_CENTER))
      lowSince = millis();
    delay(5);
  }
  poweredOff = true;
  deepSleep(1ULL << JOGDECK_PIN_CENTER, 0);     // only a press in wakes it
}

void JogDeckClass::unlockPins() {
  gpio_deep_sleep_hold_dis();
  for (uint8_t pin : lockedPins) gpio_hold_dis((gpio_num_t)pin);
  rtc_gpio_deinit((gpio_num_t)JOGDECK_PIN_UP);
  rtc_gpio_deinit((gpio_num_t)JOGDECK_PIN_CENTER);
  rtc_gpio_deinit((gpio_num_t)JOGDECK_PIN_CHARGING);

  static bool first = true;          // what woke us: only at the first begin()
  if (!first) return;
  first = false;
  bool off = poweredOff;
  // The charging view after a restart from deepSleep() or "~charge" (not after power-on)
  esp_reset_reason_t why = esp_reset_reason();
  uint8_t charge = why == ESP_RST_SW ? chargeNext : 0;
  chargeNext = 0;
  switch (esp_sleep_get_wakeup_cause()) {
    case ESP_SLEEP_WAKEUP_EXT1:
      _fromOff = off;
      _wokeBy = esp_sleep_get_ext1_wakeup_status() & (1ULL << JOGDECK_PIN_UP) ? WOKE_UP : WOKE_CENTER;
      break;
    case ESP_SLEEP_WAKEUP_TIMER:
      _wokeBy = WOKE_TIMER;
      break;
    case ESP_SLEEP_WAKEUP_EXT0:      // a charger was plugged in
      charge = 1;
      break;
    default:
      break;
  }
  if (charge) {
    _chargeMode = charge;            // begin() shows the charging view; poweredOff is kept for it
    return;
  }
  poweredOff = false;
  if (_wokeBy == WOKE_NOT) return;
  _wakeHeld = true;
  int64_t s = clockSeconds() - sleptAt;
  _slept = s > 0 ? s : 0;
}
