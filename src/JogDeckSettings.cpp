// JogDeckSettings - see JogDeckSettings.h for how to use it.
#include "JogDeckSettings.h"
#include "JogDeckApps.h"
#include "JogDeckSettingsPage.h"
#include "JogDeckMenu.h"
#include <WiFi.h>
#include <WebServer.h>
#include <DNSServer.h>
#include <ESPmDNS.h>
#include <Preferences.h>
#include <LittleFS.h>
#include <esp_partition.h>
#include "qrcode.h"            // part of the ESP32 board package
#include <vector>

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

// A small JSON reader for what the page sends: objects, arrays, strings,
// numbers, true/false/null. Nesting is limited; anything else fails.
struct JVal {
  enum Kind : uint8_t { NUL, BOOL, NUM, STR, ARR, OBJ } t = NUL;
  bool b = false;
  String s;                       // a string, or a number as written
  std::vector<String> keys;       // an object's keys
  std::vector<JVal> items;        // an object's values or an array's items
  const JVal *at(const char *k) const {
    for (size_t i = 0; i < keys.size(); i++) if (keys[i] == k) return &items[i];
    return nullptr;
  }
  String text() const { return t == STR || t == NUM ? s : t == BOOL ? String(b ? "1" : "0") : String(); }
  String str(const char *k) const { const JVal *v = at(k); return v ? v->text() : String(); }
};

static void jspace(const char *&p) { while (*p == ' ' || *p == '\n' || *p == '\r' || *p == '\t') p++; }

static bool jstring(const char *&p, String &out) {
  if (*p++ != '"') return false;
  while (*p && *p != '"') {
    char c = *p++;
    if (c != '\\') { out += c; continue; }
    c = *p++;
    switch (c) {
      case 'n': out += '\n'; break;
      case 't': out += '\t'; break;
      case 'r': out += '\r'; break;
      case 'b': case 'f': break;
      case 'u': {
        unsigned u = 0;
        for (int i = 0; i < 4; i++) {
          char h = *p++;
          if (!isxdigit((uint8_t)h)) return false;
          u = u * 16 + (isdigit((uint8_t)h) ? h - '0' : (tolower(h) - 'a' + 10));
        }
        if (u >= 0xD800 && u <= 0xDBFF && p[0] == '\\' && p[1] == 'u') {   // a pair: one character
          unsigned lo = strtoul(String(p + 2).substring(0, 4).c_str(), nullptr, 16);
          if (lo >= 0xDC00 && lo <= 0xDFFF) { u = 0x10000 + ((u - 0xD800) << 10) + (lo - 0xDC00); p += 6; }
        }
        if (u < 0x80) out += (char)u;
        else if (u < 0x800) { out += (char)(0xC0 | u >> 6); out += (char)(0x80 | (u & 63)); }
        else if (u < 0x10000) { out += (char)(0xE0 | u >> 12); out += (char)(0x80 | (u >> 6 & 63)); out += (char)(0x80 | (u & 63)); }
        else { out += (char)(0xF0 | u >> 18); out += (char)(0x80 | (u >> 12 & 63)); out += (char)(0x80 | (u >> 6 & 63)); out += (char)(0x80 | (u & 63)); }
        break;
      }
      case 0: return false;
      default: out += c;                     // \" \\ \/
    }
  }
  if (*p != '"') return false;
  p++;
  return true;
}

static bool jvalue(const char *&p, JVal &v, int depth) {
  if (depth > 6) return false;
  jspace(p);
  if (*p == '"') { v.t = JVal::STR; return jstring(p, v.s); }
  if (*p == '{' || *p == '[') {
    bool obj = *p++ == '{';
    v.t = obj ? JVal::OBJ : JVal::ARR;
    jspace(p);
    if (*p == (obj ? '}' : ']')) { p++; return true; }
    while (true) {
      if (v.items.size() >= 200) return false;
      if (obj) {
        String k;
        jspace(p);
        if (!jstring(p, k)) return false;
        jspace(p);
        if (*p++ != ':') return false;
        v.keys.push_back(k);
      }
      v.items.emplace_back();
      if (!jvalue(p, v.items.back(), depth + 1)) return false;
      jspace(p);
      if (*p == ',') { p++; continue; }
      if (*p++ == (obj ? '}' : ']')) return true;
      return false;
    }
  }
  if (!strncmp(p, "true", 4)) { v.t = JVal::BOOL; v.b = true; p += 4; return true; }
  if (!strncmp(p, "false", 5)) { v.t = JVal::BOOL; p += 5; return true; }
  if (!strncmp(p, "null", 4)) { p += 4; return true; }
  const char *start = p;
  while ((*p >= '0' && *p <= '9') || *p == '-' || *p == '+' || *p == '.' || *p == 'e' || *p == 'E') p++;
  if (p == start) return false;
  v.t = JVal::NUM;
  v.s.concat(start, p - start);
  long whole = v.s.toInt();                  // 4.0 -> "4"
  if (String(whole) != v.s && v.s.toFloat() == (float)whole) v.s = String(whole);
  return true;
}

static bool parseBody(WebServer &s, JVal &out) {
  const String &body = s.arg("plain");
  const char *p = body.c_str();
  if (!jvalue(p, out, 0)) return false;
  jspace(p);
  return !*p;
}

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

JogDeckSettings::JogDeckSettings(const char *program, const char *version) : _program(program), _version(version) {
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
  f->group = _group;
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
void JogDeckSettings::group(const char *title) { _group = title; }

// One column of a rows field: "symbol:upper:7" -> kind "upper", arg "7"
struct RowColumn { String name, kind, arg; };
static int parseColumns(const char *spec, RowColumn *out, int most) {
  int n = 0;
  String s = spec ? spec : "";
  int start = 0;
  while (n < most && start <= (int)s.length()) {
    int bar = s.indexOf('|', start);
    String col = s.substring(start, bar < 0 ? s.length() : bar);
    int a = col.indexOf(':'), b = a < 0 ? -1 : col.indexOf(':', a + 1);
    out[n].name = col.substring(0, a < 0 ? col.length() : a);
    out[n].name.trim();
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
  _active = this;
  JogDeck.setMenu(JogDeckMenu::open, JogDeckMenu::closed);         // hold the wheel in 3 s: the menu
}

void JogDeckSettings::saveField(Field &f) {
  Preferences p;
  if (!p.begin(_ns, false)) return;
  p.putString(f.key, f.value);
  p.end();
}

// A value from the page or the menu: kept only if it changed
bool JogDeckSettings::storeValue(Field &f, const String &value) {
  if (value == f.value) return false;
  f.value = value;
  saveField(f);
  return true;
}

// While the menu is on the screen the program is not running: its onChange
// waits until the menu has closed (JogDeckMenu calls it then)
void JogDeckSettings::noteChanged() {
  _changed = true;
  if (JogDeck.menuOpen()) _changePending = true;
  else if (_onChange) _onChange();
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
  joinNow(_ssid, _pass);
}

void JogDeckSettings::joinNow(const char *ssid, const char *pass) {
  // The ESP32 may still be busy joining the last one (or rejoining it by
  // itself); it refuses a new network until that stops, so stop it and retry.
  bool again = WiFi.getAutoReconnect();
  WiFi.setAutoReconnect(false);
  for (int i = 0; i < 4; i++) {
    if (WiFi.status() != WL_CONNECTED) { WiFi.disconnect(false, false); delay(100 + 100 * i); }
    if (WiFi.begin(ssid, pass) != WL_CONNECT_FAILED) break;
  }
  WiFi.setAutoReconnect(again);
}

void JogDeckSettings::startWifi() {
  if (_wifiOn) return;
  WiFi.persistent(false);                 // we keep the Wi-Fi ourselves
  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  if (!_eventsOn) {                       // why a join failed: wrong password or not there
    _eventsOn = true;
    WiFi.onEvent([this](arduino_event_id_t, arduino_event_info_t info) {
      _joinReason = info.wifi_sta_disconnected.reason;
    }, ARDUINO_EVENT_WIFI_STA_DISCONNECTED);
  }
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
    s.on("/api/config", HTTP_GET, [this] { sendConfig(); });
    s.on("/api/save", HTTP_POST, [this] { handleSave(); });
    s.on("/api/wifi/scan", HTTP_GET, [this] { sendScan(); });
    s.on("/api/wifi/connect", HTTP_POST, [this] { handleConnect(); });
    s.on("/api/wifi/status", HTTP_GET, [this] { sendStatus(); });
    s.on("/api/wifi/order", HTTP_POST, [this] { handleOrder(); });
    s.on("/api/files", HTTP_POST, [this] { handleUploadDone(); }, [this] { handleUpload(); });
    s.on("/api/files/delete", HTTP_POST, [this] { handleDelete(); });
    s.on("/api/apps", HTTP_GET, [this] { sendApps(); });
    s.on("/api/apps/install", HTTP_POST, [this] { handleInstall(); });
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
  if (!JogDeck.menuOpen() && !JogDeck.menuPaused() && JogDeck.hasMenu()) {   // "~menu" on Serial
    const char *cmd = JogDeck.serialCommand();
    if (cmd && !strcmp(cmd, "menu")) JogDeck.openMenu();
    else if (cmd && !strcmp(cmd, "off")) { end(); JogDeck.powerOff(); }
    else if (cmd && !strcmp(cmd, "charge")) JogDeck.showCharging();
  }
  if (!_wifiOn) return;
  if (_ap) _dns->processNextRequest();
  if (_serverOn) _server->handleClient();
  JogDeckApps.runRequested();                 // an install asked for on the page

  uint32_t now = millis();
  if (_connectAt && (int32_t)(now - _connectAt) >= 0) {     // a new Wi-Fi from the page
    _connectAt = 0;
    Serial.printf("Settings: trying %s from the page\n", _joinSsid);
    _joinReason = 0;
    WiFi.disconnect(false, false);
    delay(100);
    _joinReason = 0;
    joinNow(_joinSsid, _joinPass);
    _joinAt = millis();
  }
  if (_join == J_CONNECTING && !_connectAt) {
    uint16_t why = _joinReason;
    bool badpw = why == WIFI_REASON_AUTH_FAIL || why == WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT ||
                 why == WIFI_REASON_HANDSHAKE_TIMEOUT || why == WIFI_REASON_AUTH_EXPIRE ||
                 why == WIFI_REASON_MIC_FAILURE;
    if (online() && WiFi.SSID() == _joinSsid) {
      addNet(_joinSsid, _joinPass);           // it works: keep it, first in the list
      strlcpy(_ssid, _joinSsid, sizeof(_ssid));
      strlcpy(_pass, _joinPass, sizeof(_pass));
      _tryIdx = 0;
      _join = J_CONNECTED;
      _savedWifi = true;
      _onlineAt = now;
      _wasOnline = false;
      Serial.printf("Settings: Wi-Fi %s saved\n", _joinSsid);
    } else if (badpw || why == WIFI_REASON_NO_AP_FOUND || (int32_t)(millis() - _joinAt) > 20000) {
      _join = badpw ? J_BADPW : J_NOTFOUND;
      Serial.printf("Settings: could not join %s (%s)\n", _joinSsid, badpw ? "wrong password" : "not found");
      memset(_joinPass, 0, sizeof(_joinPass));
      if (_ap && !_netCount) { WiFi.setAutoReconnect(false); WiFi.disconnect(false, false); }
      else if (_netCount) tryNet(_tryIdx >= 0 && _tryIdx < _netCount ? _tryIdx : 0);   // back to the one before
      _retryAt = now + 30000;
    }
  }

  bool on = online();
  // Lost, or not there: with several networks saved, try the next one now
  // and then (with one, the ESP32 keeps retrying it by itself).
  if (on) _triedAt = now;                 // lost later: first let it rejoin the same one
  else if (!_ap && !_connectAt && _join != J_CONNECTING && _netCount > 1 && now - _triedAt > 15000) tryNet(pickNet(false));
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
      if ((_savedWifi && now - _onlineAt > 30000) || (!_manual && !_savedWifi && phones == 0)) stopAp();
    } else if (_netCount && phones == 0 && !_connectAt && _join != J_CONNECTING && (int32_t)(now - _retryAt) >= 0) {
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
  _server->sendHeader("Content-Encoding", "gzip");
  _server->send_P(200, "text/html", (const char *)JOGDECK_SETTINGS_PAGE, sizeof(JOGDECK_SETTINGS_PAGE));
}

// ── The page's API ───────────────────────────────────────────────────────────
// GET  /api/config        everything the page shows (never a password)
// POST /api/save          {key: value, ...}: only what changed
// GET  /api/wifi/scan     the networks in view
// POST /api/wifi/connect  {ssid, pass}: try it; saved only once it works
// GET  /api/wifi/status   {state: connecting|connected|badpw|notfound, ip}
// POST /api/wifi/order    [{ssid}, ...]: the saved list in its new order
//                         (one left out is forgotten)
// POST /api/files         a piece of a file (see below)
// POST /api/files/delete  {key, name}

static const char *const TYPE_NAMES[] = {"text", "secret", "number", "toggle", "choice", "list", "files", "rows",
                                         "time", "dateTime", "picks"};

void JogDeckSettings::reply(int code, const char *error) {
  String o = error ? "{\"ok\":0,\"e\":" : "{\"ok\":1";
  if (error) json(o, error);
  o += '}';
  _server->sendHeader("Cache-Control", "no-store");
  _server->send(code, "application/json", o);
}

// The networks the last scan found, strongest first, each name once
static void scanJson(String &o) {
  int n = WiFi.scanComplete();
  o += '[';
  if (n <= 0) { o += ']'; return; }
  int order[n];
  for (int i = 0; i < n; i++) order[i] = i;
  for (int i = 1; i < n; i++)
    for (int j = i; j > 0 && WiFi.RSSI(order[j]) > WiFi.RSSI(order[j - 1]); j--) std::swap(order[j], order[j - 1]);
  int shown = 0;
  for (int i = 0; i < n && shown < 25; i++) {
    String name = WiFi.SSID(order[i]);
    if (!name.length()) continue;
    bool dup = false;
    for (int j = 0; j < i && !dup; j++) dup = WiFi.SSID(order[j]) == name;
    if (dup) continue;
    int r = WiFi.RSSI(order[i]);
    if (shown++) o += ',';
    o += "{\"ssid\":"; json(o, name);
    o += ",\"rssi\":"; o += r > -55 ? 4 : r > -65 ? 3 : r > -75 ? 2 : 1;
    if (WiFi.encryptionType(order[i]) == WIFI_AUTH_OPEN) o += ",\"lock\":false";
    o += '}';
  }
  o += ']';
}

// "A|B|C" -> {"A", "B", "C"}, each trimmed
static int splitOptions(const char *s, String *out, int most) {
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

// The choice a rows suggestion gets: "Crypto=BTC,ETH;Stock=*" and "eth" -> "Crypto"
static String guessFor(const char *guess, const String &value, const String &first) {
  String g = guess ? guess : "", star, v = "," + value + ",";
  v.toLowerCase();
  int start = 0;
  while (start < (int)g.length()) {
    int semi = g.indexOf(';', start);
    if (semi < 0) semi = g.length();
    String part = g.substring(start, semi);
    start = semi + 1;
    int eq = part.indexOf('=');
    if (eq < 0) continue;
    String name = part.substring(0, eq), list = "," + part.substring(eq + 1) + ",";
    name.trim();
    list.replace(" ", "");
    list.toLowerCase();
    if (list == ",*,") { star = name; continue; }
    if (list.indexOf(v) >= 0) return name;
  }
  return star.length() ? star : first;
}

static String nameOf(const String &col) {           // "symbol" -> "Symbol"
  String s = col;
  s.replace("_", " ");
  if (s.length()) s[0] = toupper((uint8_t)s[0]);
  return s;
}

void JogDeckSettings::sendConfig() {
  String o, v;                      // the items, and their values
  o.reserve(4096);
  v.reserve(1024);
  bool ap = _ap, on = online();
  o += "{\"app\":"; json(o, _program);
  o += ",\"version\":";
  json(o, String(_program) + (_version ? String(" ") + _version : String()) + " \xC2\xB7 JogDeck library " JOGDECK_LIBRARY_VERSION);
  if (JogDeckApps.begun()) {                   // the Software card
    o += ",\"software\":{\"id\":"; json(o, JogDeckApps.id());
    o += ",\"version\":"; json(o, JogDeckApps.version());
    o += "}";
  }
  o += ",\"net\":{\"mode\":\""; o += ap ? "ap" : "sta";
  o += "\",\"ssid\":"; json(o, on ? _ssid : "");
  o += ",\"ip\":"; json(o, on ? WiFi.localIP().toString() : String());
  o += ",\"host\":\""; o += HOST; o += ".local\"}";
  o += ",\"wifi\":{\"saved\":[";
  for (int i = 0; i < _netSaved; i++) {              // names only, never a password
    if (i) o += ',';
    o += "{\"ssid\":"; json(o, _nets[i].ssid); o += '}';
  }
  o += "],\"connected\":"; json(o, on ? _ssid : "");
  o += ",\"scan\":"; scanJson(o);
  o += "},\"groups\":[";
  const char *group = "";
  bool firstGroup = true;
  size_t freeBytes = 0;
  bool anyFiles = false;
  for (int i = 0; i < _count; i++)
    if (_fields[i].type == T_FILES) anyFiles = true;
  if (anyFiles && mountFiles()) freeBytes = LittleFS.totalBytes() - LittleFS.usedBytes();

  for (int i = 0; i < _count; i++) {
    Field &f = _fields[i];
    const char *g = f.group ? f.group : "Settings";
    if (firstGroup || strcmp(g, group)) {             // a new card
      if (!firstGroup) o += "]},";
      o += "{\"title\":"; json(o, g); o += ",\"items\":[";
      group = g;
      firstGroup = false;
    } else {
      o += ',';
    }
    o += "{\"key\":"; json(o, f.key);
    o += ",\"type\":\""; o += TYPE_NAMES[f.type];
    o += "\",\"label\":"; json(o, f.label);
    if (f.help && *f.help) { o += ",\"desc\":"; json(o, f.help); }
    if (v.length()) v += ',';
    json(v, f.key);
    v += ':';
    switch (f.type) {
      case T_SECRET:
        o += ",\"set\":"; o += f.value.length() ? 1 : 0;
        if (f.value.length()) o += ",\"ph\":\"Saved. Type a new one to change it.\"";
        v += "\"\"";                                  // never sent back
        break;
      case T_NUMBER:
        o += ",\"min\":"; o += f.min; o += ",\"max\":"; o += f.max;
        v += f.value.toInt();
        break;
      case T_TOGGLE:
        v += f.value.toInt() ? "true" : "false";
        break;
      case T_CHOICE: {
        String opts[64];
        int n = splitOptions(f.extra, opts, 64);
        o += ",\"opts\":[";
        for (int k = 0; k < n; k++) {
          if (k) o += ',';
          o += '['; o += k; o += ','; json(o, opts[k]); o += ']';
        }
        o += ']';
        v += constrain(f.value.toInt(), 0L, (long)max(0, n - 1));
        break;
      }
      case T_LIST: {
        v += '[';
        int start = 0, n = 0;
        while (start <= (int)f.value.length() && f.value.length()) {
          int end = f.value.indexOf('\n', start);
          if (end < 0) end = f.value.length();
          if (n++) v += ',';
          json(v, f.value.substring(start, end));
          start = end + 1;
        }
        v += ']';
        break;
      }
      case T_FILES: {
        size_t used = 0;
        v += '[';
        if (mountFiles()) {
          File dir = LittleFS.open(f.extra);
          int n = 0;
          if (dir && dir.isDirectory())
            for (File e = dir.openNextFile(); e; e = dir.openNextFile()) {
              if (e.isDirectory()) continue;
              if (n++) v += ',';
              v += "{\"name\":"; json(v, e.name()); v += ",\"size\":"; v += (uint32_t)e.size(); v += '}';
              used += e.size();
            }
        }
        v += ']';
        o += ",\"total\":"; o += (uint32_t)(used + freeBytes);
        if (f.accept && *f.accept) { o += ",\"accept\":"; json(o, f.accept); }
        break;
      }
      case T_ROWS: {
        RowColumn cols[8];
        int nc = parseColumns(f.accept, cols, 8), firstChoice = -1;
        o += ",\"max\":"; o += f.max;
        o += ",\"cols\":[";
        bool any = false;
        for (int c = 0; c < nc; c++) {
          if (cols[c].kind == "toggle") continue;        // the row's own on/off switch
          if (any) o += ',';
          any = true;
          o += "{\"k\":"; json(o, cols[c].name);
          o += ",\"label\":"; json(o, nameOf(cols[c].name));
          if (cols[c].kind == "upper") {
            o += ",\"caps\":1";
            int most = cols[c].arg.toInt();
            if (most > 0 && most <= 8) o += ",\"w\":\"0 0 96px\"";
          }
          if (cols[c].kind == "text" && cols[c].arg.toInt() > 60)
            o += ",\"w\":\"1 1 100%\"";             // a web address: a line of its own
          if (cols[c].kind == "choice") {
            if (firstChoice < 0) firstChoice = c;
            o += ",\"opts\":[";
            String list = cols[c].arg;
            int s0 = 0, k = 0;
            while (s0 <= (int)list.length()) {
              int cm = list.indexOf(',', s0);
              if (cm < 0) cm = list.length();
              String opt = list.substring(s0, cm);
              opt.trim();
              if (opt.length()) { if (k++) o += ','; json(o, opt); }
              s0 = cm + 1;
            }
            o += ']';
          }
          o += '}';
        }
        o += ']';
        if (f.hint && *f.hint) {                         // one-tap suggestions
          String first;
          if (firstChoice >= 0) { first = cols[firstChoice].arg; int cm = first.indexOf(','); if (cm >= 0) first = first.substring(0, cm); first.trim(); }
          o += ",\"presets\":[";
          String hints = f.hint;
          int s0 = 0, k = 0;
          while (s0 <= (int)hints.length()) {
            int cm = hints.indexOf(',', s0);
            if (cm < 0) cm = hints.length();
            String h = hints.substring(s0, cm);
            s0 = cm + 1;
            h.trim();
            if (!h.length() || !nc) continue;
            if (k++) o += ',';
            o += '{'; json(o, cols[0].name); o += ':'; json(o, h);
            if (firstChoice > 0) { o += ','; json(o, cols[firstChoice].name); o += ':'; json(o, guessFor(f.guess, h, first)); }
            o += '}';
          }
          o += ']';
        }
        v += '[';
        for (int r = 0, n = lines(f.key); r < n; r++) {
          if (r) v += ',';
          v += '{';
          bool hasOn = false;
          for (int c = 0; c < nc; c++) {
            if (c) v += ',';
            String part = line(f.key, r, c);
            if (cols[c].kind == "toggle") { v += "\"on\":"; v += part == "0" ? "false" : "true"; hasOn = true; }
            else { json(v, cols[c].name); v += ':'; json(v, part); }
          }
          if (!hasOn) v += nc ? ",\"on\":true" : "\"on\":true";
          v += '}';
        }
        v += ']';
        break;
      }
      case T_PICKS: {
        String opts[64];
        int n = splitOptions(f.accept, opts, 64);
        o += ",\"max\":"; o += f.max;
        o += ",\"source\":[";
        for (int k = 0; k < n; k++) {
          if (k) o += ',';
          o += "{\"id\":"; o += k; o += ",\"name\":"; json(o, shortName(opts[k]));
          o += ",\"sub\":"; json(o, opts[k]); o += '}';
        }
        o += ']';
        v += '[';
        for (int r = 0, m = lines(f.key); r < m; r++) {
          if (r) v += ',';
          v += "{\"id\":"; v += line(f.key, r, 1).toInt(); v += ",\"name\":"; json(v, line(f.key, r, 0)); v += '}';
        }
        v += ']';
        break;
      }
      default:                                        // text, time, dateTime (empty until set)
        json(v, f.type == T_DATETIME ? String() : f.value);
        break;
    }
    o += '}';
  }
  if (!firstGroup) o += "]}";
  o += "],\"values\":{";
  o += v;
  o += "}}";
  _server->sendHeader("Cache-Control", "no-store");
  _server->send(200, "application/json", o);
}

void JogDeckSettings::sendScan() {
  // A fresh look, waited for here (a few seconds); the page shows "Looking..."
  WiFi.scanDelete();
  if (WiFi.scanNetworks(true) == WIFI_SCAN_FAILED) {   // busy joining: stop that, then look
    if (!online() && _join != J_CONNECTING) WiFi.disconnect(false, false);
    delay(100);
    WiFi.scanNetworks(true);
  }
  for (uint32_t t0 = millis(); WiFi.scanComplete() == WIFI_SCAN_RUNNING && millis() - t0 < 10000;) {
    if (_ap) _dns->processNextRequest();
    delay(30);
  }
  String o;
  scanJson(o);
  _server->sendHeader("Cache-Control", "no-store");
  _server->send(200, "application/json", o);
}

void JogDeckSettings::handleConnect() {
  JVal b;
  if (!parseBody(*_server, b) || b.t != JVal::OBJ) { reply(400, "Could not read that"); return; }
  String ssid = b.str("ssid"), pass = b.str("pass");
  if (!ssid.length() || ssid.length() > 32 || pass.length() > 64) { reply(400, "That Wi-Fi name or password is too long"); return; }
  startJoin(ssid.c_str(), pass.c_str());
  reply(200);
}

// Join a network from the page or the menu. An empty password for a saved one
// uses the saved password. loop() tries it; it is saved (first in the list)
// only once it works, and _join says how it went.
void JogDeckSettings::startJoin(const char *ssid, const char *pass) {
  String p = pass;
  int at = findNet(ssid);
  if (!p.length() && at >= 0) p = _nets[at].pass;       // saved: keep its password
  strlcpy(_joinSsid, ssid, sizeof(_joinSsid));
  strlcpy(_joinPass, p.c_str(), sizeof(_joinPass));
  if (online() && WiFi.SSID() == ssid && (!pass[0] || p == _pass)) {
    addNet(_joinSsid, _joinPass);                       // already on it: just keep it first
    _tryIdx = 0;
    _join = J_CONNECTED;
  } else {
    _join = J_CONNECTING;
    _connectAt = millis() + 300;                        // after the page's reply has gone out
  }
}

// Forget saved network i (the one in use stays joined until it drops)
void JogDeckSettings::forgetNet(int i) {
  if (i < 0 || i >= _netSaved) return;
  Serial.printf("Settings: forgot Wi-Fi %s\n", _nets[i].ssid);
  for (int j = i; j < _netSaved - 1; j++) _nets[j] = _nets[j + 1];
  _netSaved--;
  _netCount = _netSaved;
  saveNets();
  loadNets();
  _tryIdx = -1;
  for (int j = 0; j < _netCount; j++)                     // where the one in use is now
    if (!strcmp(_nets[j].ssid, _ssid)) _tryIdx = j;
}

void JogDeckSettings::sendStatus() {
  static const char *names[] = {"idle", "connecting", "connected", "badpw", "notfound"};
  String o = "{\"state\":\"";
  o += names[_join];
  o += "\",\"ip\":";
  json(o, online() ? WiFi.localIP().toString() : String());
  o += '}';
  _server->sendHeader("Cache-Control", "no-store");
  _server->send(200, "application/json", o);
}

void JogDeckSettings::handleOrder() {
  JVal b;
  if (!parseBody(*_server, b) || b.t != JVal::ARR) { reply(400, "Could not read that"); return; }
  Net keep[MAX_NETS];
  int n = 0;
  for (const JVal &e : b.items) {
    String ssid = e.t == JVal::OBJ ? e.str("ssid") : e.text();
    int at = findNet(ssid.c_str());
    if (at < 0 || at >= _netSaved || n >= MAX_NETS) continue;
    bool dup = false;
    for (int j = 0; j < n; j++) dup |= !strcmp(keep[j].ssid, _nets[at].ssid);
    if (!dup) keep[n++] = _nets[at];
  }
  for (int i = 0; i < _netSaved; i++) {
    bool kept = false;
    for (int j = 0; j < n; j++) kept |= !strcmp(keep[j].ssid, _nets[i].ssid);
    if (!kept) Serial.printf("Settings: forgot Wi-Fi %s\n", _nets[i].ssid);
  }
  for (int i = 0; i < n; i++) _nets[i] = keep[i];
  _netSaved = _netCount = n;
  saveNets();
  loadNets();
  _tryIdx = -1;
  for (int j = 0; j < _netCount; j++)                     // where the one in use is now
    if (!strcmp(_nets[j].ssid, _ssid)) _tryIdx = j;
  reply(200);
}

void JogDeckSettings::handleSave() {
  JVal b;
  if (!parseBody(*_server, b) || b.t != JVal::OBJ) { reply(400, "Could not read that"); return; }
  bool fieldsChanged = false;
  for (size_t i = 0; i < b.keys.size(); i++) {
    const String &key = b.keys[i];
    const JVal &in = b.items[i];
    int tilde = key.indexOf('~');
    if (tilde > 0) {                                       // "settime~tz": the phone's zone name
      Field *f = find(key.substring(0, tilde).c_str());
      if (f && f->type == T_DATETIME && key.endsWith("~tz")) {
        Preferences p;
        char k[16];
        snprintf(k, sizeof(k), "%.13stz", f->key);
        if (p.begin(_ns, false)) { p.putString(k, in.text().substring(0, 48)); p.end(); }
      }
      continue;
    }
    Field *f = find(key.c_str());
    if (!f || f->type == T_FILES) continue;
    String v;
    switch (f->type) {
      case T_NUMBER: v = String(constrain((long)in.text().toInt(), f->min, f->max)); break;
      case T_TOGGLE: v = (in.t == JVal::BOOL ? in.b : in.text().toInt() != 0) ? "1" : "0"; break;
      case T_CHOICE: {
        String opts[64];
        int n = splitOptions(f->extra, opts, 64);
        v = String(constrain((long)in.text().toInt(), 0L, (long)max(0, n - 1)));
        break;
      }
      case T_SECRET:
        v = in.text();
        if (!v.length()) continue;                         // empty: keep the saved one
        break;
      case T_LIST:
        if (in.t == JVal::ARR) {
          for (size_t k = 0; k < in.items.size(); k++) { if (k) v += '\n'; v += in.items[k].text(); }
        } else v = in.text();
        v.replace("\r", "");
        break;
      case T_ROWS: {
        RowColumn cols[8];
        int nc = parseColumns(f->accept, cols, 8);
        String all;
        for (const JVal &row : in.items) {
          if (row.t != JVal::OBJ) continue;
          String l;
          for (int c = 0; c < nc; c++) {
            String part;
            if (cols[c].kind == "toggle") {
              const JVal *onv = row.at("on");
              part = onv && ((onv->t == JVal::BOOL && !onv->b) || onv->text() == "0") ? "0" : "1";
            } else {
              part = row.str(cols[c].name.c_str());
            }
            part.replace("|", "/");
            part.replace("\n", " ");
            if (c) l += " | ";
            l += part;
          }
          all += l + "\n";
        }
        v = cleanRows(*f, all);
        break;
      }
      case T_PICKS: {
        String all;
        for (const JVal &p : in.items) {
          if (p.t != JVal::OBJ) continue;
          String name = p.str("name");
          name.replace("|", "");
          name.replace("\n", " ");
          all += name + " | " + p.str("id") + "\n";
        }
        v = cleanPicks(*f, all);
        break;
      }
      case T_TIME: {                                       // "7:5" -> "07:05"; nonsense: keep the old one
        String t = in.text();
        int colon = t.indexOf(':');
        if (colon < 1) continue;
        int hh = t.substring(0, colon).toInt(), mm = t.substring(colon + 1).toInt();
        if (hh < 0 || hh > 23 || mm < 0 || mm > 59) continue;
        char buf[6];
        snprintf(buf, sizeof(buf), "%02d:%02d", hh, mm);
        v = buf;
        break;
      }
      case T_DATETIME: {                                   // digits only: UTC Unix time
        for (char ch : in.text()) if (isdigit((uint8_t)ch)) v += ch;
        if (v.length() > 12) v = "";
        break;
      }
      default:
        v = in.text();
        v.replace("\r", "");
        break;
    }
    if (v.length() > MAX_TEXT) {
      String e = String(f->label) + " is too long";
      reply(400, e.c_str());
      return;
    }
    if (storeValue(*f, v)) fieldsChanged = true;
  }
  reply(200);
  if (fieldsChanged) noteChanged();
}

// Files arrive in pieces. Over Wi-Fi one long request can stall for good
// part-way (seen at about 45 KB on an ESP32-S3), so the page sends each file
// as 32 KB pieces, one request each, and retries a piece that fails:
// POST /api/files with headers X-Key, X-Name (URL-encoded), X-At (offset) and
// X-Total (size), the piece as the body. Pieces are added to /.upload and the file is moved into
// place when the last one is in. A small multipart form
// (curl -F "f=@pic.png" "http://jogdeck.local/api/files?key=pictures") is taken
// whole. Nothing is held in RAM: every piece goes straight to LittleFS.
static const char *UPLOAD_PART = "/.upload";

void JogDeckSettings::handleUpload() {
  WebServer &s = *_server;
  if (s.hasRaw()) {
    HTTPRaw &r = s.raw();
    if (r.status == RAW_START) {
      // the query is not read yet at this point: the page says it in headers too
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
    uploadStart(s.arg("key"), up.filename, 0, 0);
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
    reply(_uploadError.startsWith("Not enough") || _uploadError.endsWith("full") ? 507 : 400, _uploadError.c_str());
    return;
  }
  reply(200);
  if (_uploadDone) {
    _uploadDone = false;
    noteChanged();
  }
}

void JogDeckSettings::handleDelete() {
  JVal body;
  if (!parseBody(*_server, body)) { reply(400, "Could not read that"); return; }
  Field *f = find(body.str("key").c_str());
  String name = safeName(body.str("name"));
  if (f && f->type == T_FILES && name.length() && mountFiles()) {
    String path = f->extra;
    if (!path.endsWith("/")) path += '/';
    LittleFS.remove(path + name);
    noteChanged();
  }
  reply(200);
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
  JogDeck.menuPause();                   // here a hold opens setup, not the menu
  _shownHash = 0;                        // draw at once
  for (;;) {
    loop();
    if (screenChanged()) drawScreen();
    JogEvent e = JogDeck.jog();
    if (e == JOG_HOLD) openSetup();      // change the Wi-Fi
    else if (e != JOG_NONE) break;
    delay(10);
  }
  JogDeck.menuResume();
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

// ── Software: this program's version, and the others to install ─────────────

void JogDeckSettings::sendApps() {
  String o;
  o.reserve(3072);
  bool ok = online() && JogDeckApps.check();
  o += "{\"id\":"; json(o, JogDeckApps.id());
  o += ",\"version\":"; json(o, JogDeckApps.version());
  o += ",\"ok\":"; o += ok ? "true" : "false";
  o += ",\"error\":"; json(o, ok ? "" : (online() ? JogDeckApps.error() : "JogDeck is not on Wi-Fi yet"));
  o += ",\"apps\":[";
  for (int i = 0; ok && i < JogDeckApps.count(); i++) {
    const JogDeckApp &a = JogDeckApps.app(i);
    if (i) o += ",";
    o += "{\"id\":"; json(o, a.id);
    o += ",\"version\":"; json(o, a.version);
    o += ",\"date\":"; json(o, a.date);
    o += ",\"size\":"; o += a.size;
    o += ",\"note\":"; json(o, a.note);
    o += "}";
  }
  o += "]}";
  _server->send(200, "application/json", o);
}

void JogDeckSettings::handleInstall() {
  JVal b;
  if (!parseBody(*_server, b) || b.t != JVal::OBJ) { reply(400, "Could not read that"); return; }
  String id = b.str("id");
  if (!JogDeckApps.find(id.c_str())) { reply(400, "That app is not in the list"); return; }
  JogDeckApps.requestInstall(id.c_str());
  reply(200);
}
