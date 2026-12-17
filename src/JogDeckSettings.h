/*
  JogDeckSettings - a settings page for every JogDeck program.

  A program says what can be set. JogDeck then offers a web page for it: on
  its own Wi-Fi (JogDeck-XXXX, the "setup" network) until it knows yours, and
  after that on your home Wi-Fi at http://jogdeck.local. Values are kept in
  flash, so they are still there after a reboot or a new upload.

      #include <LonelyBinaryJogDeck.h>
      #include <JogDeckSettings.h>

      JogDeckSettings settings("Weather");        // the page's title

      void setup() {
        JogDeck.begin();
        settings.text("city", "City", "Sydney", "The weather of which place");
        settings.number("every", "Update every (minutes)", 15, 5, 120);
        settings.begin();                         // join Wi-Fi, or open setup
      }

      void loop() {
        settings.loop();                          // call it every loop()
        if (settings.screenChanged()) settings.drawScreen();
        if (settings.changed()) Serial.println(settings.get("city"));
      }

  ── Fields ─────────────────────────────────────────────────────────────────
  Declare them in setup(), before begin() or load(). key: up to 15 letters,
  digits or _, different for each field. help is optional (nullptr or leave out).

    text(key, label, default, help)               one line of text
    secret(key, label, help)                      a password or API key: never
                                                  shown on the page again
    number(key, label, default, min, max, help)   a whole number
    toggle(key, label, default, help)             on / off
    choice(key, label, "A|B|C", defaultIndex, help)   one of a list
    list(key, label, defaultLines, help)          many lines, one item each,
                                                  e.g. "BBC | http://..."
    files(key, label, "/paint", ".bmp,.png", help)    files uploaded into a
                                                  folder of LittleFS
    rows(key, label, columns, defaultLines, maxRows, help)
                                                  a list edited row by row:
                                                  reorder, switch on/off,
                                                  delete, add (see Rows)
    time(key, label, "07:00", help)               a time of day, picked: "HH:MM" (24 h)
    dateTime(key, label, help)                    a date and time, picked, or
                                                  the "Use this phone's time"
                                                  button. Kept as UTC Unix time
                                                  in digits, and the phone's zone
                                                  name in key + "tz"; empty until
                                                  set. Use it once, then set(key, "").
    picks(key, label, "Option A|Option B", defaultLines, maxItems, help)
                                                  a list where each item is picked
                                                  from the options and can be
                                                  renamed. Kept as lines
                                                  "Name | optionIndex": line(key, i, 0)
                                                  is the name, line(key, i, 1).toInt()
                                                  the option. Blank name: the
                                                  option's short name ("UTC+10 Sydney,
                                                  Melbourne" -> "Sydney").
    rowsHint(key, "BTC,ETH,SOL")                  one-tap suggestions to add
    rowsGuess(key, "Crypto=BTC,ETH;Stock=*")      the choice a suggestion gets
                                                  from its first column
    group("Alarm")                                the fields after it go in a
                                                  card titled "Alarm" (before the
                                                  first group(): "Settings")

  ── Rows ───────────────────────────────────────────────────────────────────
  columns says what each row holds, "name:kind[:arg]" joined with "|":
      text:20         text, at most 20 characters (no arg: 40; up to 200,
                      and over 60 gets a line of its own: a web address)
      upper:7         text in CAPITALS, at most 7 characters
      choice:A,B,C    one of these (kept as its text)
      toggle          on/off (kept as 1 or 0); the row's on/off switch
      number:0,100    a whole number from 0 to 100
  e.g. settings.rows("watch", "Watchlist", "symbol:upper:7|type:choice:Crypto,Stock|on:toggle",
                     "BTC | Crypto | 1\nAAPL | Stock | 1", 10);
  Each row is kept as one line, "BTC | Crypto | 1", so lines(), line(key, i)
  and line(key, i, part) read it like a list. The page trims, caps lengths,
  refuses a first column that is already there (any case), keeps at most
  maxRows and keeps the order; the board checks all that again on saving.
    rowOn(key, i)       row i's on/off switch (true if it has none)

  ── Reading values ─────────────────────────────────────────────────────────
    get(key)            the text (for a choice: the chosen option's text)
    getInt(key)         a number (for a choice: its index, 0 = first;
                        for a toggle: 1 or 0)
    getBool(key)        a toggle
    lines(key)          how many lines a list has (empty lines are skipped)
    line(key, i)        line i of a list, trimmed
    line(key, i, part)  part of it: line("stations", 2, 1) is the text after
                        the first "|" of the third line
    fileCount(key)      how many files a files field has
    file(key, i)        the full path of file i, e.g. "/paint/heart.bmp"
    files()             the LittleFS, to open them: settings.files().open(...)
    set(key, value)     change and keep a value from the program itself
                        (e.g. the last station). Does not call onChange.

  ── Wi-Fi and the page ─────────────────────────────────────────────────────
  Up to 5 Wi-Fi networks are kept (home, office, a phone hotspot...), shared
  by all programs. The page lists them: add one (tried at once, and kept, first
  in the list, only once it works), forget one, move one up or down. JogDeck
  joins the first one in that order that it can see, and when a network is
  lost it tries the others in turn.
  Passwords never go back to the page. Build flags -DWIFI_SSID=\"name\"
  -DWIFI_PASSWORD=\"password\" add one more network, tried last.

    begin()        load values; join a saved Wi-Fi (waits up to 10 s).
                   None saved, or none could be joined: opens setup.
                   Holding the wheel IN while JogDeck starts also opens setup.
                   Returns online().
    load()         only load the values, no Wi-Fi at all. For programs that
                   need no internet: call openSetup() from a menu later.
    loop()         keeps the page, the setup network and the screen state
                   going. Call it on every loop(); it never waits.
    openSetup()    open the setup network JogDeck-XXXX now, e.g. from a menu.
                   It stays open until a new Wi-Fi works or closeSetup().
    closeSetup()   close it again
    forgetWifi()   forget all saved Wi-Fi networks and open setup
    wifiName()     the network JogDeck is on (or trying), e.g. "Home"
    end()          Wi-Fi off (saves battery); values stay readable
    online()       joined to the home Wi-Fi
    setupOpen()    the setup network is open
    changed()      true once after the page saved new values or files
    onChange(fn)   or: fn() is called after the page saved new values or files
    address()      "http://192.168.1.23" (or the setup address)
    apName()       "JogDeck-4F2A"

  ── The menu on JogDeck itself ─────────────────────────────────────────────
  Hold the wheel in for 3 seconds, in any program: a ring fills from 0.6 s,
  and when it is full the settings menu opens. Let go before that and the
  program gets its JOG_HOLD as always (it comes when the wheel is let go).
  Cards, one at a time: UP / DOWN move, press opens, hold goes back.
    Wi-Fi          the saved networks with their signal: press one to use it
                   now. Nearby networks (open ones join at once; a password is
                   typed with the wheel, or on the phone with the QR code),
                   set up on the phone, forget a network.
    Brightness, Volume, Time zone
                   only when the program has such a setting (key "bright",
                   "volume", "tz" or "zone", or a label that starts so). A
                   text time zone (a POSIX TZ string) gets a list of cities.
    <program>      every other setting: number, toggle, choice and time are
                   set right there; text, secret, list, rows, picks, files and
                   dateTime show "on your phone" and the QR code of the page.
    Apps           the JogDeckApps screen: update, or install another project
    About          program and library version, IP, jogdeck.local, battery,
                   and the QR code of the page
    Power off      asked once (press: off, hold: back); JogDeck.powerOff():
                   a goodbye, then off until the wheel is pressed in, which
                   starts the program again. Settings and Wi-Fi are kept.
    Reset          forget all Wi-Fi, or a factory reset (every program's
                   settings, Wi-Fi and files), each asked twice
  The program does nothing for it: while the menu is open jog() does not
  return, and the program's screen is put back when it closes. A value set
  in the menu is kept like one from the page: changed() is true and
  onChange runs, once the menu has closed.
    openMenu()     open it from the program's own menu
    JogDeck.menuOpen(), JogDeck.menuClosed(), menuPause() / menuResume(): see
                   LonelyBinaryJogDeck.h
  On Serial: "~menu" opens it, then "~u" "~d" "~c" "~h" move the wheel,
  "~t text" types text into a password, "~close" closes it. "~off" powers
  off, in the menu or not. Each screen is printed as a line starting "Menu:".

  ── The screen ─────────────────────────────────────────────────────────────
    showAddress()       the "SETTINGS" menu item in one call: joins Wi-Fi if the
                        program has not yet, shows the code and the address
                        (the IP number and jogdeck.local) and keeps the page
                        working until the wheel is moved or pressed; holding
                        it opens setup to change the Wi-Fi. Then returns, and
                        the program redraws its own screen.
    drawScreen()        clear the screen, draw the code and the lines, flush()
    screenChanged()     true once whenever what drawScreen() shows changed
    drawQr(x, y)        only the code, 74 x 74 by default, to style your own
    drawQr(x, y, size, dark, light)
    message(1), message(2)   the two lines, e.g. "Join JogDeck-4F2A"
    message(3)          a third, smaller line: on the home Wi-Fi, which one
                        ("Wi-Fi: Home"); empty otherwise

  What the code holds: in setup, first "join JogDeck-XXXX" (a phone camera
  offers to join it), and once a phone has joined, the page's address. On the
  home Wi-Fi, the page's address as an IP number (http://192.168.1.23/):
  many Android phones cannot open .local names. The screen shows the IP
  number too, and it is printed on Serial when the Wi-Fi connects.

  Works next to USB HID and I2S audio: nothing here waits, and the page is
  small. Each program keeps its own values; the Wi-Fi is shared by all of
  them, so you type it in only once.

  MIT License - Lonely Binary
*/
#ifndef JOGDECK_SETTINGS_H
#define JOGDECK_SETTINGS_H

#include <Arduino.h>
#include <FS.h>
#include <LonelyBinaryJogDeck.h>

#ifndef JOGDECK_SETTINGS_MAX
#define JOGDECK_SETTINGS_MAX 16          // the most fields one program can have
#endif

class WebServer;
class DNSServer;
class JogDeckMenu;

class JogDeckSettings {
 public:
  // program: the name on the page.  version: the program's own version, e.g. "1.2.0" (shown at the foot of the page)
  explicit JogDeckSettings(const char *program, const char *version = nullptr);
  const char *version() const { return _version; }

  // ── Fields ────────────────────────────────────────────────────────────
  void text(const char *key, const char *label, const char *def = "", const char *help = nullptr);
  void secret(const char *key, const char *label, const char *help = nullptr);
  void number(const char *key, const char *label, long def, long min, long max, const char *help = nullptr);
  void toggle(const char *key, const char *label, bool def, const char *help = nullptr);
  void choice(const char *key, const char *label, const char *options, int def = 0, const char *help = nullptr);
  void list(const char *key, const char *label, const char *def = "", const char *help = nullptr);
  void files(const char *key, const char *label, const char *folder, const char *accept = "", const char *help = nullptr);
  void rows(const char *key, const char *label, const char *columns, const char *def = "", int maxRows = 20,
            const char *help = nullptr);
  void rowsHint(const char *key, const char *hints);
  void time(const char *key, const char *label, const char *def = "07:00", const char *help = nullptr);
  void dateTime(const char *key, const char *label, const char *help = nullptr);
  void picks(const char *key, const char *label, const char *options, const char *def = "", int maxItems = 10,
             const char *help = nullptr);
  void rowsGuess(const char *key, const char *guess);
  void group(const char *title);

  // ── Values ────────────────────────────────────────────────────────────
  String get(const char *key);
  long   getInt(const char *key);
  bool   getBool(const char *key) { return getInt(key) != 0; }
  int    lines(const char *key);
  String line(const char *key, int index, int part = -1);
  bool   rowOn(const char *key, int index);
  int    fileCount(const char *key);
  String file(const char *key, int index);
  fs::FS &files();
  void   set(const char *key, const String &value);
  void   set(const char *key, long value) { set(key, String(value)); }

  // ── Wi-Fi and the page ────────────────────────────────────────────────
  bool begin(uint32_t waitMs = 10000);
  void load();
  void loop();
  void openSetup();
  void closeSetup();
  void forgetWifi();
  const char *wifiName() const { return _ssid; }
  void end();
  bool online();
  bool setupOpen() const { return _ap; }
  bool changed() { bool c = _changed; _changed = false; return c; }
  void onChange(void (*fn)()) { _onChange = fn; }
  String address();
  const char *apName();
  const char *program() const { return _program; }
  // The settings menu on JogDeck (see above). False if it could not open.
  bool openMenu() { if (!_loaded) load(); return JogDeck.openMenu(); }
  // The settings of this program (the last one loaded): what the menu shows
  static JogDeckSettings *active() { return _active; }

  // ── The screen ────────────────────────────────────────────────────────
  void showAddress(uint32_t waitMs = 10000);
  void drawScreen();
  bool screenChanged();
  void drawQr(int16_t x, int16_t y, int16_t size = 74, lb_color_t dark = LB_BLACK, lb_color_t light = LB_WHITE);
  const char *message(int which);

 private:
  friend class JogDeckMenu;
  enum Type : uint8_t { T_TEXT, T_SECRET, T_NUMBER, T_TOGGLE, T_CHOICE, T_LIST, T_FILES, T_ROWS, T_TIME, T_DATETIME, T_PICKS };
  struct Field {
    const char *key, *label, *help, *extra, *accept, *hint, *guess, *group;
    Type type;
    long min, max, defNum;
    String value;
  };

  Field *find(const char *key);
  Field *add(const char *key, const char *label, const char *help, Type type);
  String defaultOf(const Field &f);
  void   saveField(Field &f);
  bool   mountFiles();
  void   startWifi();
  void   startServer();
  void   startAp();
  void   stopAp();
  void   updateScreenText();
  void   makeQr(const char *text);
  String cleanRows(const Field &f, const String &in);
  String cleanPicks(const Field &f, const String &in);
  bool   storeValue(Field &f, const String &value);   // keep it if it changed
  void   noteChanged();                              // changed() and onChange
  void   startJoin(const char *ssid, const char *pass);   // tried first, saved once it works
  void   forgetNet(int i);
  // Wi-Fi networks
  void   loadNets();
  void   saveNets();
  int    findNet(const char *ssid);
  void   addNet(const char *ssid, const char *pass);
  void   tryNet(int i);
  int    pickNet(bool scan);

  // the page
  void sendPage();
  void sendConfig();
  void sendScan();
  void handleSave();
  void handleConnect();
  void sendStatus();
  void handleOrder();
  void sendApps();
  void handleInstall();
  void reply(int code, const char *error = nullptr);
  void joinNow(const char *ssid, const char *pass);
  void handleUpload();
  void handleUploadDone();
  void uploadStart(const String &key, const String &filename, size_t offset, size_t total);
  void uploadWrite(const uint8_t *buf, size_t n);
  void uploadEnd(bool aborted);
  void handleDelete();
  void handleNotFound();
  bool captive();

  const char *_program;
  const char *_version;
  char        _ns[16];               // where this program's values are kept
  Field       _fields[JOGDECK_SETTINGS_MAX];
  uint8_t     _count = 0;
  const char *_group = nullptr;      // the card the next fields go in
  bool        _loaded = false;

  static const int MAX_NETS = 5;
  struct Net { char ssid[33], pass[65]; };
  Net      _nets[MAX_NETS + 1];          // saved, in order; +1 for the build-flag one
  uint8_t  _netCount = 0, _netSaved = 0; // all of them / the saved ones
  int8_t   _tryIdx = -1;                 // which one is being joined
  uint32_t _triedAt = 0;
  char     _ssid[33] = {0}, _pass[65] = {0}, _apName[16] = {0};   // the one in use
  bool     _wifiOn = false, _ap = false, _manual = false, _serverOn = false, _mdnsOn = false;
  bool     _changed = false, _filesOk = false, _filesTried = false;
  bool     _wasOnline = false, _savedWifi = false;
  uint32_t _onlineAt = 0, _retryAt = 0, _savedAt = 0;
  void   (*_onChange)() = nullptr;

  WebServer *_server = nullptr;
  DNSServer *_dns = nullptr;
  fs::File   _file;                 // the file being uploaded
  String     _uploadError;
  String     _uploadTo;               // where the file goes when the last piece is in
  size_t     _uploadAt = 0, _uploadTotal = 0;   // this piece's offset, the whole size
  bool       _uploadDone = false;
  uint32_t   _connectAt = 0;          // join the new Wi-Fi after the reply is sent
  // Connect from the page: tried first, saved only once it works
  enum Join : uint8_t { J_IDLE, J_CONNECTING, J_CONNECTED, J_BADPW, J_NOTFOUND };
  Join       _join = J_IDLE;
  char       _joinSsid[33] = {0}, _joinPass[65] = {0};
  uint32_t   _joinAt = 0;
  volatile uint16_t _joinReason = 0;  // why the Wi-Fi last dropped (from the Wi-Fi task)
  bool       _eventsOn = false;
  bool       _changePending = false;    // onChange waits until the menu has closed
  static inline JogDeckSettings *_active = nullptr;

  char     _msg1[40] = {0}, _msg2[40] = {0}, _msg3[48] = {0}, _qrText[64] = {0};
  uint32_t _shownHash = 0;
  uint8_t  _qr[33 * 33];
  uint8_t  _qrSize = 0;
};

#endif  // JOGDECK_SETTINGS_H
