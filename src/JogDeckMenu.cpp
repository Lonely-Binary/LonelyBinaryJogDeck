// JogDeckMenu - the settings menu on JogDeck itself. See JogDeckSettings.h.
#include "JogDeckMenu.h"
#include "JogDeckSettings.h"
#include "JogDeckApps.h"
#include <WiFi.h>
#include <LittleFS.h>
#include <nvs_flash.h>

// Colours, as on the Apps screens; the brand teal for what is filled in.
static const lb_color_t C_TEAL  = LB_RGB(32, 178, 186);       // headings
static const lb_color_t C_BRAND = LB_RGB(0x14, 0x89, 0x8F);   // bars, the chosen letter
static const lb_color_t C_MUTED = LB_RGB(140, 160, 160);
static const lb_color_t C_DIM   = LB_RGB(70, 84, 86);
static const lb_color_t C_AMBER = LB_RGB(245, 166, 35);
static const lb_color_t C_ERR   = LB_RGB(250, 120, 80);

static const uint32_t IDLE_MS = 120000;       // not used for 2 minutes: it closes

// ── Text (the 8 x 16 font: 35 letters across) ───────────────────────────────

static void text(int16_t x, int16_t y, const String &s, lb_color_t c, uint8_t size = 1) {
  LB_Display &d = JogDeck.display;
  d.setFont(&LB_Font8x16);
  d.setTextSize(size);
  d.setTextColor(c);
  d.drawString(s.c_str(), x, y);
}

static void textRight(int16_t y, const String &s, lb_color_t c) {
  text(284 - 6 - 8 * (int16_t)s.length(), y, s, c);
}

// Cut to n letters, with ".." at the end when it was longer
static String fit(const String &s, size_t n) {
  if (s.length() <= n) return s;
  return s.substring(0, n - 2) + "..";
}

static String upper(const String &s) {
  String t = s;
  t.toUpperCase();
  return t;
}

// Two lines of at most n letters, broken at a space
static void wrap(const String &s, size_t n, String &a, String &b) {
  if (s.length() <= n) { a = s; b = ""; return; }
  int cut = s.lastIndexOf(' ', n);
  if (cut <= 0) cut = n;
  a = s.substring(0, cut);
  b = s.substring(cut);
  b.trim();
  b = fit(b, n);
}

// "A|B|C" -> the options, each trimmed
static int options(const char *s, String *out, int most) {
  int n = 0;
  while (s && *s && n < most) {
    const char *bar = strchr(s, '|');
    out[n] = "";
    out[n].concat(s, bar ? bar - s : strlen(s));
    out[n++].trim();
    if (!bar) break;
    s = bar + 1;
  }
  return n;
}

static bool startsWith(const char *s, const char *with) { return s && !strncasecmp(s, with, strlen(with)); }

// Time zones for a text field that holds a POSIX TZ string
struct Zone { const char *city, *tz; };
static const Zone ZONES[] = {
  {"UTC", "UTC0"},
  {"London, Dublin, Lisbon", "GMT0BST,M3.5.0/1,M10.5.0"},
  {"Paris, Berlin, Rome", "CET-1CEST,M3.5.0,M10.5.0/3"},
  {"Athens, Helsinki, Kyiv", "EET-2EEST,M3.5.0/3,M10.5.0/4"},
  {"Johannesburg", "SAST-2"},
  {"Moscow, Istanbul", "MSK-3"},
  {"Dubai", "<+04>-4"},
  {"Karachi", "PKT-5"},
  {"India", "IST-5:30"},
  {"Bangkok, Jakarta", "<+07>-7"},
  {"Singapore, Perth", "<+08>-8"},
  {"China", "CST-8"},
  {"Hong Kong", "HKT-8"},
  {"Tokyo", "JST-9"},
  {"Seoul", "KST-9"},
  {"Adelaide", "ACST-9:30ACDT,M10.1.0,M4.1.0/3"},
  {"Brisbane", "AEST-10"},
  {"Sydney, Melbourne", "AEST-10AEDT,M10.1.0,M4.1.0/3"},
  {"Auckland", "NZST-12NZDT,M9.5.0,M4.1.0/3"},
  {"Honolulu", "HST10"},
  {"Anchorage", "AKST9AKDT,M3.2.0,M11.1.0"},
  {"Los Angeles, Vancouver", "PST8PDT,M3.2.0,M11.1.0"},
  {"Phoenix", "MST7"},
  {"Denver", "MST7MDT,M3.2.0,M11.1.0"},
  {"Chicago, Mexico City", "CST6CDT,M3.2.0,M11.1.0"},
  {"New York, Toronto", "EST5EDT,M3.2.0,M11.1.0"},
  {"Sao Paulo, Buenos Aires", "<-03>3"},
};
static const int ZONE_COUNT = sizeof(ZONES) / sizeof(ZONES[0]);

// ── Start and end ────────────────────────────────────────────────────────────

void JogDeckMenu::open() {
  JogDeckSettings *s = JogDeckSettings::active();
  if (!s && JogDeckApps.begun()) s = JogDeckApps.settingsForMenu();
  if (!s) return;
  if (!s->_loaded) s->load();
  _last = s;
  Serial.println("Menu: open (~u ~d ~c ~h move, ~close closes)");
  JogDeckMenu m(s);
  m.run();
  Serial.println("Menu: closed");
}

void JogDeckMenu::closed() {
  JogDeckSettings *s = _last;
  if (!s || !s->_changePending) return;
  s->_changePending = false;
  if (s->_onChange) s->_onChange();
}

void JogDeckMenu::run() {
  bool wifiWas = _s->_wifiOn, radioWasOff = WiFi.getMode() == WIFI_MODE_NULL;
  _lastKey = millis();

  // Brightness, volume and time zone go at the top, if the program has them
  for (int i = 0; i < _s->_count; i++) {
    const JogDeckSettings::Field &f = _s->_fields[i];
    bool numberish = f.type == JogDeckSettings::T_NUMBER || f.type == JogDeckSettings::T_CHOICE;
    if (_bright < 0 && numberish && (!strcmp(f.key, "bright") || startsWith(f.label, "Brightness") ||
                                     startsWith(f.label, "Screen brightness")))
      _bright = i;
    else if (_volume < 0 && numberish && (!strcmp(f.key, "volume") || startsWith(f.label, "Volume")))
      _volume = i;
    else if (_zone < 0 && (f.type == JogDeckSettings::T_CHOICE || f.type == JogDeckSettings::T_TEXT) &&
             (!strcmp(f.key, "tz") || !strcmp(f.key, "zone") || startsWith(f.label, "Time zone")))
      _zone = i;
  }
  int own = _s->_count - (_bright >= 0) - (_volume >= 0) - (_zone >= 0);

  enum Item : uint8_t { I_WIFI, I_BRIGHT, I_VOLUME, I_ZONE, I_PROGRAM, I_APPS, I_ABOUT, I_POWER, I_RESET };
  Item items[9];
  int n = 0;
  items[n++] = I_WIFI;
  if (_bright >= 0) items[n++] = I_BRIGHT;
  if (_volume >= 0) items[n++] = I_VOLUME;
  if (_zone >= 0) items[n++] = I_ZONE;
  if (own > 0) items[n++] = I_PROGRAM;
  if (JogDeckApps.begun()) items[n++] = I_APPS;
  items[n++] = I_ABOUT;
  items[n++] = I_POWER;
  items[n++] = I_RESET;

  auto fill = [&](int i, Card &c) {
    switch (items[i]) {
      case I_WIFI:
        c.name = "Wi-Fi";
        if (_s->online()) {
          c.detail = String("On ") + _s->_ssid;
          c.color = C_TEAL;
          c.bars = signalBars(WiFi.RSSI());
        } else if (_s->_ap) {
          c.detail = "Setup network open";
          c.color = C_AMBER;
        } else {
          c.detail = _s->_netSaved ? (_s->_wifiOn ? "Joining..." : "Not connected") : "No network saved yet";
        }
        break;
      case I_BRIGHT: c.name = "Brightness"; c.detail = valueText(_bright); c.color = C_TEAL; break;
      case I_VOLUME: c.name = "Volume"; c.detail = valueText(_volume); c.color = C_TEAL; break;
      case I_ZONE: c.name = "Time zone"; c.detail = valueText(_zone); c.color = C_TEAL; break;
      case I_PROGRAM:
        c.name = _s->_program;
        c.detail = String(own) + (own == 1 ? " setting" : " settings") + " of this program";
        break;
      case I_APPS:
        c.name = "Apps";
        if (JogDeckApps.updateAvailable()) { c.detail = String("Update to ") + JogDeckApps.latest(); c.color = C_AMBER; }
        else c.detail = "Update, or install another";
        break;
      case I_ABOUT:
        c.name = "About";
        c.detail = String(_s->_program) + (_s->_version ? String(" ") + _s->_version : String());
        break;
      case I_POWER: c.name = "Power off"; c.detail = "Press the wheel in to start again"; break;
      case I_RESET: c.name = "Reset"; c.detail = "Forget Wi-Fi, factory reset"; break;
    }
  };

  waitRelease();
  int sel = 0;
  while (!_closing) {
    int i = pick("Settings", n, sel, fill, 1000);
    if (i < 0) break;
    sel = i;
    switch (items[i]) {
      case I_WIFI: wifi(); break;
      case I_BRIGHT: edit(_bright); break;
      case I_VOLUME: edit(_volume); break;
      case I_ZONE: edit(_zone); break;
      case I_PROGRAM: programSettings(); break;
      case I_APPS:
        JogDeckApps.open();               // installing restarts JogDeck instead of coming back
        break;
      case I_ABOUT: about(); break;
      case I_POWER: powerOff(); break;
      case I_RESET: reset(); break;
    }
  }

  // Wi-Fi as the program had it
  if (!wifiWas && _s->_wifiOn) _s->end();
  else if (!_s->_wifiOn && radioWasOff && WiFi.getMode() != WIFI_MODE_NULL) {
    WiFi.scanDelete();
    WiFi.mode(WIFI_OFF);
  }
  _s->_shownHash = 0;                     // the program's screenChanged() says to draw again
}

// ── The wheel ────────────────────────────────────────────────────────────────

JogDeckMenu::Key JogDeckMenu::key() {
  if (_closing) return K_CLOSE;
  _s->loop();                             // the phone page and the Wi-Fi keep going
  Key k = K_NONE;
  switch (JogDeck.jog()) {
    case JOG_UP: k = K_UP; break;
    case JOG_DOWN: k = K_DOWN; break;
    case JOG_CENTER: k = K_PRESS; break;
    case JOG_HOLD: k = K_HOLD; break;
    default: break;
  }
  if (k == K_NONE) {
    if (const char *c = JogDeck.serialCommand()) {
      if (!strcmp(c, "u")) k = K_UP;
      else if (!strcmp(c, "d")) k = K_DOWN;
      else if (!strcmp(c, "c")) k = K_PRESS;
      else if (!strcmp(c, "h")) k = K_HOLD;
      else if (!strncmp(c, "t ", 2)) { _typed = c + 2; k = K_TEXT; }
      else if (!strcmp(c, "close")) { _closing = true; k = K_CLOSE; }
      else if (!strcmp(c, "off")) { if (_s->_wifiOn) _s->end(); JogDeck.powerOff(); }
      else Serial.println("Menu: ~u ~d ~c ~h, ~t text, ~close, ~off");
    }
  }
  uint32_t now = millis();
  if (k != K_NONE) _lastKey = now;
  else if (now - _lastKey > IDLE_MS) {
    Serial.println("Menu: not used for 2 minutes");
    _closing = true;
    k = K_CLOSE;
  }
  JogDeck.stayAwake();
  delay(5);
  return k;
}

void JogDeckMenu::waitRelease() {
  while (digitalRead(JOGDECK_PIN_UP) || digitalRead(JOGDECK_PIN_DOWN) || digitalRead(JOGDECK_PIN_CENTER)) {
    _s->loop();
    JogDeck.stayAwake();
    delay(10);
  }
  delay(30);
  while (JogDeck.jog() != JOG_NONE) delay(5);
}

JogDeckMenu::Key JogDeckMenu::waitKey(uint32_t ms) {
  for (uint32_t t0 = millis(); millis() - t0 < ms;) {
    Key k = key();
    if (k != K_NONE) return k;
  }
  return K_NONE;
}

void JogDeckMenu::say(const String &line) {
  uint32_t h = 2166136261u;                                 // FNV-1a: print each screen once
  for (const char *p = line.c_str(); *p; p++) h = (h ^ (uint8_t)*p) * 16777619u;
  if (h == _said) return;
  _said = h;
  Serial.print("Menu: ");
  Serial.println(line);
}

// ── Screens ──────────────────────────────────────────────────────────────────

void JogDeckMenu::drawCard(const String &title, int i, int count, const Card &c) {
  LB_Display &d = JogDeck.display;
  d.fillScreen(LB_BLACK);
  String top = upper(c.top.length() ? c.top : title);
  text(6, 4, fit(top, count > 1 ? 26 : 33), C_TEAL);
  if (count > 1) textRight(4, String(i + 1) + "/" + count, C_MUTED);
  if (c.name.length() <= 16) {
    text(6, 22, c.name, LB_WHITE, 2);
  } else {
    String a, b;
    wrap(c.name, 32, a, b);
    text(6, 22, a, LB_WHITE);
    text(6, 38, b, LB_WHITE);
  }
  text(6, 58, fit(c.detail, c.bars >= 0 ? 28 : 31), c.color);
  if (c.bars >= 0)                                          // the Wi-Fi signal
    for (int k = 0; k < 4; k++) {
      int16_t h = 3 + 3 * k;
      d.fillRect(238 + 5 * k, 72 - h, 3, h, k < c.bars ? C_BRAND : C_DIM);
    }
  if (count > 1) {                                          // the wheel is on the right
    d.fillTriangle(274, 26, 270, 32, 278, 32, C_DIM);
    d.fillTriangle(274, 50, 270, 44, 278, 44, C_DIM);
  }
  d.flush();
  say(top + " " + (i + 1) + "/" + count + " | " + c.name + " | " + c.detail +
      (c.bars >= 0 ? String(" (") + c.bars + "/4)" : String()));
}

// A list of cards: UP / DOWN move, press returns the one shown, hold returns -1
int JogDeckMenu::pick(const String &title, int count, int start, Fill fill, uint32_t refreshMs) {
  if (count <= 0) return -1;
  int sel = constrain(start, 0, count - 1);
  bool redraw = true;
  uint32_t drawnAt = 0;
  for (;;) {
    if (redraw || (refreshMs && millis() - drawnAt >= refreshMs)) {
      Card c;
      c.color = C_MUTED;
      fill(sel, c);
      drawCard(title, sel, count, c);
      redraw = false;
      drawnAt = millis();
    }
    Key k = key();
    if (k == K_UP)   { sel = (sel + count - 1) % count; redraw = true; }
    if (k == K_DOWN) { sel = (sel + 1) % count; redraw = true; }
    if (k == K_PRESS) return sel;
    if (k == K_HOLD || k == K_CLOSE) return -1;
  }
}

void JogDeckMenu::message(const char *top, const String &line1, const String &line2, lb_color_t color) {
  LB_Display &d = JogDeck.display;
  d.fillScreen(LB_BLACK);
  text(6, 4, top, color);
  if (line1.length()) text(6, 28, fit(line1, 34), LB_WHITE);
  if (line2.length()) text(6, 52, fit(line2, 34), C_MUTED);
  d.flush();
  say(String(top) + " | " + line1 + " | " + line2);
}

// Asked before doing something: press = yes; hold (or a move) = no
bool JogDeckMenu::confirm(const char *top, const String &line1, const char *yes) {
  LB_Display &d = JogDeck.display;
  d.fillScreen(LB_BLACK);
  text(6, 4, top, C_AMBER);
  String a, b;
  wrap(line1, 34, a, b);
  text(6, 22, a, LB_WHITE);
  text(6, 38, b, LB_WHITE);
  String hint = String("PRESS: ") + yes;
  text(6, 58, hint, C_TEAL);
  textRight(58, "HOLD: no", C_MUTED);
  d.flush();
  say(String(top) + " | " + line1 + " | " + hint + "  HOLD: no");
  for (;;) {
    Key k = key();
    if (k == K_PRESS) return true;
    if (k == K_HOLD || k == K_UP || k == K_DOWN || k == K_CLOSE) return false;
  }
}

// ── Wi-Fi ────────────────────────────────────────────────────────────────────

void JogDeckMenu::radioOn() {
  if (WiFi.getMode() == WIFI_MODE_NULL) {
    WiFi.persistent(false);
    WiFi.mode(WIFI_STA);
    _radioByMenu = true;
  }
}

void JogDeckMenu::startScan() {
  radioOn();
  _scanned = false;
  _seenCount = 0;
  WiFi.scanDelete();
  if (WiFi.scanNetworks(true) == WIFI_SCAN_FAILED) {       // busy joining: stop that, then look
    if (!_s->online() && _s->_join != JogDeckSettings::J_CONNECTING) WiFi.disconnect(false, false);
    delay(100);
    WiFi.scanNetworks(true);
  }
  _scanAt = millis();
}

bool JogDeckMenu::scanning() {
  return !_scanned && WiFi.scanComplete() == WIFI_SCAN_RUNNING && millis() - _scanAt < 15000;
}

// The networks found, strongest first, each name once
void JogDeckMenu::readScan() {
  int n = WiFi.scanComplete();
  _seenCount = 0;
  _scanned = true;
  if (n <= 0) return;
  int order[n];
  for (int i = 0; i < n; i++) order[i] = i;
  for (int i = 1; i < n; i++)
    for (int j = i; j > 0 && WiFi.RSSI(order[j]) > WiFi.RSSI(order[j - 1]); j--) std::swap(order[j], order[j - 1]);
  for (int i = 0; i < n && _seenCount < MAX_SEEN; i++) {
    String name = WiFi.SSID(order[i]);
    if (!name.length()) continue;
    bool dup = false;
    for (int j = 0; j < _seenCount && !dup; j++) dup = _seen[j].ssid == name;
    if (dup) continue;
    _seen[_seenCount++] = {name, (int)WiFi.RSSI(order[i]), WiFi.encryptionType(order[i]) == WIFI_AUTH_OPEN};
  }
}

void JogDeckMenu::wifi() {
  startScan();
  int sel = 0;
  while (!_closing) {
    int saved = _s->_netSaved;
    int count = saved + 2 + (saved ? 1 : 0);                // the saved ones, Nearby, Phone, Forget
    auto fill = [&](int i, Card &c) {
      if (!_scanned && !scanning()) readScan();
      if (i < saved) {
        const char *ssid = _s->_nets[i].ssid;
        c.name = ssid;
        int seen = -1;
        for (int j = 0; j < _seenCount; j++)
          if (_seen[j].ssid == ssid) seen = j;
        if (_s->online() && WiFi.SSID() == ssid) {
          c.detail = "In use now";
          c.color = C_TEAL;
          c.bars = signalBars(WiFi.RSSI());
        } else if (seen >= 0) {
          c.detail = "In range. PRESS: use it now";
          c.color = LB_WHITE;
          c.bars = signalBars(_seen[seen].rssi);
        } else {
          c.detail = _scanned ? "Not in range" : "Looking...";
        }
        if (saved > 1) c.top = String("Wi-Fi: saved, ") + (i == 0 ? "tried first" : "in this order");
      } else if (i == saved) {
        c.name = "Nearby networks";
        c.detail = _scanned ? String(_seenCount) + " found. PRESS: join one" : "Looking...";
      } else if (i == saved + 1) {
        c.name = "Add on your phone";
        c.detail = "The QR code of the settings page";
      } else {
        c.name = "Forget a network";
        c.detail = String(saved) + " saved";
      }
    };
    int i = pick("Wi-Fi", count, sel, fill, 700);
    if (i < 0) return;
    sel = i;
    if (i < saved) { String ssid = _s->_nets[i].ssid; join(ssid.c_str(), ""); }
    else if (i == saved) nearby();
    else if (i == saved + 1) phone("Add a Wi-Fi network");
    else forget();
  }
}

void JogDeckMenu::nearby() {
  if (!_scanned && !scanning()) startScan();
  int sel = 0;
  while (!_closing) {
    if (scanning()) {
      message("NEARBY", "Looking for networks...", "HOLD: back", C_TEAL);
      while (scanning()) {
        Key k = key();
        if (k == K_HOLD || k == K_CLOSE) return;
      }
    }
    if (!_scanned) readScan();
    int count = _seenCount + 1;                             // and "Look again"
    auto fill = [&](int i, Card &c) {
      if (i == _seenCount) {
        c.name = "Look again";
        c.detail = _seenCount ? "PRESS: look for networks again" : "Nothing found. PRESS: look again";
        return;
      }
      const Seen &w = _seen[i];
      int at = _s->findNet(w.ssid.c_str());
      c.name = w.ssid;
      c.bars = signalBars(w.rssi);
      if (_s->online() && WiFi.SSID() == w.ssid) { c.detail = "In use now"; c.color = C_TEAL; }
      else if (at >= 0) { c.detail = "Saved. PRESS: use it now"; c.color = LB_WHITE; }
      else if (w.open) { c.detail = "Open. PRESS: join"; c.color = LB_WHITE; }
      else c.detail = "Password. PRESS: join";
    };
    int i = pick("Nearby", count, sel, fill);
    if (i < 0) return;
    sel = i;
    if (i == _seenCount) { startScan(); continue; }
    String ssid = _seen[i].ssid;
    if (_s->findNet(ssid.c_str()) >= 0 || _seen[i].open) { join(ssid.c_str(), ""); continue; }
    // A password: typed with the wheel, or on the phone
    auto how = [&](int k, Card &c) {
      c.top = String("Password for ") + ssid;
      if (k == 0) { c.name = "Type it here"; c.detail = "Letter by letter with the wheel"; }
      else { c.name = "Type it on phone"; c.detail = "Scan the QR code, add it there"; }
    };
    int way = pick("Password", 2, 0, how);
    if (way == 0) {
      String pass;
      if (typeText(String("Password ") + ssid, pass, 63) && pass.length()) join(ssid.c_str(), pass.c_str());
    } else if (way == 1) {
      phone(String("Add ") + ssid);
    }
  }
}

void JogDeckMenu::forget() {
  int sel = 0;
  while (!_closing && _s->_netSaved) {
    auto fill = [&](int i, Card &c) {
      c.name = _s->_nets[i].ssid;
      c.detail = "PRESS: forget it";
    };
    int i = pick("Forget a network", _s->_netSaved, sel, fill);
    if (i < 0) return;
    sel = i;
    String ssid = _s->_nets[i].ssid;
    if (!confirm("FORGET THIS NETWORK?", ssid, "forget")) continue;
    _s->forgetNet(i);
    message("FORGOTTEN", ssid, "Its password is gone from JogDeck.", C_TEAL);
    waitKey(1500);
    if (sel >= _s->_netSaved) sel = 0;
  }
}

// Join now, and say how it went. Returns true when it worked.
bool JogDeckMenu::join(const char *ssid, const char *pass) {
  if (!_s->_wifiOn) {                     // the program had Wi-Fi off: run() turns it off again
    _s->startWifi();
    _s->startServer();
    _wifiByMenu = true;
  }
  _s->startJoin(ssid, pass);
  uint32_t t0 = millis(), shownAt = 0;
  int dots = 0;
  while (_s->_join == JogDeckSettings::J_CONNECTING && millis() - t0 < 30000) {
    if (millis() - shownAt > 400) {
      shownAt = millis();
      message("JOINING", ssid, String("Please wait") + String("...").substring(0, dots++ % 4), C_TEAL);
    }
    Key k = key();
    if (k == K_HOLD || k == K_CLOSE) return false;          // it goes on trying by itself
  }
  switch (_s->_join) {
    case JogDeckSettings::J_CONNECTED:
      message("CONNECTED", ssid, String("IP ") + WiFi.localIP().toString() + "  jogdeck.local", C_TEAL);
      waitKey(2500);
      return true;
    case JogDeckSettings::J_BADPW:
      message("WRONG PASSWORD", ssid, "Nothing was saved. Try again.", C_ERR);
      break;
    case JogDeckSettings::J_NOTFOUND:
      message("CAN'T JOIN", ssid, "Not found, or it did not answer.", C_ERR);
      break;
    default:
      message("STILL TRYING", ssid, "It goes on in the background.", C_AMBER);
      break;
  }
  waitKey(4000);
  return false;
}

// Letters one at a time: UP / DOWN go through them, press adds one, hold for Done and more
bool JogDeckMenu::typeText(const String &title, String &out, size_t most) {
  static const char *const SETS[] = {"abcdefghijklmnopqrstuvwxyz", "ABCDEFGHIJKLMNOPQRSTUVWXYZ", "0123456789",
                                     " !\"#$%&'()*+,-./:;<=>?@[\\]^_`{|}~"};
  String ring;
  int starts[4];
  for (int i = 0; i < 4; i++) { starts[i] = ring.length(); ring += SETS[i]; }
  const int N = ring.length();
  int at = 0;
  String typed = out;
  bool redraw = true;
  LB_Display &d = JogDeck.display;
  while (!_closing) {
    if (redraw) {
      redraw = false;
      d.fillScreen(LB_BLACK);
      text(6, 4, fit(upper(title), 22), C_TEAL);
      textRight(4, "HOLD: more", C_MUTED);
      String shown = typed.length() > 32 ? ".." + typed.substring(typed.length() - 30) : typed;
      text(6, 20, shown + "_", LB_WHITE);
      for (int k = -6; k <= 6; k++) {                     // the letters, the chosen one in the middle
        char ch = ring[(at + k + N) % N];
        int16_t x = 134 + k * 22;
        if (k == 0) d.fillRoundRect(x - 5, 38, 26, 37, 4, C_BRAND);
        lb_color_t col = k == 0 ? LB_WHITE : abs(k) <= 2 ? C_MUTED : C_DIM;
        if (ch == ' ') text(x, 50, "sp", col);
        else { char s[2] = {ch, 0}; text(x, 41, s, col, 2); }
      }
      d.flush();
      char now = ring[at];
      say(String("type ") + title + " | " + typed.length() + " letters | at '" + (now == ' ' ? String("space") : String(now)) + "'");
    }
    Key k = key();
    if (k == K_DOWN) { at = (at + 1) % N; redraw = true; }
    else if (k == K_UP) { at = (at + N - 1) % N; redraw = true; }
    else if (k == K_PRESS) { if (typed.length() < most) typed += ring[at]; redraw = true; }
    else if (k == K_TEXT) { typed += _typed; if (typed.length() > most) typed = typed.substring(0, most); redraw = true; }
    else if (k == K_CLOSE) return false;
    else if (k == K_HOLD) {
      static const char *const NAMES[] = {"Done", "Delete the last", "abc", "ABC", "123", "#+=", "Clear all", "Cancel"};
      auto fill = [&](int i, Card &c) {
        c.top = title;
        c.name = NAMES[i];
        switch (i) {
          case 0: c.detail = typed.length() ? String("Use these ") + typed.length() + " letters" : "Nothing typed yet"; c.color = C_TEAL; break;
          case 1: c.detail = typed.length() ? String("Take off '") + typed[typed.length() - 1] + "'" : "Nothing to delete"; break;
          case 2: c.detail = "Small letters"; break;
          case 3: c.detail = "Capitals"; break;
          case 4: c.detail = "Digits"; break;
          case 5: c.detail = "Space and symbols"; break;
          case 6: c.detail = "Start again"; break;
          default: c.detail = "Leave without it"; break;
        }
      };
      int i = pick(title, 8, 0, fill);
      redraw = true;
      switch (i) {
        case 0: out = typed; return true;
        case 1: if (typed.length()) typed.remove(typed.length() - 1); break;
        case 2: case 3: case 4: case 5: at = starts[i - 2]; break;
        case 6: typed = ""; break;
        case 7: return false;
        default: break;                                     // hold: back to typing
      }
    }
  }
  return false;
}

// The QR code of the settings page (or of the setup network) until press or hold
void JogDeckMenu::phone(const String &what) {
  bool opened = false;
  if (!_s->online() && !_s->_ap) {
    if (!confirm("NOT ON WI-FI", "Open the setup network JogDeck-XXXX for your phone?", "open it")) return;
    _s->openSetup();
    opened = true;
  }
  LB_Display &d = JogDeck.display;
  String shown;
  uint32_t drawnAt = 0;
  while (!_closing) {
    bool page = _s->online() && !_s->_ap;
    String l1 = what.length() ? what : String("Settings page");
    String l2 = page ? String("Scan, or open") : String(_s->message(1));
    String l3 = page ? WiFi.localIP().toString() : String(_s->message(2));
    String l4 = page ? String("jogdeck.local") : String("HOLD: back");
    String all = l1 + l2 + l3 + l4;
    if (all != shown || millis() - drawnAt > 5000) {
      shown = all;
      drawnAt = millis();
      d.fillScreen(LB_BLACK);
      _s->drawQr(1, 1);
      text(86, 2, fit(l1, 24), C_TEAL);
      text(86, 20, fit(l2, 24), LB_WHITE);
      text(86, 38, fit(l3, 24), page ? C_TEAL : LB_WHITE);
      text(86, 56, fit(l4, 24), C_MUTED);
      d.flush();
      say(String("PHONE | ") + l1 + " | " + l2 + " | " + l3 + " | " + l4);
    }
    Key k = key();
    if (k == K_PRESS || k == K_HOLD || k == K_CLOSE) break;
  }
  if (opened && !_s->_savedWifi) _s->closeSetup();         // nothing was set up: as it was
}

// ── About and Reset ──────────────────────────────────────────────────────────

void JogDeckMenu::about() {
  LB_Display &d = JogDeck.display;
  uint32_t drawnAt = 0;
  while (!_closing) {
    if (!drawnAt || millis() - drawnAt > 2000) {
      drawnAt = millis();
      bool on = _s->online();
      d.fillScreen(LB_BLACK);
      int16_t x = 6;
      _s->updateScreenText();
      if (_s->_qrSize) { _s->drawQr(1, 1); x = 86; }
      String prog = String(_s->_program) + (_s->_version ? String(" ") + _s->_version : String());
      String batt = JogDeck.charging() ? String("USB") : String(JogDeck.batteryPercent()) + "%";
      text(x, 2, fit(prog, (278 - x) / 8 - batt.length() - 1), LB_WHITE);
      textRight(2, batt, C_MUTED);
      text(x, 20, "Library " JOGDECK_LIBRARY_VERSION, C_MUTED);
      text(x, 38, on ? WiFi.localIP().toString() : String(_s->_ap ? "Setup network open" : "Not on Wi-Fi"),
           on ? C_TEAL : C_MUTED);
      text(x, 56, on ? String("jogdeck.local") : String(_s->_ap ? _s->apName() : ""), C_MUTED);
      d.flush();
      say(String("ABOUT | ") + prog + " | library " JOGDECK_LIBRARY_VERSION " | " +
          (on ? WiFi.localIP().toString() + " jogdeck.local" : String("not on Wi-Fi")) + " | battery " + batt);
    }
    Key k = key();
    if (k == K_PRESS || k == K_HOLD || k == K_CLOSE) return;
  }
}

// Asked once; press: off, until the wheel is pressed in again
void JogDeckMenu::powerOff() {
  if (!confirm("POWER OFF?", "Press the wheel in to start it again.", "power off")) return;
  if (_s->_wifiOn) _s->end();
  JogDeck.powerOff();
}

void JogDeckMenu::reset() {
  int sel = 0;
  while (!_closing) {
    auto fill = [&](int i, Card &c) {
      if (i == 0) {
        c.name = "Forget all Wi-Fi";
        c.detail = String(_s->_netSaved) + " saved, for every program";
      } else {
        c.name = "Factory reset";
        c.detail = "All settings, Wi-Fi and files";
      }
    };
    int i = pick("Reset", 2, sel, fill);
    if (i < 0) return;
    sel = i;
    if (i == 0) {
      if (!confirm("FORGET ALL WI-FI?", "Every saved network, for every program.", "forget") ||
          !confirm("ARE YOU SURE?", "You set Wi-Fi up again on your phone.", "yes, forget"))
        continue;
      _s->forgetWifi();                                     // and opens setup
      message("WI-FI FORGOTTEN", "Join JogDeck's setup network", "with your phone to add one.", C_TEAL);
      waitKey(2000);
      phone("Set up Wi-Fi");
    } else {
      if (!confirm("FACTORY RESET?", "Every program's settings, Wi-Fi and files.", "reset") ||
          !confirm("REALLY? NO WAY BACK.", "JogDeck restarts as new. The program stays.", "reset now"))
        continue;
      message("RESETTING", "Clearing settings, Wi-Fi and files", "Back in a few seconds.", C_AMBER);
      Serial.println("Menu: factory reset");
      if (_s->_wifiOn) _s->end();
      if (_s->mountFiles()) LittleFS.format();
      nvs_flash_erase();
      delay(300);
      ESP.restart();
    }
  }
}

// ── This program's settings ─────────────────────────────────────────────────

bool JogDeckMenu::phoneOnly(int i) {
  const JogDeckSettings::Field &f = _s->_fields[i];
  switch (f.type) {
    case JogDeckSettings::T_NUMBER: case JogDeckSettings::T_TOGGLE:
    case JogDeckSettings::T_CHOICE: case JogDeckSettings::T_TIME:
      return false;
    case JogDeckSettings::T_TEXT:
      return i != _zone;                                    // a POSIX time zone: picked from cities
    default:
      return true;
  }
}

String JogDeckMenu::valueText(int i) {
  JogDeckSettings::Field &f = _s->_fields[i];
  switch (f.type) {
    case JogDeckSettings::T_NUMBER: return f.value + (strstr(f.label, "(%)") ? " %" : "");
    case JogDeckSettings::T_TOGGLE: return f.value.toInt() ? "On" : "Off";
    case JogDeckSettings::T_CHOICE: return _s->get(f.key);
    case JogDeckSettings::T_TIME: return f.value;
    case JogDeckSettings::T_SECRET: return f.value.length() ? "Set" : "Not set yet";
    case JogDeckSettings::T_DATETIME: return "Set on your phone";
    case JogDeckSettings::T_FILES: { int n = _s->fileCount(f.key); return String(n) + (n == 1 ? " file" : " files"); }
    case JogDeckSettings::T_LIST: case JogDeckSettings::T_ROWS: case JogDeckSettings::T_PICKS: {
      int n = _s->lines(f.key);
      return n ? String(n) + (n == 1 ? " item" : " items") : String("Empty");
    }
    default:
      if (i == _zone)
        for (int z = 0; z < ZONE_COUNT; z++)
          if (f.value == ZONES[z].tz) return ZONES[z].city;
      return f.value.length() ? f.value : String("Empty");
  }
}

void JogDeckMenu::programSettings() {
  int list[JOGDECK_SETTINGS_MAX], n = 0;
  for (int i = 0; i < _s->_count; i++)
    if (i != _bright && i != _volume && i != _zone) list[n++] = i;
  int sel = 0;
  while (!_closing) {
    auto fill = [&](int k, Card &c) {
      const JogDeckSettings::Field &f = _s->_fields[list[k]];
      c.top = String(_s->_program) + (f.group ? String(": ") + f.group : String());
      c.name = f.label;
      c.detail = valueText(list[k]);
      if (f.type == JogDeckSettings::T_TOGGLE) { c.detail += "   PRESS: switch"; c.color = C_TEAL; }
      else if (phoneOnly(list[k])) c.detail += " - on your phone";
      else c.color = C_TEAL;
    };
    int k = pick(_s->_program, n, sel, fill);
    if (k < 0) return;
    sel = k;
    edit(list[k]);
  }
}

void JogDeckMenu::edit(int i) {
  JogDeckSettings::Field &f = _s->_fields[i];
  switch (f.type) {
    case JogDeckSettings::T_NUMBER: editNumber(i); break;
    case JogDeckSettings::T_CHOICE: editChoice(i); break;
    case JogDeckSettings::T_TIME: editTime(i); break;
    case JogDeckSettings::T_TOGGLE:                         // a toggle just switches
      if (_s->storeValue(f, f.value.toInt() ? "0" : "1")) _s->noteChanged();
      say(String(f.label) + " = " + valueText(i));
      break;
    default:
      if (i == _zone && f.type == JogDeckSettings::T_TEXT) editZone(i);
      else phone(String("Edit: ") + f.label);
      break;
  }
}

void JogDeckMenu::editNumber(int i) {
  JogDeckSettings::Field &f = _s->_fields[i];
  long v = constrain(f.value.toInt(), f.min, f.max);
  long range = max(1L, f.max - f.min);
  long base = range <= 100 ? 1 : range <= 1000 ? 5 : range / 200;
  bool lightIt = i == _bright && f.max <= 100;              // see the brightness, hear the volume
  bool hearIt = i == _volume && f.max <= 100;
  uint8_t brightWas = JogDeck.brightness(), volumeWas = JogDeck.speaker.volume();
  int streak = 0;
  Key lastDir = K_NONE;
  uint32_t lastAt = 0;
  bool redraw = true;
  LB_Display &d = JogDeck.display;
  while (!_closing) {
    if (redraw) {
      redraw = false;
      d.fillScreen(LB_BLACK);
      String limits = String(f.min) + "-" + f.max;
      text(6, 4, fit(f.label, 33 - limits.length() - 1), C_TEAL);
      textRight(4, limits, C_MUTED);
      String shown = String(v) + (strstr(f.label, "(%)") ? " %" : "");
      text(6, 20, shown, LB_WHITE, 2);
      d.drawRect(6, 44, 256, 8, C_DIM);
      d.fillRect(8, 46, (int16_t)(252 * (v - f.min) / range), 4, C_BRAND);
      text(6, 58, "UP/DOWN: change  PRESS: save", C_MUTED);
      d.flush();
      say(String(f.label) + " = " + shown + " (" + limits + ")");
    }
    Key k = key();
    if (k == K_UP || k == K_DOWN) {
      uint32_t now = millis();                              // held there: bigger steps
      streak = k == lastDir && now - lastAt < 250 ? streak + 1 : 0;
      lastDir = k;
      lastAt = now;
      long step = base * (streak >= 20 ? 10 : streak >= 8 ? 5 : 1);
      long nv = constrain(v + (k == K_UP ? step : -step), f.min, f.max);
      if (nv != v) {
        v = nv;
        if (lightIt) JogDeck.brightness(v);
        if (hearIt) { JogDeck.speaker.volume(v); JogDeck.speaker.tone(880, 40); }
        redraw = true;
      }
    } else if (k == K_TEXT) {
      v = constrain(_typed.toInt(), f.min, f.max);
      redraw = true;
    } else if (k == K_PRESS) {
      if (_s->storeValue(f, String(v))) _s->noteChanged();
      if (hearIt) JogDeck.speaker.volume(volumeWas);         // the program sets it from the new value
      return;
    } else if (k == K_HOLD || k == K_CLOSE) {
      if (lightIt) JogDeck.brightness(brightWas);
      if (hearIt) JogDeck.speaker.volume(volumeWas);
      return;
    }
  }
}

void JogDeckMenu::editChoice(int i) {
  JogDeckSettings::Field &f = _s->_fields[i];
  static String opts[64];
  int n = options(f.extra, opts, 64);
  if (!n) return;
  int now = constrain((int)f.value.toInt(), 0, n - 1);
  auto fill = [&](int k, Card &c) {
    c.top = f.label;
    c.name = opts[k];
    if (k == now) { c.detail = "Chosen now"; c.color = C_TEAL; }
    else c.detail = "PRESS: choose this";
  };
  int k = pick(f.label, n, now, fill);
  if (k < 0) return;
  if (_s->storeValue(f, String(k))) _s->noteChanged();
}

void JogDeckMenu::editZone(int i) {
  JogDeckSettings::Field &f = _s->_fields[i];
  int now = -1;
  for (int z = 0; z < ZONE_COUNT; z++)
    if (f.value == ZONES[z].tz) now = z;
  auto fill = [&](int k, Card &c) {
    c.top = f.label;
    c.name = ZONES[k].city;
    if (k == now) { c.detail = "Chosen now"; c.color = C_TEAL; }
    else c.detail = ZONES[k].tz;
  };
  int k = pick(f.label, ZONE_COUNT, now < 0 ? 0 : now, fill);
  if (k < 0) return;
  if (_s->storeValue(f, ZONES[k].tz)) _s->noteChanged();
}

// "HH:MM": UP / DOWN change the hour, press, then the minutes, press saves
void JogDeckMenu::editTime(int i) {
  JogDeckSettings::Field &f = _s->_fields[i];
  int colon = f.value.indexOf(':');
  int hh = colon > 0 ? constrain(f.value.substring(0, colon).toInt(), 0L, 23L) : 7;
  int mm = colon > 0 ? constrain(f.value.substring(colon + 1).toInt(), 0L, 59L) : 0;
  int part = 0;                                             // 0 hours, 1 minutes
  bool redraw = true;
  LB_Display &d = JogDeck.display;
  while (!_closing) {
    if (redraw) {
      redraw = false;
      char t[6];
      snprintf(t, sizeof(t), "%02d:%02d", hh, mm);
      d.fillScreen(LB_BLACK);
      text(6, 4, fit(f.label, 33), C_TEAL);
      text(6, 20, t, LB_WHITE, 2);
      d.fillRect(6 + part * 48, 53, 32, 2, C_BRAND);       // under the part being set
      text(6, 58, part ? "UP/DOWN: minutes  PRESS: save" : "UP/DOWN: hours  PRESS: next", C_MUTED);
      d.flush();
      say(String(f.label) + " = " + t + (part ? " (minutes)" : " (hours)"));
    }
    Key k = key();
    if (k == K_UP || k == K_DOWN) {
      int dir = k == K_UP ? 1 : -1;
      if (part) mm = (mm + dir + 60) % 60;
      else hh = (hh + dir + 24) % 24;
      redraw = true;
    } else if (k == K_TEXT) {                               // "~t 07:30"
      int c = _typed.indexOf(':');
      if (c > 0) {
        hh = constrain(_typed.substring(0, c).toInt(), 0L, 23L);
        mm = constrain(_typed.substring(c + 1).toInt(), 0L, 59L);
      }
      redraw = true;
    } else if (k == K_PRESS) {
      if (!part) { part = 1; redraw = true; continue; }
      char t[6];
      snprintf(t, sizeof(t), "%02d:%02d", hh, mm);
      if (_s->storeValue(f, t)) _s->noteChanged();
      return;
    } else if (k == K_HOLD || k == K_CLOSE) {
      return;
    }
  }
}
