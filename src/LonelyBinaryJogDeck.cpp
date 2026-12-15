#include "LonelyBinaryJogDeck.h"
#include <sys/time.h>
#include "esp_sleep.h"
#include "driver/gpio.h"
#include "driver/rtc_io.h"
#include "esp_ota_ops.h"

JogDeckClass JogDeck;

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
  return true;
}

// ── Wheel ────────────────────────────────────────────────────────────────────

JogEvent JogDeckClass::jog() {
  const uint32_t DEBOUNCE_MS = 20, FIRST_REPEAT_MS = 400, REPEAT_MS = 120, HOLD_MS = 600;

  uint32_t now = millis();
  if (now > 20000) passTrial();
  uint8_t  pin = digitalRead(JOGDECK_PIN_UP)       ? JOGDECK_PIN_UP
                 : digitalRead(JOGDECK_PIN_DOWN)   ? JOGDECK_PIN_DOWN
                 : digitalRead(JOGDECK_PIN_CENTER) ? JOGDECK_PIN_CENTER
                                                   : 0;
  if (pin) _lastTouch = now;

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

  holdPin(JOGDECK_PIN_BCLK, LOW);
  holdPin(JOGDECK_PIN_LRCLK, LOW);
  holdPin(JOGDECK_PIN_DIN, LOW);

  rgb(0, 0, 0);
  delay(1);
  holdPin(JOGDECK_PIN_RGB, LOW);

  // The board drives these two, so just disconnect them
  rtc_gpio_isolate((gpio_num_t)JOGDECK_PIN_BATTERY);
  rtc_gpio_isolate((gpio_num_t)JOGDECK_PIN_CHARGING);

  // Wait until the wheel is let go, or it would wake us straight away
  while (digitalRead(JOGDECK_PIN_UP) || digitalRead(JOGDECK_PIN_CENTER)) delay(10);
  delay(50);

  sleptAt = clockSeconds();
  Serial.flush();
  gpio_deep_sleep_hold_en();
  esp_sleep_enable_ext1_wakeup((1ULL << JOGDECK_PIN_UP) | (1ULL << JOGDECK_PIN_CENTER),
                               ESP_EXT1_WAKEUP_ANY_HIGH);
  if (wakeAfterSeconds) esp_sleep_enable_timer_wakeup(wakeAfterSeconds * 1000000ULL);
  esp_deep_sleep_start();
}

void JogDeckClass::unlockPins() {
  gpio_deep_sleep_hold_dis();
  for (uint8_t pin : lockedPins) gpio_hold_dis((gpio_num_t)pin);
  rtc_gpio_deinit((gpio_num_t)JOGDECK_PIN_UP);
  rtc_gpio_deinit((gpio_num_t)JOGDECK_PIN_CENTER);

  switch (esp_sleep_get_wakeup_cause()) {
    case ESP_SLEEP_WAKEUP_EXT1:
      _wokeBy = esp_sleep_get_ext1_wakeup_status() & (1ULL << JOGDECK_PIN_UP) ? WOKE_UP : WOKE_CENTER;
      break;
    case ESP_SLEEP_WAKEUP_TIMER:
      _wokeBy = WOKE_TIMER;
      break;
    default:
      return;
  }
  int64_t s = clockSeconds() - sleptAt;
  _slept = s > 0 ? s : 0;
}
