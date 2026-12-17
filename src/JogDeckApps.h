/*
  JogDeckApps - update this program, or swap it for another, over Wi-Fi.

      #include <LonelyBinaryJogDeck.h>
      #include <JogDeckApps.h>

      #define APP_VERSION "1.2.0"

      void setup() {
        JogDeck.begin();
        JogDeckApps.begin("Weather", APP_VERSION);   // the folder's name, and this version
        ...
      }
      // in your menu:  JogDeckApps.open();   then draw your screen again

  What it gives every program:
    - Hold the wheel UP while JogDeck powers on: the Apps screen opens, even
      when the program itself would not start properly.
    - The Apps screen lists every JogDeck project with its latest version.
      UP / DOWN to look, press to update or install, hold to leave.
    - The phone settings page (JogDeckSettings) gets a Software card with
      the same: update, or install another project.
    - It only installs when someone says so. The list and the programs come
      from the JogDeck install page over HTTPS (the certificate is checked),
      and a program is used only if its SHA-256 matches the list.
    - Holding the wheel in for 3 seconds opens the settings menu (Wi-Fi,
      Apps, About, Reset, and the program's own settings if it has a
      JogDeckSettings page): see JogDeckSettings.h.
    - A program installed this way is on trial: if it has not run for 20
      seconds (or gone to sleep) before the next restart, JogDeck goes back to
      the one before and says so. Your settings, Wi-Fi and files stay.

  Wi-Fi is the one JogDeckSettings keeps, shared by every program. A program
  without a settings page can still use the Apps screen: when there is no
  Wi-Fi yet it shows a QR code for the setup page.

  MIT License - Lonely Binary
*/
#ifndef JOGDECK_APPS_H
#define JOGDECK_APPS_H

#include <Arduino.h>
#include <LonelyBinaryJogDeck.h>

class JogDeckSettings;

#ifndef JOGDECK_APPS_URL
// Where the list of projects lives: one line per project (see tools/flash/build.py in the JogDeck repo)
#define JOGDECK_APPS_URL "https://lonely-binary.github.io/ESP32-S3-JogDeck/firmware/apps.txt"
#endif
#define JOGDECK_APPS_MAX 32

struct JogDeckApp {
  char     id[24];          // the project's folder name, e.g. "Weather"
  char     version[12];     // "1.2.0"
  char     date[11];        // "2026-12-15"
  uint32_t size;            // bytes of the program
  char     sha256[65];      // of the program, in hex
  char     url[112];        // where to get it
  char     note[120];       // the first line of what changed in this version
};

class JogDeckAppsClass {
 public:
  // id: this project's folder name. version: APP_VERSION. settings: the program's own page, if it has one.
  void begin(const char *id, const char *version, JogDeckSettings *settings = nullptr);
  void begin(JogDeckSettings &settings);       // takes the name and version from the settings

  // The full-screen Apps screen. Returns when the person leaves it; draw your screen again then.
  // (Installing restarts JogDeck instead of returning.)
  void open();

  // The list of projects. check() fetches it when Wi-Fi is up (at most every 10 minutes unless force).
  bool check(bool force = false);
  bool listed() const { return _count > 0; }
  int  count() const { return _count; }
  const JogDeckApp &app(int i) const { return _apps[i]; }
  const JogDeckApp *find(const char *id) const;
  bool updateAvailable() const;                // a newer version of this program is listed
  const char *latest() const;                  // its version, or "" if not listed

  const char *id() const { return _id; }
  const char *version() const { return _version; }
  bool begun() const { return _begun; }
  const char *error() const { return _error; }

  // Download, check and switch to another program (or a newer one of this). Draws its own progress
  // and restarts JogDeck when it worked; returns false (see error()) when it did not.
  bool install(const char *id);

  // For JogDeckSettings: the phone page asks for an install, the next loop() runs it
  void requestInstall(const char *id);
  // For the settings menu: the program's settings, or a page of our own for a program without one
  JogDeckSettings *settingsForMenu();
  void runRequested();
  static int compare(const char *a, const char *b);   // versions: <0, 0, >0

 private:
  void  openScreen();
  bool  ensureWifi(bool interactive);
  void  restoreWifi();
  void  drawList(int sel);
  bool  confirm(const JogDeckApp &a);
  void  message(const char *top, const char *line1, const char *line2 = nullptr, lb_color_t color = LB_WHITE);
  void  progress(const JogDeckApp &a, int pct, const char *what);
  bool  download(const JogDeckApp &a);
  bool  lowBattery();
  void  afterStart();

  const char       *_id = "", *_version = "";
  JogDeckSettings  *_settings = nullptr;
  JogDeckSettings  *_own = nullptr;            // a page of our own, for programs without one
  bool              _begun = false, _wifiWasOff = false;
  JogDeckApp       *_apps = nullptr;
  int               _count = 0;
  uint32_t          _checkedAt = 0;
  char              _error[64] = "";
  char              _pending[24] = "";
};

extern JogDeckAppsClass JogDeckApps;

#endif
