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

  Switching off: JogDeck.powerOff(), the "Power off" card of the settings
  menu, or JogDeck.autoOff(minutes). A press of the wheel switches it on.

  JogDeck.display is an LB_Display from the Lonely Binary Display library, so
  everything that library can draw works here.

  MIT License - Lonely Binary
*/
#ifndef LONELY_BINARY_JOGDECK_H
#define LONELY_BINARY_JOGDECK_H

// This library's version: the same number as library.properties and CHANGELOG.md
#define JOGDECK_LIBRARY_VERSION "0.7.1"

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
  JOG_HOLD,      // pressed in and held (0.6 s). With the settings menu set
                 // up (JogDeckSettings or JogDeckApps): when it is let go, before 3 s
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

  // ── Power off ──────────────────────────────────────────────────────────
  // JogDeck has no power switch; this is the next best thing. The speaker
  // goes quiet at once, then a short goodbye on the screen, the light fades
  // out, LED, Wi-Fi and the screen are switched off, and it waits until the
  // wheel is let go. Then
  // deep sleep, until the wheel is pressed in (UP and DOWN do not wake it,
  // so a bump in a bag does not either). The press starts the sketch again
  // from setup(); settings and Wi-Fi are kept as always. Also on USB power.
  // This function does not return.
  // The settings menu has it as "Power off"; "~off" on Serial does it too.
  void powerOff();
  // The program's own last words, e.g. save where it was. Called by
  // powerOff() before the goodbye; it must not wait for the wheel.
  void onPowerOff(void (*fn)()) { _offFn = fn; }
  // Power off after this many minutes without the wheel being touched;
  // 0 (the default) never. Checked in jog(), so the program must call jog().
  // stayAwake() counts from zero again (e.g. while music plays).
  void autoOff(uint16_t minutes) { _autoOffMs = minutes * 60000UL; }
  // After begin(): this start was the press that turned it on again after
  // powerOff() (wokeBy() is then WOKE_CENTER)
  bool wokeFromPowerOff() const { return _fromOff; }
  // The press that wakes JogDeck (from powerOff() or sleep()) is not a
  // command: jog() and held() see nothing until it is let go.
  //
  // Charging while off: plugging in a charger wakes JogDeck (the charger's
  // CHRG pin goes LOW), and begin() shows a charging view instead of starting
  // the program: the battery fills on the screen for 10 s (UP or DOWN shows
  // it again), the RGB light breathes in teal. A press in starts the program.
  // Charged: FULL, the light green for a minute, then off again. Unplugged:
  // off again at once. Powering off (or sleep()) while it charges goes
  // straight to the charging view. A battery that is already full does not
  // pull CHRG low, so plugging in then shows nothing.
  // "~charge" on Serial shows the view (for 20 s as if charging) for testing.
  void showCharging();

  // ── The settings menu ──────────────────────────────────────────────────
  // In a program with JogDeckSettings or JogDeckApps, holding the wheel in
  // for 3 seconds opens the settings menu: Wi-Fi, this program's settings,
  // Apps, About, Power off and Reset. From 0.6 s a ring fills on the screen;
  // let go before it is full and jog() gives the program its JOG_HOLD (so
  // JOG_HOLD comes when the wheel is let go, not while it is still held).
  // While the menu is open, jog() does not return: the menu draws the screen
  // and has the wheel. When it closes, the screen the program had is put
  // back as it was (and the font and text colours too), so a program needs
  // no code for it. Values changed in the menu come like the phone page's:
  // settings.changed() and onChange, after the menu has closed.
  bool menuOpen() const { return _menuOpen; }
  // true once after the menu was on the screen, for a program that wants to
  // draw its screen again itself
  bool menuClosed() { bool c = _menuClosed; _menuClosed = false; return c; }
  // A part where holding in must stay the program's own (a game, a timed
  // light painting): menuPause() ... menuResume(). They can nest.
  void menuPause() { _menuQuiet++; }
  void menuResume() { if (_menuQuiet) _menuQuiet--; }
  bool menuPaused() const { return _menuQuiet > 0; }
  // Open the menu now, e.g. from the program's own menu. False if there is none.
  bool openMenu();
  // For JogDeckSettings and JogDeckApps: what opens the menu, and what runs
  // once it has closed and the program's screen is back
  void setMenu(void (*open)(), void (*closed)() = nullptr) { _menuFn = open; _menuAfter = closed; }
  bool hasMenu() const { return _menuFn != nullptr; }
  // Test without touching the board: a line "~menu" on Serial opens the menu,
  // and in it "~u", "~d", "~c" (press) and "~h" (hold) move the wheel;
  // "~off" powers off (in or out of the menu). Only
  // lines that start with "~" are read, so the program's own Serial is left alone.
  // The next whole "~" line from Serial, without the "~" (nullptr if none)
  const char *serialCommand();

 private:
  void unlockPins();
  JogEvent holdGauge();
  void drawGauge(uint32_t heldMs);
  void saveScreen();
  void restoreScreen();
  void runMenu();
  void goodbye();
  void chargeView();
  void drawCharge(bool full, int percent, int tenths);
  void deepSleep(uint64_t wakePins, uint32_t wakeAfterSeconds);

  void   (*_menuFn)() = nullptr;
  void   (*_menuAfter)() = nullptr;
  bool     _menuOpen = false, _menuClosed = false;
  uint8_t  _menuQuiet = 0;
  uint16_t *_saved = nullptr;                  // the program's screen, while the menu is on it
  bool     _screenSaved = false;
  const LB_Font *_savedFont = nullptr;
  uint32_t _savedFg = 0, _savedBg = 0;
  bool     _savedOpaque = false;
  uint8_t  _savedSize = 1, _savedBright = 100;
  int16_t  _gaugeShown = -1;
  char     _serialLine[80];
  uint8_t  _serialLen = 0;

  uint8_t  _brightness = 100;
  JogWake  _wokeBy = WOKE_NOT;
  uint32_t _slept = 0;
  bool     _upAtStart = false;
  bool     _fromOff = false;
  uint8_t  _chargeMode = 0;                    // 1: the charging view at begin(), 2: its test
  bool     _wakeHeld = false;                  // held(): the wake press is not let go yet
  void   (*_offFn)() = nullptr;
  uint32_t _autoOffMs = 0;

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
