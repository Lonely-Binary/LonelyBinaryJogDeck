#include "JogDeckApps.h"
#include "JogDeckSettings.h"
#include "JogDeckMenu.h"
#include <WiFi.h>
#include <HTTPClient.h>
#include <NetworkClientSecure.h>
#include <Update.h>
#include <Preferences.h>
#include <esp_ota_ops.h>
#include <esp_idf_version.h>
#if ESP_IDF_VERSION >= ESP_IDF_VERSION_VAL(6, 0, 0)   // Arduino core 4.x no longer ships mbedtls/sha256.h
#include <SHA2Builder.h>
#else
#include <mbedtls/sha256.h>
#endif

JogDeckAppsClass JogDeckApps;

static const char NS[] = "jd_apps";            // what was being installed, to tell after the restart
static const uint32_t RECHECK_MS = 10UL * 60 * 1000;

// Colours of the Apps screen
static const lb_color_t C_TEAL  = LB_RGB(32, 178, 186);
static const lb_color_t C_MUTED = LB_RGB(140, 160, 160);
static const lb_color_t C_DIM   = LB_RGB(70, 84, 86);
static const lb_color_t C_AMBER = LB_RGB(245, 166, 35);
static const lb_color_t C_ERR   = LB_RGB(250, 120, 80);

// ── Text helpers (the 8 x 16 font: 35 letters across) ───────────────────────

static void text(int16_t x, int16_t y, const char *s, lb_color_t c, uint8_t size = 1) {
  LB_Display &d = JogDeck.display;
  d.setFont(&LB_Font8x16);
  d.setTextSize(size);
  d.setTextColor(c);
  d.drawString(s, x, y);
}

static void textRight(int16_t y, const char *s, lb_color_t c) {
  text(284 - 6 - 8 * (int16_t)strlen(s), y, s, c);
}

// Cut to n letters, with ".." at the end when it was longer
static String fit(const char *s, size_t n) {
  String t(s);
  if (t.length() > n) t = t.substring(0, n - 2) + "..";
  return t;
}

static String megabytes(uint32_t bytes) {
  char b[16];
  snprintf(b, sizeof(b), "%.1f MB", bytes / 1048576.0);
  return String(b);
}

// Wait until the wheel is let go, so the press that opened a screen does nothing there
static void waitRelease() {
  while (digitalRead(JOGDECK_PIN_UP) || digitalRead(JOGDECK_PIN_DOWN) || digitalRead(JOGDECK_PIN_CENTER)) delay(10);
  delay(30);
  while (JogDeck.jog() != JOG_NONE) delay(5);
}

// Any move of the wheel; HOLD comes back as JOG_HOLD
static JogEvent waitInput(uint32_t timeoutMs = 0) {
  uint32_t t0 = millis();
  for (;;) {
    JogEvent e = JogDeck.jog();
    if (e != JOG_NONE) return e;
    if (timeoutMs && millis() - t0 > timeoutMs) return JOG_NONE;
    JogDeck.stayAwake();
    delay(10);
  }
}

// Opens url: HTTPS with the server's certificate checked. Plain HTTP only in a test build made with
// -DJOGDECK_APPS_ALLOW_HTTP (a local copy of the install page, to try updates before publishing).
static bool openUrl(HTTPClient &http, NetworkClientSecure &tls, NetworkClient &plain, const char *url) {
  http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
  if (!strncmp(url, "https://", 8)) {
    tls.useBuiltinCACertBundle();
    return http.begin(tls, url);
  }
#ifdef JOGDECK_APPS_ALLOW_HTTP
  if (!strncmp(url, "http://", 7)) return http.begin(plain, url);
#endif
  return false;
}

static bool allowedUrl(const char *url) {
#ifdef JOGDECK_APPS_ALLOW_HTTP
  if (!strncmp(url, "http://", 7)) return true;
#endif
  return !strncmp(url, "https://", 8);
}

// ── Start ────────────────────────────────────────────────────────────────────

void JogDeckAppsClass::begin(JogDeckSettings &settings) {
  begin(settings.program(), settings.version() ? settings.version() : "", &settings);
}

void JogDeckAppsClass::begin(const char *id, const char *version, JogDeckSettings *settings) {
  _id = id ? id : "";
  _version = version ? version : "";
  _settings = settings;
  if (!_apps) {
    size_t n = sizeof(JogDeckApp) * JOGDECK_APPS_MAX;
    _apps = (JogDeckApp *)(psramFound() ? ps_malloc(n) : malloc(n));
  }
  _begun = true;
  JogDeck.setMenu(JogDeckMenu::open, JogDeckMenu::closed);            // hold the wheel in 3 s: the settings menu
  Serial.printf("Apps: %s %s\n", _id, _version);
  afterStart();

  // Held UP at power-on (not when waking): the Apps screen, before the program goes on
  if (JogDeck.wokeBy() == WOKE_NOT && JogDeck.upAtStart()) open();
}

// What happened to the last install: it started, or JogDeck went back to the one before
void JogDeckAppsClass::afterStart() {
  Preferences p;
  if (!p.begin(NS, true)) return;
  String tryId = p.getString("id", ""), tryVer = p.getString("ver", "");
  p.end();
  if (!tryId.length()) return;
  if (p.begin(NS, false)) { p.clear(); p.end(); }
  if (tryId == _id && tryVer == _version) {
    Serial.printf("Apps: %s %s is installed\n", _id, _version);
    message("INSTALLED", (String(_id) + " " + _version).c_str(), "Your settings came along.", C_TEAL);
    delay(1500);
  } else {
    Serial.printf("Apps: %s %s did not start, back to %s %s\n", tryId.c_str(), tryVer.c_str(), _id, _version);
    message("WENT BACK", (tryId + " " + tryVer + " did not start.").c_str(),
            (String("Back to ") + _id + " " + _version + ".").c_str(), C_AMBER);
    delay(4000);
  }
}

// ── Versions and the list ────────────────────────────────────────────────────

int JogDeckAppsClass::compare(const char *a, const char *b) {
  for (int i = 0; i < 3; i++) {
    long x = strtol(a, (char **)&a, 10), y = strtol(b, (char **)&b, 10);
    if (x != y) return x < y ? -1 : 1;
    if (*a == '.') a++;
    if (*b == '.') b++;
  }
  return 0;
}

const JogDeckApp *JogDeckAppsClass::find(const char *id) const {
  for (int i = 0; i < _count; i++)
    if (!strcmp(_apps[i].id, id)) return &_apps[i];
  return nullptr;
}

bool JogDeckAppsClass::updateAvailable() const {
  const JogDeckApp *a = find(_id);
  return a && compare(a->version, _version) > 0;
}

const char *JogDeckAppsClass::latest() const {
  const JogDeckApp *a = find(_id);
  return a ? a->version : "";
}

// One line per project:  id|version|date|size|sha256|url|note
bool JogDeckAppsClass::check(bool force) {
  if (!_apps) { strlcpy(_error, "Out of memory", sizeof(_error)); return false; }
  if (!force && _count && millis() - _checkedAt < RECHECK_MS) return true;
  if (WiFi.status() != WL_CONNECTED) { strlcpy(_error, "Not on Wi-Fi", sizeof(_error)); return false; }
  NetworkClientSecure tls;
  NetworkClient plain;
  HTTPClient http;
  http.setTimeout(10000);
  if (!openUrl(http, tls, plain, JOGDECK_APPS_URL)) { strlcpy(_error, "Can't open the list", sizeof(_error)); return false; }
  int code = http.GET();
  if (code != 200) {
    snprintf(_error, sizeof(_error), code < 0 ? "Can't reach the list (%d)" : "The list said %d", code);
    http.end();
    return false;
  }
  String body = http.getString();
  http.end();
  if (!body.startsWith("JOGDECK-APPS 1")) { strlcpy(_error, "The list looks wrong", sizeof(_error)); return false; }
  int n = 0, at = body.indexOf('\n') + 1;
  while (at > 0 && at < (int)body.length() && n < JOGDECK_APPS_MAX) {
    int end = body.indexOf('\n', at);
    if (end < 0) end = body.length();
    String line = body.substring(at, end);
    at = end + 1;
    line.trim();
    if (!line.length() || line[0] == '#') continue;
    String part[7];
    int p = 0, from = 0;
    for (; p < 6; p++) {
      int bar = line.indexOf('|', from);
      if (bar < 0) break;
      part[p] = line.substring(from, bar);
      from = bar + 1;
    }
    if (p < 6) continue;
    part[6] = line.substring(from);
    JogDeckApp &a = _apps[n];
    strlcpy(a.id, part[0].c_str(), sizeof(a.id));
    strlcpy(a.version, part[1].c_str(), sizeof(a.version));
    strlcpy(a.date, part[2].c_str(), sizeof(a.date));
    a.size = strtoul(part[3].c_str(), nullptr, 10);
    strlcpy(a.sha256, part[4].c_str(), sizeof(a.sha256));
    strlcpy(a.url, part[5].c_str(), sizeof(a.url));
    strlcpy(a.note, part[6].c_str(), sizeof(a.note));
    if (a.id[0] && a.size && strlen(a.sha256) == 64 && allowedUrl(a.url)) n++;
  }
  _count = n;
  _checkedAt = millis();
  _error[0] = 0;
  Serial.printf("Apps: %d projects listed, this one %s, latest %s\n", n, _version, latest());
  return n > 0;
}

// ── Wi-Fi ────────────────────────────────────────────────────────────────────

bool JogDeckAppsClass::ensureWifi(bool interactive) {
  if (WiFi.status() == WL_CONNECTED) return true;
  JogDeckSettings *s = _settings;
  if (!s) {
    if (!_own) _own = new JogDeckSettings(_id, _version);
    s = _own;
  }
  // Turn it off again afterwards if it was off, or if the page is our own
  _wifiWasOff = s == _own || WiFi.getMode() == WIFI_MODE_NULL;
  message("APPS", "Joining Wi-Fi...", nullptr, C_TEAL);
  if (s->begin(12000)) return true;
  if (!interactive) return false;
  // No Wi-Fi: the setup page, with its QR code, until it joins or the wheel is held
  waitRelease();
  s->openSetup();
  s->drawScreen();
  for (;;) {
    s->loop();
    if (s->screenChanged()) s->drawScreen();
    if (s->online()) {
      if (s->setupOpen()) s->closeSetup();
      return true;
    }
    JogEvent e = JogDeck.jog();
    if (e == JOG_HOLD) return false;
    JogDeck.stayAwake();
    delay(5);
  }
}

// The program had Wi-Fi off: put it back the way it was
void JogDeckAppsClass::restoreWifi() {
  if (!_wifiWasOff) return;
  _wifiWasOff = false;
  if (_own) _own->end();
  else if (_settings) _settings->end();
}

// ── Screens ──────────────────────────────────────────────────────────────────

void JogDeckAppsClass::message(const char *top, const char *line1, const char *line2, lb_color_t color) {
  LB_Display &d = JogDeck.display;
  d.fillScreen(LB_BLACK);
  text(6, 4, top, color);
  if (line1) text(6, 28, fit(line1, 34).c_str(), LB_WHITE);
  if (line2) text(6, 52, fit(line2, 34).c_str(), C_MUTED);
  d.flush();
}

void JogDeckAppsClass::drawList(int sel) {
  LB_Display &d = JogDeck.display;
  const JogDeckApp &a = _apps[sel];
  bool self = !strcmp(a.id, _id);
  int cmp = self ? compare(a.version, _version) : 1;
  d.fillScreen(LB_BLACK);
  text(6, 4, "APPS", C_TEAL);
  char pos[12];
  snprintf(pos, sizeof(pos), "%d/%d", sel + 1, _count);
  textRight(4, pos, C_MUTED);
  if (self) text(6 + 8 * 6, 4, "THIS ONE", C_DIM);
  text(6, 22, fit(a.id, 16).c_str(), LB_WHITE, 2);
  String line;
  lb_color_t c;
  if (self && cmp <= 0) { line = String(_version) + "  up to date"; c = C_MUTED; }
  else if (self)        { line = String("UPDATE ") + _version + " -> " + a.version; c = C_AMBER; }
  else                  { line = String("INSTALL ") + a.version + "  " + megabytes(a.size); c = C_TEAL; }
  text(6, 58, fit(line.c_str(), 31).c_str(), c);
  // the wheel is on the right: little arrows beside it
  d.fillTriangle(274, 26, 270, 32, 278, 32, C_DIM);
  d.fillTriangle(274, 50, 270, 44, 278, 44, C_DIM);
  d.flush();
}

bool JogDeckAppsClass::confirm(const JogDeckApp &a) {
  bool self = !strcmp(a.id, _id);
  waitRelease();
  uint32_t t0 = millis();
  int shown = -1;
  for (;;) {
    int phase = ((millis() - t0) / 2500) % 2;       // what changed, then what the wheel does
    if (phase != shown) {
      shown = phase;
      LB_Display &d = JogDeck.display;
      d.fillScreen(LB_BLACK);
      String top = String(self ? "UPDATE TO " : "INSTALL ") + a.version;
      text(6, 4, top.c_str(), self ? C_AMBER : C_TEAL);
      textRight(4, megabytes(a.size).c_str(), C_MUTED);
      text(6, 22, fit(a.id, 16).c_str(), LB_WHITE, 2);
      if (phase == 0 && a.note[0]) text(6, 58, fit(a.note, 34).c_str(), C_MUTED);
      else text(6, 58, self ? "PRESS: update    HOLD: back" : "PRESS: install   HOLD: back", LB_WHITE);
      d.flush();
    }
    JogEvent e = JogDeck.jog();
    if (e == JOG_CENTER) return true;
    if (e == JOG_HOLD || e == JOG_UP || e == JOG_DOWN) return false;
    JogDeck.stayAwake();
    delay(10);
  }
}

void JogDeckAppsClass::progress(const JogDeckApp &a, int pct, const char *what) {
  LB_Display &d = JogDeck.display;
  d.fillScreen(LB_BLACK);
  char top[24];
  snprintf(top, sizeof(top), "%s %d%%", what, pct);
  text(6, 4, top, C_TEAL);
  textRight(4, "don't unplug", C_MUTED);
  text(6, 22, fit(a.id, 16).c_str(), LB_WHITE, 2);
  d.drawRect(6, 60, 272, 10, C_DIM);
  d.fillRect(8, 62, 268 * pct / 100, 6, C_TEAL);
  d.flush();
}

// ── The Apps screen ──────────────────────────────────────────────────────────

JogDeckSettings *JogDeckAppsClass::settingsForMenu() {
  if (_settings) return _settings;
  if (!_begun) return nullptr;
  if (!_own) _own = new JogDeckSettings(_id, _version);
  _own->load();
  return _own;
}

void JogDeckAppsClass::open() {
  if (!_begun) return;
  JogDeck.menuPause();                           // a hold here goes back, it does not open the menu
  openScreen();
  JogDeck.menuResume();
}

void JogDeckAppsClass::openScreen() {
  waitRelease();
  if (!ensureWifi(true)) { restoreWifi(); waitRelease(); return; }
  for (;;) {
    message("APPS", "Getting the list...", nullptr, C_TEAL);
    if (check(true)) break;
    message("APPS", "Can't get the list of apps.", _error, C_ERR);
    waitRelease();
    JogEvent e = waitInput(0);
    if (e == JOG_HOLD) { restoreWifi(); waitRelease(); return; }
  }
  int sel = 0;
  for (int i = 0; i < _count; i++)
    if (!strcmp(_apps[i].id, _id)) sel = i;
  waitRelease();
  bool redraw = true;
  for (;;) {
    if (redraw) { drawList(sel); redraw = false; }
    if (_settings && _settings->online()) _settings->loop();
    JogEvent e = JogDeck.jog();
    if (e == JOG_UP)   { sel = (sel + _count - 1) % _count; redraw = true; }
    if (e == JOG_DOWN) { sel = (sel + 1) % _count; redraw = true; }
    if (e == JOG_HOLD) break;
    if (e == JOG_CENTER) {
      const JogDeckApp &a = _apps[sel];
      if (!strcmp(a.id, _id) && compare(a.version, _version) <= 0) {
        message("APPS", (String(_id) + " " + _version).c_str(), "is the latest version.", C_TEAL);
        delay(1200);
      } else if (confirm(a) && !install(a.id)) {
        message("NOT INSTALLED", _error, "Press to go back.", C_ERR);
        waitRelease();
        waitInput(0);
        waitRelease();
      }
      redraw = true;
    }
    JogDeck.stayAwake();
    delay(5);
  }
  restoreWifi();
  waitRelease();
}

// ── Installing ───────────────────────────────────────────────────────────────

bool JogDeckAppsClass::lowBattery() {
  int p = JogDeck.batteryPercent();
  return !JogDeck.charging() && p > 0 && p < 25;
}

bool JogDeckAppsClass::install(const char *id) {
  const JogDeckApp *a = find(id);
  if (!a) { strlcpy(_error, "Not in the list", sizeof(_error)); return false; }
  if (lowBattery()) { strlcpy(_error, "Battery low: plug in USB first", sizeof(_error)); return false; }
  if (!ensureWifi(false)) { strlcpy(_error, "Not on Wi-Fi", sizeof(_error)); return false; }
  return download(*a);
}

// Some Wi-Fi networks stall one long download for good, while a fresh connection gets
// through again. So the program comes in pieces (HTTP Range requests), each on its own
// connection, and a piece that stalls is asked for again.
static const uint32_t PIECE = 32 * 1024;
static const int      PIECE_TRIES = 6;

// Gets bytes [at, at + len) of url into into. Returns "" when it worked, else why not.
static String getPiece(const char *url, uint32_t at, uint32_t len, uint32_t total, uint8_t *into) {
  NetworkClientSecure tls;
  NetworkClient plain;
  HTTPClient http;
  http.setTimeout(8000);
  http.setReuse(false);
  if (!openUrl(http, tls, plain, url)) return "Can't open the download";
  char range[48];
  snprintf(range, sizeof(range), "bytes=%u-%u", (unsigned)at, (unsigned)(at + len - 1));
  http.addHeader("Range", range);
  int code = http.GET();
  if (code < 0) { http.end(); return String("Download failed (") + code + ")"; }
  // 206: the piece. 200: the server sends the whole file, which only works for one piece
  if (code != 206 && !(code == 200 && at == 0 && len == total)) {
    http.end();
    return code == 200 ? String("The server can't send pieces") : String("The server said ") + code;
  }
  NetworkClient *in = http.getStreamPtr();
  uint32_t got = 0, lastByte = millis();
  while (got < len) {
    int n = in->read(into + got, len - got);
    if (n > 0) { got += n; lastByte = millis(); continue; }
    if (!in->connected() && !in->available()) break;
    if (millis() - lastByte > 6000) break;
    delay(2);
  }
  http.end();
  return got == len ? String() : String("The download stalled");
}

// SHA-256 of a download, on core 3.x (mbedTLS) and 4.x (the core's own builder)
struct Sha256 {
#if ESP_IDF_VERSION >= ESP_IDF_VERSION_VAL(6, 0, 0)
  SHA256Builder s;
  Sha256() { s.begin(); }
  void add(const uint8_t *d, size_t n) { s.add(d, n); }
  void finish(uint8_t *out) { s.calculate(); s.getBytes(out); }
#else
  mbedtls_sha256_context s;
  Sha256() { mbedtls_sha256_init(&s); mbedtls_sha256_starts(&s, 0); }
  ~Sha256() { mbedtls_sha256_free(&s); }
  void add(const uint8_t *d, size_t n) { mbedtls_sha256_update(&s, d, n); }
  void finish(uint8_t *out) { mbedtls_sha256_finish(&s, out); }
#endif
};

bool JogDeckAppsClass::download(const JogDeckApp &a) {
  Serial.printf("Apps: installing %s %s (%u bytes)\n", a.id, a.version, (unsigned)a.size);
  progress(a, 0, "GETTING");
  uint8_t *piece = (uint8_t *)(psramFound() ? ps_malloc(PIECE) : malloc(PIECE));
  if (!piece) { strlcpy(_error, "Out of memory", sizeof(_error)); return false; }
  if (!Update.begin(a.size, U_FLASH)) {
    snprintf(_error, sizeof(_error), "Can't start: %s", Update.errorString());
    free(piece);
    return false;
  }
  Sha256 sha;
  bool ok = true;
  int shown = -1, retries = 0;
  uint32_t t0 = millis();
  for (uint32_t at = 0; ok && at < a.size; at += PIECE) {
    uint32_t len = min(PIECE, a.size - at);
    String why;
    for (int t = 0; t < PIECE_TRIES; t++) {
      why = getPiece(a.url, at, len, a.size, piece);
      if (!why.length()) break;
      retries++;
      Serial.printf("Apps: piece at %u: %s, again\n", (unsigned)at, why.c_str());
      if (why.startsWith("The server")) break;           // asking again won't help
      delay(300 * (t + 1));
      JogDeck.stayAwake();
    }
    if (why.length()) {
      snprintf(_error, sizeof(_error), "%s at %u%%", why.c_str(), (unsigned)(at * 100ULL / a.size));
      ok = false;
      break;
    }
    sha.add(piece, len);
    if (Update.write(piece, len) != len) {
      snprintf(_error, sizeof(_error), "Write failed: %s", Update.errorString());
      ok = false;
      break;
    }
    int pct = (int)((at + len) * 100ULL / a.size);
    if (pct != shown) {
      shown = pct;
      progress(a, pct, "INSTALLING");
      if (pct / 10 != (int)(at * 100ULL / a.size) / 10) Serial.printf("Apps: %d%%\n", pct);
    }
    JogDeck.stayAwake();
  }
  free(piece);
  uint8_t digest[32];
  sha.finish(digest);
  if (ok) {
    char hex[65];
    for (int i = 0; i < 32; i++) sprintf(hex + 2 * i, "%02x", digest[i]);
    if (strcasecmp(hex, a.sha256)) { strlcpy(_error, "Check failed: not installed", sizeof(_error)); ok = false; }
  }
  // Anything wrong: throw the new copy away; the program that is running stays as it is
  if (!ok) {
    Update.abort();
    Serial.printf("Apps: %s\n", _error);
    return false;
  }
  Serial.printf("Apps: got it in %u s (%d pieces again)\n", (unsigned)((millis() - t0) / 1000), retries);
  // Remember what we tried, so the next start can say how it went
  Preferences p;
  if (p.begin(NS, false)) {
    p.putString("id", a.id);
    p.putString("ver", a.version);
    p.end();
  }
  if (!Update.end(true)) {
    snprintf(_error, sizeof(_error), "Can't switch: %s", Update.errorString());
    if (p.begin(NS, false)) { p.clear(); p.end(); }
    return false;
  }
  Serial.printf("Apps: %s %s written, restarting\n", a.id, a.version);
  message("RESTARTING", (String(a.id) + " " + a.version).c_str(), "Back in a few seconds.", C_TEAL);
  delay(800);
  ESP.restart();
  return true;
}

// ── From the phone page ──────────────────────────────────────────────────────

void JogDeckAppsClass::requestInstall(const char *id) {
  strlcpy(_pending, id, sizeof(_pending));
}

void JogDeckAppsClass::runRequested() {
  if (!_pending[0]) return;
  char id[24];
  strlcpy(id, _pending, sizeof(id));
  _pending[0] = 0;
  if (!find(id) && !check(true)) return;
  if (!install(id)) {
    message("NOT INSTALLED", _error, nullptr, C_ERR);
    delay(3000);
  }
}
