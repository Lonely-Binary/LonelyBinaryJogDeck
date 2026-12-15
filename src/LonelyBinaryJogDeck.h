/*
  LonelyBinaryJogDeck - every part of JogDeck, in one line each.

      #include <LonelyBinaryJogDeck.h>

      void setup() {
        JogDeck.begin();
        JogDeck.display.fillScreen(LB_BLACK);
        JogDeck.display.setTextColor(LB_WHITE);
        JogDeck.display.drawString("Hello", 10, 10);
        JogDeck.display.flush();
      }

      void loop() {
        if (JogDeck.jog() == JOG_UP)  JogDeck.speaker.tone(880, 100);
        if (JogDeck.held(JOG_DOWN))   doWhileHeld();
        if (JogDeck.idle() > 60000)   JogDeck.sleep();
      }

  JogDeck.display is an LB_Display from the Lonely Binary Display library, so
  everything that library can draw works here.

  MIT License - Lonely Binary
*/
#ifndef LONELY_BINARY_JOGDECK_H
#define LONELY_BINARY_JOGDECK_H

// This library's version: the same number as library.properties and CHANGELOG.md
#define JOGDECK_LIBRARY_VERSION "0.6.0"

#include <Arduino.h>
#include <LonelyBinaryDisplay.h>
#include "JogDeckSpeaker.h"

// ── The wiring ───────────────────────────────────────────────────────────────
#define JOGDECK_PIN_CS        10
#define JOGDECK_PIN_DC        9
#define JOGDECK_PIN_RST       13
#define JOGDECK_PIN_MOSI      11
#define JOGDECK_PIN_SCLK      12
#define JOGDECK_PIN_BL        8      // the screen's light, on when LOW
#define JOGDECK_PIN_UP        1
#define JOGDECK_PIN_DOWN      42
#define JOGDECK_PIN_CENTER    2
#define JOGDECK_PIN_BATTERY   6      // half the battery voltage
#define JOGDECK_PIN_CHARGING  14     // LOW while charging
#define JOGDECK_PIN_RGB       48     // the light on the ESP32-S3 board

// What the wheel did
enum JogEvent {
  JOG_NONE,
  JOG_UP,        // pushed up; repeats while you hold it there
  JOG_DOWN,      // pushed down; repeats while you hold it there
  JOG_CENTER,    // pressed in and let go
  JOG_HOLD,      // pressed in and held
};

// What ended the last sleep
enum JogWake {
  WOKE_NOT,      // it did not sleep: power on, upload or reset
  WOKE_UP,
  WOKE_CENTER,
  WOKE_TIMER,    // the time given to sleep() was over
};

class JogDeckClass {
 public:
  LB_Display     display;
  JogDeckSpeaker speaker;

  JogDeckClass() : display(LB_NARROW_225) {}

  // Start everything. Call it first in setup().
  // rotation: 1, or 3 if you hold the board the other way round.
  // Returns false if the screen did not start.
  bool begin(uint8_t rotation = 1);

  // ── Wheel ──────────────────────────────────────────────────────────────
  // What happened since the last call. Never waits: call it on every loop().
  JogEvent jog();
  // Is it held there right now? JOG_UP, JOG_DOWN or JOG_CENTER (JOG_HOLD
  // means the same as JOG_CENTER). For things that go on while you hold:
  //     if (JogDeck.held(JOG_DOWN)) reelIn();
  // A change counts at once and the 20 ms after it are ignored, so it never
  // bounces and even a quick flick is seen. Works with or without jog().
  bool held(JogEvent where);
  // Milliseconds since the wheel was last touched
  uint32_t idle();
  // Count from zero again, for example while music plays
  void stayAwake() { _lastTouch = millis(); }

  // ── Lights ─────────────────────────────────────────────────────────────
  // The light of the screen, 0 (off) to 100
  void brightness(uint8_t percent);
  uint8_t brightness() const { return _brightness; }
  // The RGB light on the ESP32-S3 board, 0 - 255 each. rgb(0, 0, 0) is off.
  void rgb(uint8_t red, uint8_t green, uint8_t blue);

  // ── Battery ────────────────────────────────────────────────────────────
  // With USB in and no battery, these show the charger and not a battery.
  float batteryVolts();
  int   batteryPercent();      // a rough guess, from the voltage
  bool  charging();

  // ── Sleep ──────────────────────────────────────────────────────────────
  // Switch off what can be switched off, and stop. Pressing the wheel in or
  // pushing it UP wakes it (DOWN cannot), and so does the time, if you give
  // one. The sketch then starts again from setup(); only RTC_DATA_ATTR
  // variables keep their values. This function does not return.
  void sleep(uint32_t wakeAfterSeconds = 0);
  // After begin(): what woke us, and how long we slept
  JogWake  wokeBy() const { return _wokeBy; }
  uint32_t sleptSeconds() const { return _slept; }
  // The wheel was held UP when JogDeck was powered on or reset (JogDeckApps opens the Apps screen then)
  bool upAtStart() const { return _upAtStart; }

 private:
  void unlockPins();

  uint8_t  _brightness = 100;
  JogWake  _wokeBy = WOKE_NOT;
  uint32_t _slept = 0;
  bool     _upAtStart = false;

  uint32_t _lastTouch = 0;
  uint8_t  _candidate = 0, _pressed = 0;       // the pin in use, 0 = none
  uint32_t _candidateAt = 0, _pressedAt = 0, _nextRepeat = 0;
  bool     _held = false;
  bool     _ignore = true;                     // until the wheel is let go once
  bool     _heldNow[3] = {false, false, false}; // held(): up, down, center
  uint32_t _heldAt[3] = {0, 0, 0};
};

extern JogDeckClass JogDeck;

#endif  // LONELY_BINARY_JOGDECK_H
