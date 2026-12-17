/*
  JogDeckMenu - the settings menu on JogDeck itself.

  Nothing to call: JogDeckSettings and JogDeckApps set it up, and holding the
  wheel in for 3 seconds opens it (see JogDeckSettings.h for what it holds and
  LonelyBinaryJogDeck.h for how it shares the screen with the program).
  settings.openMenu() or JogDeck.openMenu() open it from a program's own menu.

  MIT License - Lonely Binary
*/
#ifndef JOGDECK_MENU_H
#define JOGDECK_MENU_H

#include <Arduino.h>
#include <functional>
#include <LonelyBinaryJogDeck.h>

class JogDeckSettings;

class JogDeckMenu {
 public:
  // Runs the whole menu and returns when it is closed (JogDeck.openMenu() calls it)
  static void open();
  // After it has closed and the program's screen is back: the program's onChange
  static void closed();

 private:
  enum Key : uint8_t { K_NONE, K_UP, K_DOWN, K_PRESS, K_HOLD, K_TEXT, K_CLOSE };
  // One card: what a list shows for item i
  struct Card {
    String top, name, detail;    // top: the heading, if not the list's own
    lb_color_t color;
    int8_t bars = -1;            // Wi-Fi signal 0 - 4, or -1 for none
  };
  typedef std::function<void(int, Card &)> Fill;

  explicit JogDeckMenu(JogDeckSettings *s) : _s(s) {}
  void run();

  // the wheel (and "~" lines on Serial); keeps the page and the Wi-Fi going
  Key  key();
  void waitRelease();
  Key  waitKey(uint32_t ms);

  // screens
  int  pick(const String &title, int count, int start, Fill fill, uint32_t refreshMs = 0);
  void drawCard(const String &title, int i, int count, const Card &c);
  void message(const char *top, const String &line1, const String &line2, lb_color_t color);
  bool confirm(const char *top, const String &line1, const char *yes);
  void say(const String &line);

  // the parts
  void wifi();
  void nearby();
  void forget();
  bool join(const char *ssid, const char *pass);
  bool typeText(const String &title, String &text, size_t most);
  void phone(const String &what);
  void about();
  void powerOff();
  void reset();
  void programSettings();
  void edit(int field);
  void editNumber(int field);
  void editTime(int field);
  void editChoice(int field);
  void editZone(int field);
  String valueText(int field);
  bool  phoneOnly(int field);

  // Wi-Fi
  void radioOn();
  void startScan();
  bool scanning();
  void readScan();
  int  signalBars(int rssi) { return rssi > -55 ? 4 : rssi > -65 ? 3 : rssi > -75 ? 2 : 1; }

  JogDeckSettings *_s;
  bool     _closing = false, _radioByMenu = false, _wifiByMenu = false, _setupByMenu = false;
  uint32_t _lastKey = 0;
  String   _typed;                       // from "~t text"
  uint32_t _said = 0;                    // what was last printed on Serial
  int      _bright = -1, _volume = -1, _zone = -1;   // fields shown at the top

  struct Seen { String ssid; int rssi; bool open; };
  static const int MAX_SEEN = 20;
  Seen     _seen[MAX_SEEN];
  int      _seenCount = 0;
  bool     _scanned = false;
  uint32_t _scanAt = 0;
  static inline JogDeckSettings *_last = nullptr;
};

#endif
