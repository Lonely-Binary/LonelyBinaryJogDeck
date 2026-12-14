// JogDeckSettings - see JogDeckSettings.h for how to use it.
#include "JogDeckSettings.h"
#include "JogDeckSettingsPage.h"
#include <WiFi.h>
#include <WebServer.h>
#include <DNSServer.h>
#include <ESPmDNS.h>
#include <Preferences.h>
#include <LittleFS.h>
#include <esp_partition.h>
#include "qrcode.h"            // part of the ESP32 board package

// A Wi-Fi built in with build flags is used only while none is saved:
//   -DWIFI_SSID=\"name\" -DWIFI_PASSWORD=\"password\"
#ifndef WIFI_SSID
#define WIFI_SSID ""
#endif
#ifndef WIFI_PASSWORD
#define WIFI_PASSWORD ""
#endif

static const char WIFI_NS[] = "jogdeck";        // the Wi-Fi, shared by all programs
static const char HOST[]    = "jogdeck";        // http://jogdeck.local
static const size_t MAX_TEXT = 3900;            // what one NVS string can hold

// ── Small helpers ────────────────────────────────────────────────────────────

static void json(String &o, const char *s) {
  o += '"';
  for (; s && *s; s++) {
    char c = *s;
    if (c == '"' || c == '\\') { o += '\\'; o += c; }
    else if (c == '\n') o += "\\n";
    else if (c == '\r') {}
    else if (c == '\t') o += "\\t";
    else if ((uint8_t)c < 0x20) {}
    else o += c;
  }
  o += '"';
}
static void json(String &o, const String &s) { json(o, s.c_str()); }

// "heart image.BMP" -> "heart_image.BMP"; nothing that leaves the folder
static String safeName(const String &in) {
  int slash = max(in.lastIndexOf('/'), in.lastIndexOf('\\'));
  String out;
  for (unsigned i = slash + 1; i < in.length() && out.length() < 31; i++) {
    char c = in[i];
    if (isalnum((uint8_t)c) || c == '.' || c == '-' || c == '_') out += c;
    else if (c == ' ') out += '_';
  }
  while (out.startsWith(".")) out.remove(0, 1);
  return out;
}

static bool extensionOk(const String &name, const char *accept) {
  if (!accept || !*accept) return true;
  int dot = name.lastIndexOf('.');
  if (dot < 0) return false;
  String ext = name.substring(dot);
  ext.toLowerCase();
  String list = accept;
  list.toLowerCase();
  list.replace(" ", "");
  list = "," + list + ",";
  return list.indexOf("," + ext + ",") >= 0;
}

// ── Fields ───────────────────────────────────────────────────────────────────

JogDeckSettings::JogDeckSettings(const char *program) : _program(program) {
  // "Light Painter" keeps its values in "jd_lightpainte"
  strcpy(_ns, "jd_");
  int n = 3;
  for (const char *p = program; *p && n < 15; p++)
    if (isalnum((uint8_t)*p)) _ns[n++] = tolower((uint8_t)*p);
  _ns[n] = 0;
}

JogDeckSettings::Field *JogDeckSettings::find(const char *key) {
  for (int i = 0; i < _count; i++)
    if (!strcmp(_fields[i].key, key)) return &_fields[i];
  return nullptr;
}

JogDeckSettings::Field *JogDeckSettings::add(const char *key, const char *label, const char *help, Type type) {
  Field *f = find(key);
  if (!f) {
    if (_count >= JOGDECK_SETTINGS_MAX || strlen(key) > 15) {
      log_e("JogDeckSettings: no room for '%s' (at most %d fields, keys up to 15 letters)", key, JOGDECK_SETTINGS_MAX);
      static Field spare;
      return &spare;
    }
    f = &_fields[_count++];
  }
  f->key = key;
  f->label = label;
  f->help = help;
  f->type = type;
  f->extra = f->accept = f->hint = f->guess = nullptr;
  f->min = f->max = f->defNum = 0;
  return f;
}

void JogDeckSettings::text(const char *key, const char *label, const char *def, const char *help) {
  add(key, label, help, T_TEXT)->extra = def;
}
void JogDeckSettings::secret(const char *key, const char *label, const char *help) {
  add(key, label, help, T_SECRET)->extra = "";
}
void JogDeckSettings::number(const char *key, const char *label, long def, long min, long max, const char *help) {
  Field *f = add(key, label, help, T_NUMBER);
  f->defNum = def; f->min = min; f->max = max;
}
void JogDeckSettings::toggle(const char *key, const char *label, bool def, const char *help) {
  add(key, label, help, T_TOGGLE)->defNum = def;
}
void JogDeckSettings::choice(const char *key, const char *label, const char *options, int def, const char *help) {
  Field *f = add(key, label, help, T_CHOICE);
  f->extra = options; f->defNum = def;
}
void JogDeckSettings::list(const char *key, const char *label, const char *def, const char *help) {
  add(key, label, help, T_LIST)->extra = def;
}
void JogDeckSettings::files(const char *key, const char *label, const char *folder, const char *accept, const char *help) {
  Field *f = add(key, label, help, T_FILES);
  f->extra = folder; f->accept = accept;
}

void JogDeckSettings::rows(const char *key, const char *label, const char *columns, const char *def, int maxRows,
                           const char *help) {
  Field *f = add(key, label, help, T_ROWS);
  f->extra = def; f->accept = columns; f->max = maxRows > 0 ? maxRows : 20;
}
void JogDeckSettings::time(const char *key, const char *label, const char *def, const char *help) {
  add(key, label, help, T_TIME)->extra = def;
}
void JogDeckSettings::dateTime(const char *key, const char *label, const char *help) {
  add(key, label, help, T_DATETIME)->extra = "";
}
void JogDeckSettings::picks(const char *key, const char *label, const char *options, const char *def, int maxItems,
                            const char *help) {
  Field *f = add(key, label, help, T_PICKS);
  f->extra = def; f->accept = options; f->max = maxItems > 0 ? maxItems : 10;
}

// "UTC+10 Sydney, Melbourne (summer time)" -> "Sydney"
static String shortName(const String &option) {
  String s = option;
  s.trim();
  if (s.startsWith("UTC") || s.startsWith("GMT")) {
    int sp = s.indexOf(' ');
    if (sp > 0) s = s.substring(sp + 1);
  }
  int cut = s.length();
  for (char ch : {',', '(', '/'}) { int i = s.indexOf(ch); if (i >= 0 && i < cut) cut = i; }
  s = s.substring(0, cut);
  s.trim();
  return s.length() ? s : option;
}

// Each line "Name | index": the index kept in range, the name without "|",
// at most 24 characters, or the option's short name if empty.
String JogDeckSettings::cleanPicks(const Field &f, const String &in) {
  String opts[64];
  int no = 0;
  for (const char *s = f.accept; s && *s && no < 64;) {
    const char *bar = strchr(s, '|');
    opts[no] = String(s).substring(0, bar ? bar - s : strlen(s));
    opts[no++].trim();
    if (!bar) break;
    s = bar + 1;
  }
  String out;
  int kept = 0, start = 0;
  while (start <= (int)in.length() && kept < f.max && no) {
    int end = in.indexOf('\n', start);
    if (end < 0) end = in.length();
    String l = in.substring(start, end);
    start = end + 1;
    l.trim();
    if (!l.length()) continue;
    int bar = l.lastIndexOf('|');
    String name = bar < 0 ? l : l.substring(0, bar);
    int idx = bar < 0 ? 0 : constrain(l.substring(bar + 1).toInt(), 0L, (long)no - 1);
    name.replace("|", "");
    name.trim();
    if (name.length() > 24) { name = name.substring(0, 24); name.trim(); }
    if (!name.length()) name = shortName(opts[idx]);
    if (kept++) out += '\n';
    out += name + " | " + idx;
  }
  return out;
}

void JogDeckSettings::rowsHint(const char *key, const char *hints) {
  Field *f = find(key);
  if (f && f->type == T_ROWS) f->hint = hints;
}
void JogDeckSettings::rowsGuess(const char *key, const char *guess) {
  Field *f = find(key);
  if (f && f->type == T_ROWS) f->guess = guess;
}

// One column of a rows field: "symbol:upper:7" -> kind "upper", arg "7"
struct RowColumn { String kind, arg; };
static int parseColumns(const char *spec, RowColumn *out, int most) {
  int n = 0;
  String s = spec ? spec : "";
  int start = 0;
  while (n < most && start <= (int)s.length()) {
    int bar = s.indexOf('|', start);
    String col = s.substring(start, bar < 0 ? s.length() : bar);
    int a = col.indexOf(':'), b = a < 0 ? -1 : col.indexOf(':', a + 1);
    out[n].kind = a < 0 ? "text" : col.substring(a + 1, b < 0 ? col.length() : b);
    out[n].arg = b < 0 ? "" : col.substring(b + 1);
    out[n].kind.trim();
    out[n].arg.trim();
    n++;
    if (bar < 0) break;
    start = bar + 1;
  }
  return n;
}

// The page's rows made safe: each column as its kind says, no empty or
// repeated first column, at most max rows, in the order given.
String JogDeckSettings::cleanRows(const Field &f, const String &in) {
  RowColumn cols[8];
  int nc = parseColumns(f.accept, cols, 8);
  String out, seen = "\n";
  int rowsKept = 0, start = 0;
  while (start <= (int)in.length() && rowsKept < f.max) {
    int end = in.indexOf('\n', start);
    if (end < 0) end = in.length();
    String l = in.substring(start, end);
    start = end + 1;
    l.trim();
    if (!l.length()) continue;
    String row;
    int from = 0;
    bool keep = true;
    for (int i = 0; i < nc; i++) {
      String v;
      if (from >= 0) {
        int bar = l.indexOf('|', from);
        v = l.substring(from, bar < 0 ? l.length() : bar);
        from = bar < 0 ? -1 : bar + 1;
        v.trim();
      }
      const String &k = cols[i].kind;
      if (k == "toggle") {
        v.toLowerCase();
        v = (!v.length() || v == "1" || v == "on" || v == "true" || v == "yes") ? "1" : "0";
      } else if (k == "number") {
        int comma = cols[i].arg.indexOf(',');
        long lo = cols[i].arg.toInt(), hi = comma < 0 ? 2147483647L : cols[i].arg.substring(comma + 1).toInt();
        v = String(constrain(v.length() ? v.toInt() : lo, lo, hi));
      } else if (k == "choice") {
        String opts = cols[i].arg + ",", first, match;
        int s0 = 0;
        while (s0 < (int)opts.length()) {
          int cm = opts.indexOf(',', s0);
          String o = opts.substring(s0, cm);
          o.trim();
          if (!first.length()) first = o;
          if (o.equalsIgnoreCase(v)) { match = o; break; }
          s0 = cm + 1;
        }
        v = match.length() ? match : first;
      } else {                                   // text, upper
        int most = cols[i].arg.toInt();
        if (most <= 0 || most > 200) most = 40;
        if (k == "upper") v.toUpperCase();
        if ((int)v.length() > most) v = v.substring(0, most);
        v.trim();
      }
      if (i == 0) {
        String low = v;
        low.toLowerCase();
        if (!v.length() || seen.indexOf("\n" + low + "\n") >= 0) { keep = false; break; }
        seen += low + "\n";
      }
      if (i) row += " | ";
      row += v;
    }
    if (!keep) continue;
    if (rowsKept++) out += '\n';
    out += row;
  }
  return out;
}

bool JogDeckSettings::rowOn(const char *key, int index) {
  Field *f = find(key);
  if (!f || f->type != T_ROWS) return true;
  RowColumn cols[8];
  int nc = parseColumns(f->accept, cols, 8);
  for (int i = 0; i < nc; i++)
    if (cols[i].kind == "toggle") return line(key, index, i) != "0";
  return true;
}

String JogDeckSettings::defaultOf(const Field &f) {
  switch (f.type) {
    case T_NUMBER: case T_TOGGLE: case T_CHOICE: return String(f.defNum);
    case T_FILES: return String();
    default: return String(f.extra ? f.extra : "");
  }
}

void JogDeckSettings::load() {
  Preferences p;
  bool ok = p.begin(_ns, true);
  for (int i = 0; i < _count; i++) {
    Field &f = _fields[i];
    f.value = ok && p.isKey(f.key) ? p.getString(f.key) : defaultOf(f);
  }
  if (ok) p.end();
  loadNets();
  if (_netCount && !_ssid[0]) {
    strlcpy(_ssid, _nets[0].ssid, sizeof(_ssid));
    strlcpy(_pass, _nets[0].pass, sizeof(_pass));
  }
  _loaded = true;
}

void JogDeckSettings::saveField(Field &f) {
  Preferences p;
  if (!p.begin(_ns, false)) return;
  p.putString(f.key, f.value);
  p.end();
}

// ── Reading values ───────────────────────────────────────────────────────────

String JogDeckSettings::get(const char *key) {
  if (!_loaded) load();
  Field *f = find(key);
  if (!f) {                                   // a value only the program uses
    Preferences p;
    String v;
    if (p.begin(_ns, true)) { v = p.getString(key); p.end(); }
    return v;
  }
  if (f->type != T_CHOICE) return f->value;
  int want = f->value.toInt(), i = 0;        // the option's text
  for (const char *s = f->extra; s && *s; i++) {
    const char *bar = strchr(s, '|');
    int len = bar ? bar - s : strlen(s);
    if (i == want) { String o; o.concat(s, len); o.trim(); return o; }
    if (!bar) break;
    s = bar + 1;
  }
  return String();
}

long JogDeckSettings::getInt(const char *key) {
  if (!_loaded) load();
  Field *f = find(key);
  return f ? f->value.toInt() : get(key).toInt();
}

int JogDeckSettings::lines(const char *key) {
  String all = get(key);
  int n = 0, start = 0;
  while (start <= (int)all.length()) {
    int end = all.indexOf('\n', start);
    if (end < 0) end = all.length();
    String l = all.substring(start, end);
    l.trim();
    if (l.length()) n++;
    start = end + 1;
  }
  return n;
}

String JogDeckSettings::line(const char *key, int index, int part) {
  String all = get(key);
  int n = 0, start = 0;
  while (start <= (int)all.length()) {
    int end = all.indexOf('\n', start);
    if (end < 0) end = all.length();
    String l = all.substring(start, end);
    l.trim();
    if (l.length() && n++ == index) {
      if (part < 0) return l;
      int from = 0;
      for (int p = 0; p < part; p++) {
        from = l.indexOf('|', from);
        if (from < 0) return String();
        from++;
      }
      int to = l.indexOf('|', from);
      String s = l.substring(from, to < 0 ? l.length() : to);
      s.trim();
      return s;
    }
    start = end + 1;
  }
  return String();
}

void JogDeckSettings::set(const char *key, const String &value) {
  if (!_loaded) load();
  Field *f = find(key);
  if (f) { f->value = value; saveField(*f); return; }
  Preferences p;
  if (p.begin(_ns, false)) { p.putString(key, value); p.end(); }
}

// ── Files ────────────────────────────────────────────────────────────────────

bool JogDeckSettings::mountFiles() {
  if (_filesTried) return _filesOk;
  _filesTried = true;
  // Use the partition meant for LittleFS; on the JogDeck partition scheme
  // (16M Flash 3MB APP/9.9MB FATFS) that is the one called "ffat".
  static const char *labels[] = {"spiffs", "littlefs", "ffat"};
  for (const char *label : labels) {
    if (!esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_ANY, label)) continue;
    _filesOk = LittleFS.begin(true, "/littlefs", 5, label);
    if (!_filesOk) log_e("JogDeckSettings: LittleFS on '%s' did not start", label);
    return _filesOk;
  }
  log_e("JogDeckSettings: no partition for files. Choose a partition scheme with FATFS or SPIFFS.");
  return false;
}

fs::FS &JogDeckSettings::files() {
  mountFiles();
  return LittleFS;
}

int JogDeckSettings::fileCount(const char *key) {
  Field *f = find(key);
  if (!f || f->type != T_FILES || !mountFiles()) return 0;
  File dir = LittleFS.open(f->extra);
  if (!dir || !dir.isDirectory()) return 0;
  int n = 0;
  for (File e = dir.openNextFile(); e; e = dir.openNextFile())
    if (!e.isDirectory()) n++;
  return n;
}

String JogDeckSettings::file(const char *key, int index) {
  Field *f = find(key);
  if (!f || f->type != T_FILES || !mountFiles()) return String();
  File dir = LittleFS.open(f->extra);
  if (!dir || !dir.isDirectory()) return String();
  int n = 0;
  for (File e = dir.openNextFile(); e; e = dir.openNextFile()) {
    if (e.isDirectory()) continue;
    if (n++ == index) {
      String path = f->extra;
      if (!path.endsWith("/")) path += '/';
      return path + e.name();
    }
  }
  return String();
}

// ── Wi-Fi ────────────────────────────────────────────────────────────────────

const char *JogDeckSettings::apName() {
  if (!_apName[0]) {
    uint8_t mac[6];
    WiFi.macAddress(mac);
    snprintf(_apName, sizeof(_apName), "JogDeck-%02X%02X", mac[4], mac[5]);
  }
  return _apName;
}

bool JogDeckSettings::online() {
  return _wifiOn && WiFi.status() == WL_CONNECTED;
}

String JogDeckSettings::address() {
  if (online()) return "http://" + WiFi.localIP().toString();
  if (_ap) return "http://" + WiFi.softAPIP().toString();
  return String();
}

// ── The saved networks ───────────────────────────────────────────────────────
// Kept in the shared "jogdeck" space as n (how many), s0..s4 and p0..p4, first
// = tried first. An older single "ssid"/"pass" is taken over as the first one.

void JogDeckSettings::loadNets() {
  _netCount = _netSaved = 0;
  Preferences p;
  if (p.begin(WIFI_NS, true)) {
    if (p.isKey("n")) {
      int n = min((int)p.getUChar("n", 0), MAX_NETS);
      for (int i = 0; i < n; i++) {
        char k[4] = {'s', char('0' + i), 0};
        Net &w = _nets[_netCount];
        p.getString(k, w.ssid, sizeof(w.ssid));
        k[0] = 'p';
        if (!p.getString(k, w.pass, sizeof(w.pass))) w.pass[0] = 0;
        if (w.ssid[0]) _netCount++;
      }
    } else if (p.isKey("ssid")) {
      Net &w = _nets[0];
      p.getString("ssid", w.ssid, sizeof(w.ssid));
      if (!p.getString("pass", w.pass, sizeof(w.pass))) w.pass[0] = 0;
      if (w.ssid[0]) _netCount = 1;
    }
    p.end();
  }
  _netSaved = _netCount;
  if (strlen(WIFI_SSID) && findNet(WIFI_SSID) < 0) {      // from build flags: tried last
    strlcpy(_nets[_netCount].ssid, WIFI_SSID, sizeof(_nets[0].ssid));
    strlcpy(_nets[_netCount].pass, WIFI_PASSWORD, sizeof(_nets[0].pass));
    _netCount++;
  }
}

void JogDeckSettings::saveNets() {
  Preferences p;
  if (!p.begin(WIFI_NS, false)) return;
  if (p.isKey("ssid")) p.remove("ssid");
  if (p.isKey("pass")) p.remove("pass");
  for (int i = 0; i < MAX_NETS; i++) {
    char k[4] = {'s', char('0' + i), 0};
    if (i < _netSaved) { p.putString(k, _nets[i].ssid); k[0] = 'p'; p.putString(k, _nets[i].pass); }
    else {
      if (p.isKey(k)) p.remove(k);
      k[0] = 'p';
      if (p.isKey(k)) p.remove(k);
    }
  }
  p.putUChar("n", _netSaved);
  p.end();
}

int JogDeckSettings::findNet(const char *ssid) {
  for (int i = 0; i < _netCount; i++)
    if (!strcmp(_nets[i].ssid, ssid)) return i;
  return -1;
}

// A network from the page goes first (and replaces the same name). An empty
// password for a network already saved keeps its password.
void JogDeckSettings::addNet(const char *ssid, const char *pass) {
  Net w;
  strlcpy(w.ssid, ssid, sizeof(w.ssid));
  strlcpy(w.pass, pass, sizeof(w.pass));
  int at = findNet(ssid);
  if (at >= 0 && !pass[0]) strlcpy(w.pass, _nets[at].pass, sizeof(w.pass));
  if (at >= _netSaved) at = -1;                           // the build-flag one becomes a saved one
  if (at < 0) at = min((int)_netSaved, MAX_NETS - 1);     // full: the last one makes room
  for (int i = at; i > 0; i--) _nets[i] = _nets[i - 1];
  _nets[0] = w;
  if (_netSaved < MAX_NETS && at == _netSaved) _netSaved++;
  saveNets();
  loadNets();
}

// Which network to try: with scan, the first saved one in view (in the
// page's order); without, the next one after the last try.
int JogDeckSettings::pickNet(bool scan) {
  if (!_netCount) return -1;
  if (_netCount == 1) return 0;
  if (scan) {
    int n = WiFi.scanNetworks(false);
    for (int i = 0; i < _netCount; i++)
      for (int j = 0; j < n; j++)
        if (WiFi.SSID(j) == _nets[i].ssid) { WiFi.scanDelete(); return i; }
    WiFi.scanDelete();
  }
  return (_tryIdx + 1) % _netCount;
}

void JogDeckSettings::tryNet(int i) {
  if (i < 0 || i >= _netCount) return;
  _tryIdx = i;
  _triedAt = millis();
  strlcpy(_ssid, _nets[i].ssid, sizeof(_ssid));
  strlcpy(_pass, _nets[i].pass, sizeof(_pass));
  if (_netCount > 1) Serial.printf("Settings: trying %s\n", _ssid);
  // The ESP32 may still be busy joining the last one (or rejoining it by
  // itself); it refuses a new network until that stops, so stop it and retry.
  bool again = WiFi.getAutoReconnect();
  WiFi.setAutoReconnect(false);
  for (int i = 0; i < 4; i++) {
    if (WiFi.status() != WL_CONNECTED) { WiFi.disconnect(false, false); delay(100 + 100 * i); }
    if (WiFi.begin(_ssid, _pass) != WL_CONNECT_FAILED) break;
  }
  WiFi.setAutoReconnect(again);
}

void JogDeckSettings::startWifi() {
  if (_wifiOn) return;
  WiFi.persistent(false);                 // we keep the Wi-Fi ourselves
  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  _wifiOn = true;
  tryNet(pickNet(_netCount > 1));
}

void JogDeckSettings::startServer() {
  if (_serverOn) return;
  if (!_server) {
    _server = new WebServer(80);
    WebServer &s = *_server;
    static const char *keep[] = {"X-Key", "X-Name", "X-At", "X-Total"};   // file pieces
    s.collectHeaders(keep, 4);
    s.on("/", HTTP_GET, [this] { sendPage(); });
    s.on("/c", HTTP_GET, [this] { sendConfig(); });
    s.on("/n", HTTP_GET, [this] { sendNets(); });
    s.on("/s", HTTP_POST, [this] { handleSave(); });
    s.on("/d", HTTP_POST, [this] { handleDelete(); });
    s.on("/w", HTTP_POST, [this] { handleWifiList(); });
    s.on("/u", HTTP_POST, [this] { handleUploadDone(); }, [this] { handleUpload(); });
    s.onNotFound([this] { handleNotFound(); });
  }
  _server->begin();
  _serverOn = true;
}

void JogDeckSettings::startAp() {
  if (_ap) return;
  if (!online()) {                        // stop hunting for the saved Wi-Fi:
    WiFi.setAutoReconnect(false);         // it would hop channels and shake
    WiFi.disconnect(false, false);        // the phone off the setup network
  }
  WiFi.mode(WIFI_AP_STA);
  WiFi.softAP(apName());
  delay(100);
  if (!_dns) _dns = new DNSServer();
  _dns->setErrorReplyCode(DNSReplyCode::NoError);
  _dns->start(53, "*", WiFi.softAPIP());  // every name leads here: the phone opens the page
  WiFi.scanNetworks(true);
  _ap = true;
  _savedWifi = false;
  _retryAt = millis() + 30000;
  Serial.printf("Settings: join %s, then open http://%s\n", apName(), WiFi.softAPIP().toString().c_str());
}

void JogDeckSettings::stopAp() {
  if (!_ap) return;
  _dns->stop();
  WiFi.softAPdisconnect(true);
  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  _ap = _manual = _savedWifi = false;
}

bool JogDeckSettings::begin(uint32_t waitMs) {
  if (!_loaded) load();
  // Held in at power-on or reset (not when waking from sleep): setup
  bool hold = digitalRead(JOGDECK_PIN_CENTER) && JogDeck.wokeBy() == WOKE_NOT;
  startWifi();
  startServer();
  if (hold) {
    Serial.println("Settings: the wheel was held in, opening setup");
    openSetup();
    return false;
  }
  if (_netCount) {
    Serial.printf("Settings: joining %s\n", _ssid);
    int tries = 1;
    for (uint32_t t0 = millis(); millis() - t0 < waitMs && WiFi.status() != WL_CONNECTED;) {
      delay(50);
      // several networks: give each about 7 s, then the next one
      if (_netCount > 1 && tries < _netCount && millis() - _triedAt > 7000 && waitMs - (millis() - t0) > 3000) {
        tryNet(pickNet(false));
        tries++;
      }
    }
  }
  if (!online()) startAp();
  loop();
  return online();
}

void JogDeckSettings::openSetup() {
  if (!_loaded) load();
  startWifi();
  startServer();
  _manual = true;
  startAp();
}

void JogDeckSettings::closeSetup() {
  stopAp();
  if (_wifiOn && !online()) tryNet(_tryIdx >= 0 ? _tryIdx : 0);
}

void JogDeckSettings::forgetWifi() {
  Preferences p;
  if (p.begin(WIFI_NS, false)) { p.clear(); p.end(); }
  loadNets();                             // only a build-flag one is left
  _ssid[0] = _pass[0] = 0;
  _tryIdx = -1;
  if (_wifiOn) WiFi.disconnect(false, false);
  openSetup();
}

void JogDeckSettings::end() {
  if (_server && _serverOn) _server->stop();
  _serverOn = false;
  stopAp();
  if (_mdnsOn) MDNS.end();
  _mdnsOn = _wasOnline = false;
  WiFi.disconnect(true);
  WiFi.mode(WIFI_OFF);
  _wifiOn = false;
}

void JogDeckSettings::loop() {
  if (!_wifiOn) return;
  if (_ap) _dns->processNextRequest();
  if (_serverOn) _server->handleClient();

  uint32_t now = millis();
  if (_connectAt && (int32_t)(now - _connectAt) >= 0) {     // a new Wi-Fi from the page
    _connectAt = 0;
    WiFi.disconnect(false, false);
    tryNet(0);
  }

  bool on = online();
  // Lost, or not there: with several networks saved, try the next one now
  // and then (with one, the ESP32 keeps retrying it by itself).
  if (on) _triedAt = now;                 // lost later: first let it rejoin the same one
  else if (!_ap && !_connectAt && _netCount > 1 && now - _triedAt > 15000) tryNet(pickNet(false));
  if (on && !_wasOnline) {
    _onlineAt = now;
    if (!_mdnsOn && MDNS.begin(HOST)) {
      MDNS.addService("http", "tcp", 80);
      _mdnsOn = true;
    }
    Serial.printf("Settings: http://%s.local or http://%s\n", HOST, WiFi.localIP().toString().c_str());
  }
  _wasOnline = on;

  if (_ap) {
    int phones = WiFi.softAPgetStationNum();
    if (on) {
      // Joined. Close the setup network once nobody needs it: at once if no
      // phone is on it and it opened by itself; 20 s after a new Wi-Fi was saved.
      if ((_savedWifi && now - _onlineAt > 20000) || (!_manual && !_savedWifi && phones == 0)) stopAp();
    } else if (_netCount && phones == 0 && !_connectAt && (int32_t)(now - _retryAt) >= 0) {
      tryNet(pickNet(false));               // nobody is setting up: try a saved Wi-Fi again
      _retryAt = now + 30000;
    }
  }
}

// ── The page ─────────────────────────────────────────────────────────────────

bool JogDeckSettings::captive() {
  // In setup a phone asks for its own test page (captive.apple.com, ...);
  // send it here instead, so it opens the settings page by itself.
  if (!_ap) return false;
  String host = _server->hostHeader();
  String ap = WiFi.softAPIP().toString();
  if (host == ap || host.startsWith(String(HOST) + ".local")) return false;
  if (online() && host == WiFi.localIP().toString()) return false;
  _server->sendHeader("Location", "http://" + ap + "/", true);
  _server->send(302, "text/plain", "");
  return true;
}

void JogDeckSettings::handleNotFound() {
  if (captive()) return;
  _server->send(404, "text/plain", "Not here");
}

void JogDeckSettings::sendPage() {
  if (captive()) return;
  _server->sendHeader("Cache-Control", "no-store");
  _server->send_P(200, "text/html", JOGDECK_SETTINGS_PAGE);
}

void JogDeckSettings::sendConfig() {
  String o;
  o.reserve(512);
  o += "{\"p\":"; json(o, _program);
  o += ",\"an\":"; json(o, apName());
  o += ",\"ap\":"; o += _ap ? 1 : 0;
  o += ",\"on\":"; o += online() ? 1 : 0;
  o += ",\"ws\":"; json(o, _ssid);                   // the names only, never a password
  o += ",\"wl\":[";
  for (int i = 0; i < _netCount; i++) {
    if (i) o += ',';
    o += '['; json(o, _nets[i].ssid); o += ','; o += i >= _netSaved ? 1 : 0; o += ']';
  }
  o += ']';
  o += ",\"ip\":"; json(o, online() ? WiFi.localIP().toString() : String());
  bool anyFiles = false;
  o += ",\"f\":[";
  for (int i = 0; i < _count; i++) {
    Field &f = _fields[i];
    static const char *types[] = {"text", "secret", "number", "toggle", "choice", "list", "files", "rows",
                                  "time", "datetime", "picks"};
    if (i) o += ',';
    o += "{\"k\":"; json(o, f.key);
    o += ",\"t\":"; json(o, types[f.type]);
    o += ",\"l\":"; json(o, f.label);
    o += ",\"h\":"; json(o, f.help ? f.help : "");
    if (f.type == T_SECRET) {
      o += ",\"set\":"; o += f.value.length() ? 1 : 0;
    } else if (f.type == T_FILES) {
      anyFiles = true;
      o += ",\"a\":"; json(o, f.accept);
      o += ",\"files\":[";
      int n = 0;
      if (mountFiles()) {
        File dir = LittleFS.open(f.extra);
        if (dir && dir.isDirectory())
          for (File e = dir.openNextFile(); e; e = dir.openNextFile()) {
            if (e.isDirectory()) continue;
            if (n++) o += ',';
            o += '['; json(o, e.name()); o += ','; o += e.size(); o += ']';
          }
      }
      o += ']';
    } else if (f.type == T_NUMBER || f.type == T_TOGGLE || f.type == T_CHOICE) {
      o += ",\"v\":"; o += f.value.toInt();
      if (f.type == T_NUMBER) { o += ",\"min\":"; o += f.min; o += ",\"max\":"; o += f.max; }
      if (f.type == T_CHOICE) {
        o += ",\"o\":[";
        int n = 0;
        for (const char *s = f.extra; s && *s; n++) {
          const char *bar = strchr(s, '|');
          String opt;
          opt.concat(s, bar ? bar - s : strlen(s));
          opt.trim();
          if (n) o += ',';
          json(o, opt);
          if (!bar) break;
          s = bar + 1;
        }
        o += ']';
      }
    } else {
      o += ",\"v\":"; json(o, f.value);
      if (f.type == T_PICKS) {
        o += ",\"max\":"; o += f.max;
        o += ",\"o\":[";
        int n = 0;
        for (const char *s = f.accept; s && *s; n++) {
          const char *bar = strchr(s, '|');
          String opt;
          opt.concat(s, bar ? bar - s : strlen(s));
          opt.trim();
          if (n) o += ',';
          json(o, opt);
          if (!bar) break;
          s = bar + 1;
        }
        o += ']';
      }
      if (f.type == T_ROWS) {
        o += ",\"c\":"; json(o, f.accept);
        o += ",\"max\":"; o += f.max;
        o += ",\"hint\":"; json(o, f.hint ? f.hint : "");
        o += ",\"g\":"; json(o, f.guess ? f.guess : "");
      }
    }
    o += '}';
  }
  o += "],\"fs\":";
  o += anyFiles && mountFiles() ? (uint32_t)(LittleFS.totalBytes() - LittleFS.usedBytes()) : 0;
  o += '}';
  _server->sendHeader("Cache-Control", "no-store");
  _server->send(200, "application/json", o);
}

void JogDeckSettings::sendNets() {
  if (_server->hasArg("r")) { WiFi.scanDelete(); WiFi.scanNetworks(true); }
  int n = WiFi.scanComplete();
  if (n == WIFI_SCAN_FAILED) { WiFi.scanNetworks(true); n = WIFI_SCAN_RUNNING; }
  if (n < 0) { _server->send(200, "application/json", "{\"busy\":1}"); return; }
  // strongest first, each name once
  int order[n];
  for (int i = 0; i < n; i++) order[i] = i;
  for (int i = 1; i < n; i++)
    for (int j = i; j > 0 && WiFi.RSSI(order[j]) > WiFi.RSSI(order[j - 1]); j--) std::swap(order[j], order[j - 1]);
  String o = "{\"n\":[";
  int shown = 0;
  for (int i = 0; i < n && shown < 30; i++) {
    String name = WiFi.SSID(order[i]);
    if (!name.length()) continue;
    bool dup = false;
    for (int j = 0; j < i && !dup; j++) dup = WiFi.SSID(order[j]) == name;
    if (dup) continue;
    if (shown++) o += ',';
    json(o, name);
  }
  o += "]}";
  _server->send(200, "application/json", o);
}

// The list of saved networks: POST /w with a=up|down|forget and i (0 = first)
void JogDeckSettings::handleWifiList() {
  WebServer &s = *_server;
  String a = s.arg("a");
  int i = s.arg("i").toInt();
  if (i < 0 || i >= _netSaved) { s.send(400, "application/json", "{\"ok\":0,\"e\":\"No such network\"}"); return; }
  if (a == "up" && i > 0) std::swap(_nets[i], _nets[i - 1]);
  else if (a == "down" && i + 1 < _netSaved) std::swap(_nets[i], _nets[i + 1]);
  else if (a == "forget") {
    Serial.printf("Settings: forgot Wi-Fi %s\n", _nets[i].ssid);
    for (int j = i; j + 1 < _netCount; j++) _nets[j] = _nets[j + 1];
    _netSaved--;
    _netCount--;
  }
  saveNets();
  loadNets();
  for (int j = 0; j < _netCount; j++)                     // where the one in use is now
    if (!strcmp(_nets[j].ssid, _ssid)) _tryIdx = j;
  s.send(200, "application/json", "{\"ok\":1}");
}

void JogDeckSettings::handleSave() {
  WebServer &s = *_server;
  bool fieldsChanged = false;
  for (int i = 0; i < _count; i++) {
    Field &f = _fields[i];
    String arg = String("f_") + f.key;
    if (f.type == T_FILES || !s.hasArg(arg)) continue;
    String v = s.arg(arg);
    v.replace("\r", "");
    switch (f.type) {
      case T_NUMBER: {
        long n = constrain(v.toInt(), f.min, f.max);
        v = String(n);
        break;
      }
      case T_TOGGLE: v = v.toInt() ? "1" : "0"; break;
      case T_CHOICE: v = String(max(0L, v.toInt())); break;
      case T_SECRET: if (!v.length()) continue; break;    // empty: keep the saved one
      case T_ROWS: v = cleanRows(f, v); break;
      case T_PICKS: v = cleanPicks(f, v); break;
      case T_TIME: {                                         // "7:5" -> "07:05"; nonsense: keep the old one
        int colon = v.indexOf(':');
        if (colon < 1) continue;
        int hh = v.substring(0, colon).toInt(), mm = v.substring(colon + 1).toInt();
        if (hh < 0 || hh > 23 || mm < 0 || mm > 59) continue;
        char t[6];
        snprintf(t, sizeof(t), "%02d:%02d", hh, mm);
        v = t;
        break;
      }
      case T_DATETIME: {                                     // digits only: UTC Unix time
        String d;
        for (char ch : v) if (isdigit((uint8_t)ch)) d += ch;
        v = d.length() <= 12 ? d : String();
        if (s.hasArg(String("z_") + f.key)) {                 // the phone's zone name, kept beside it
          String z = s.arg(String("z_") + f.key).substring(0, 48);
          Preferences p;
          char k[16];
          snprintf(k, sizeof(k), "%.13stz", f.key);
          if (p.begin(_ns, false)) { p.putString(k, z); p.end(); }
        }
        break;
      }
      default: break;
    }
    if (v.length() > MAX_TEXT) {
      s.send(200, "application/json", String("{\"ok\":0,\"e\":\"") + f.label + " is too long\"}");
      return;
    }
    if (v != f.value) { f.value = v; saveField(f); fieldsChanged = true; }
  }
  if (s.hasArg("ws") && s.arg("ws").length()) {
    String ssid = s.arg("ws"), pass = s.arg("wp");
    if (ssid.length() > 32 || pass.length() > 64) {
      s.send(200, "application/json", "{\"ok\":0,\"e\":\"That Wi-Fi name or password is too long\"}");
      return;
    }
    addNet(ssid.c_str(), pass.c_str());     // first in the list; joined next
    _savedWifi = true;
    _onlineAt = millis();
    _wasOnline = false;
    _connectAt = millis() + 500;            // after this reply has gone out
    Serial.printf("Settings: Wi-Fi %s saved\n", ssid.c_str());
  }
  s.send(200, "application/json", "{\"ok\":1}");
  if (fieldsChanged) {
    _changed = true;
    if (_onChange) _onChange();
  }
}

// Files arrive in pieces. Over Wi-Fi one long request can stall for good
// part-way (seen at about 45 KB on an ESP32-S3), so the page sends each file
// as 32 KB pieces, one request each, and retries a piece that fails. Each
// piece is the request body itself; the X-Key, X-Name, X-At (offset) and
// X-Total headers say where it belongs. Pieces are added to /.upload and the
// file is moved into place when the last one is in. A small multipart form
// (curl -F "f=@pic.png" "http://jogdeck.local/u?k=pictures") is taken whole.
// Nothing is held in RAM: every piece goes straight to LittleFS.
static const char *UPLOAD_PART = "/.upload";

void JogDeckSettings::handleUpload() {
  WebServer &s = *_server;
  if (s.hasRaw()) {
    HTTPRaw &r = s.raw();
    if (r.status == RAW_START) {
      size_t at = s.header("X-At").toInt();
      size_t total = s.hasHeader("X-Total") ? (size_t)s.header("X-Total").toInt() : at + s.clientContentLength();
      uploadStart(WebServer::urlDecode(s.header("X-Key")), WebServer::urlDecode(s.header("X-Name")), at, total);
    } else if (r.status == RAW_WRITE) {
      uploadWrite(r.buf, r.currentSize);
    } else {
      uploadEnd(r.status == RAW_ABORTED);
    }
    return;
  }
  HTTPUpload &up = s.upload();
  if (up.status == UPLOAD_FILE_START) {
    uploadStart(s.arg("k"), up.filename, 0, 0);
  } else if (up.status == UPLOAD_FILE_WRITE) {
    uploadWrite(up.buf, up.currentSize);
  } else {
    uploadEnd(up.status == UPLOAD_FILE_ABORTED);
  }
}

void JogDeckSettings::uploadStart(const String &key, const String &filename, size_t at, size_t total) {
  if (_file) _file.close();
  _uploadError = "";
  _uploadDone = false;
  _uploadAt = at;
  _uploadTotal = total;
  Field *f = find(key.c_str());
  String name = safeName(filename);
  if (!f || f->type != T_FILES) _uploadError = "Unknown field";
  else if (!name.length()) _uploadError = "Bad file name";
  else if (!extensionOk(name, f->accept)) _uploadError = String("Only ") + f->accept + " files";
  else if (!mountFiles()) _uploadError = "No room for files on this JogDeck";
  if (_uploadError.length()) return;
  String folder = f->extra;
  if (!folder.endsWith("/")) folder += '/';
  String to = folder + name;

  if (at == 0) {                               // a new file
    LittleFS.remove(UPLOAD_PART);
    size_t freeBytes = LittleFS.totalBytes() - LittleFS.usedBytes();
    if (LittleFS.exists(to)) {                 // replacing it frees its space
      File old = LittleFS.open(to, "r");
      if (old) { freeBytes += old.size(); old.close(); }
    }
    if (total + 16384 > freeBytes) {           // leave a little for LittleFS itself
      _uploadError = String("Not enough room: ") + (freeBytes / 1024) + " KB free";
      return;
    }
    _uploadTo = to;
    _file = LittleFS.open(UPLOAD_PART, "w");
  } else {                                     // the next piece of the same file
    File part = LittleFS.open(UPLOAD_PART, "r");
    size_t have = part ? part.size() : 0;
    if (part) part.close();
    if (to != _uploadTo || have < at) {
      _uploadError = "Upload out of step, please try again";
      return;
    }
    _file = LittleFS.open(UPLOAD_PART, "r+");  // a retried piece writes over its old self
    if (_file) _file.seek(at);
  }
  if (!_file) _uploadError = "Could not create the file";
}

void JogDeckSettings::uploadWrite(const uint8_t *buf, size_t n) {
  if (!_file || !n) return;
  if (_file.write(buf, n) != n) {
    _file.close();
    LittleFS.remove(UPLOAD_PART);
    _uploadError = "JogDeck is full";
  }
}

void JogDeckSettings::uploadEnd(bool aborted) {
  if (!_file) {
    if (aborted && !_uploadError.length()) _uploadError = "Upload stopped";
    return;
  }
  size_t end = _file.position();
  _file.close();
  if (aborted) { _uploadError = "Upload stopped"; return; }   // the page sends this piece again
  if (_uploadTotal && end < _uploadTotal) return;            // more pieces to come
  if (!_uploadTo.length()) return;
  String folder = _uploadTo.substring(0, _uploadTo.lastIndexOf('/'));
  if (folder.length() && !LittleFS.exists(folder)) LittleFS.mkdir(folder);
  LittleFS.remove(_uploadTo);
  if (!LittleFS.rename(UPLOAD_PART, _uploadTo)) { _uploadError = "Could not save the file"; return; }
  Serial.printf("Settings: saved %s (%u bytes)\n", _uploadTo.c_str(), (unsigned)end);
  _uploadTo = "";
  _uploadDone = true;
}

void JogDeckSettings::handleUploadDone() {
  if (_uploadError.length()) {
    String o = "{\"ok\":0,\"e\":";
    json(o, _uploadError);
    int code = _uploadError.startsWith("Not enough") || _uploadError.endsWith("full") ? 507 : 400;
    _server->send(code, "application/json", o + "}");
    return;
  }
  _server->send(200, "application/json", "{\"ok\":1}");
  if (_uploadDone) {
    _uploadDone = false;
    _changed = true;
    if (_onChange) _onChange();
  }
}

void JogDeckSettings::handleDelete() {
  Field *f = find(_server->arg("k").c_str());
  String name = safeName(_server->arg("n"));
  if (f && f->type == T_FILES && name.length() && mountFiles()) {
    String path = f->extra;
    if (!path.endsWith("/")) path += '/';
    LittleFS.remove(path + name);
    _changed = true;
    if (_onChange) _onChange();
  }
  _server->send(200, "application/json", "{\"ok\":1}");
}

// ── The screen ───────────────────────────────────────────────────────────────

static uint8_t *qrOut;
static uint8_t *qrSizeOut;

static void copyQr(esp_qrcode_handle_t q) {
  int size = esp_qrcode_get_size(q);
  if (size > 33) { *qrSizeOut = 0; return; }
  *qrSizeOut = size;
  for (int y = 0; y < size; y++)
    for (int x = 0; x < size; x++) qrOut[y * size + x] = esp_qrcode_get_module(q, x, y);
}

void JogDeckSettings::makeQr(const char *text) {
  if (!strcmp(text, _qrText)) return;
  strlcpy(_qrText, text, sizeof(_qrText));
  _qrSize = 0;
  if (!text[0]) return;
  qrOut = _qr;
  qrSizeOut = &_qrSize;
  esp_qrcode_config_t cfg = ESP_QRCODE_CONFIG_DEFAULT();
  cfg.display_func = copyQr;
  cfg.max_qrcode_version = 4;
  cfg.qrcode_ecc_level = ESP_QRCODE_ECC_MED;
  esp_qrcode_generate(&cfg, text);
}

void JogDeckSettings::updateScreenText() {
  char qr[64] = "";
  _msg3[0] = 0;
  String ip = online() ? WiFi.localIP().toString() : String();
  String apIp = _ap ? WiFi.softAPIP().toString() : String();
  char ssid[17];
  strlcpy(ssid, _ssid, sizeof(ssid));                       // short enough for the screen
  if (_ap && online() && _savedWifi) {
    snprintf(_msg1, sizeof(_msg1), "On %s", ssid);
    snprintf(_msg2, sizeof(_msg2), "Now: %s", ip.c_str());
    snprintf(qr, sizeof(qr), "http://%s/", ip.c_str());
  } else if (_ap && (_savedWifi || _connectAt)) {
    snprintf(_msg1, sizeof(_msg1), "Joining %s", ssid);
    snprintf(_msg2, sizeof(_msg2), "Please wait");
    snprintf(qr, sizeof(qr), "http://%s/", apIp.c_str());
  } else if (_ap && WiFi.softAPgetStationNum() > 0) {
    snprintf(_msg1, sizeof(_msg1), "Open %s", apIp.c_str());
    snprintf(_msg2, sizeof(_msg2), "if no page opens");
    snprintf(qr, sizeof(qr), "http://%s/", apIp.c_str());
  } else if (_ap) {
    snprintf(_msg1, sizeof(_msg1), "Join %s", apName());
    snprintf(_msg2, sizeof(_msg2), "Scan to set up");
    snprintf(qr, sizeof(qr), "WIFI:T:nopass;S:%s;;", apName());
  } else if (online()) {
    snprintf(_msg1, sizeof(_msg1), ip.length() > 14 ? "Open %s" : "Settings: %s", ip.c_str());
    snprintf(_msg2, sizeof(_msg2), "or %s.local", HOST);
    snprintf(_msg3, sizeof(_msg3), "Wi-Fi: %s", ssid);
    snprintf(qr, sizeof(qr), "http://%s/", ip.c_str());
  } else if (_wifiOn && _ssid[0]) {
    snprintf(_msg1, sizeof(_msg1), "Joining %s", ssid);
    snprintf(_msg2, sizeof(_msg2), "Please wait");
  } else {
    snprintf(_msg1, sizeof(_msg1), "Wi-Fi is off");
    _msg2[0] = 0;
  }
  makeQr(qr);
}

const char *JogDeckSettings::message(int which) {
  updateScreenText();
  return which == 3 ? _msg3 : which == 2 ? _msg2 : _msg1;
}

bool JogDeckSettings::screenChanged() {
  updateScreenText();
  uint32_t h = 2166136261u;                                 // FNV-1a
  for (const char *s : {(const char *)_msg1, (const char *)_msg2, (const char *)_msg3, (const char *)_qrText})
    for (; *s; s++) h = (h ^ (uint8_t)*s) * 16777619u;
  if (h == _shownHash) return false;
  _shownHash = h;
  return true;
}

void JogDeckSettings::drawQr(int16_t x, int16_t y, int16_t size, lb_color_t dark, lb_color_t light) {
  updateScreenText();
  if (!_qrSize) return;
  LB_Display &d = JogDeck.display;
  d.fillRect(x, y, size, size, light);
  int quiet = 4;                                            // the light edge a camera wants
  int scale = size / (_qrSize + 2 * quiet);
  if (scale < 2) { quiet = 2; scale = size / (_qrSize + 2 * quiet); }
  if (scale < 1) return;
  int off = (size - _qrSize * scale) / 2;
  for (int r = 0; r < _qrSize; r++)
    for (int c = 0; c < _qrSize; c++)
      if (_qr[r * _qrSize + c]) d.fillRect(x + off + c * scale, y + off + r * scale, scale, scale, dark);
}

void JogDeckSettings::showAddress(uint32_t waitMs) {
  LB_Display &d = JogDeck.display;
  if (!_wifiOn) {
    d.fillScreen(LB_BLACK);
    d.setFont(&LB_Font8x16);
    d.setTextSize(1);
    d.setTextColor(LB_WHITE);
    d.drawString("Joining Wi-Fi...", 10, 30);
    d.flush();
    begin(waitMs);                       // or opens the setup network
  }
  JogDeck.jog();                         // drop the press that opened this
  _shownHash = 0;                        // draw at once
  for (;;) {
    loop();
    if (screenChanged()) drawScreen();
    JogEvent e = JogDeck.jog();
    if (e == JOG_HOLD) openSetup();      // change the Wi-Fi
    else if (e != JOG_NONE) break;
    delay(10);
  }
  _shownHash = 0;
}

void JogDeckSettings::drawScreen() {
  LB_Display &d = JogDeck.display;
  updateScreenText();
  d.fillScreen(LB_BLACK);
  int16_t tx = 10;
  if (_qrSize) { drawQr(1, 1); tx = 86; }
  d.setFont(&LB_Font8x16);
  d.setTextSize(1);
  d.setTextColor(LB_WHITE);
  int16_t y = _msg3[0] ? 8 : 18, gap = _msg3[0] ? 22 : 24;
  d.drawString(_msg1, tx, y);
  d.setTextColor(LB_RGB(140, 160, 160));
  d.drawString(_msg2, tx, y + gap);
  if (_msg3[0]) d.drawString(_msg3, tx, y + 2 * gap);
  d.flush();
}
