# Lonely Binary JogDeck

Every part of [JogDeck](https://github.com/Lonely-Binary/ESP32-S3-JogDeck) in one line of code:
the long screen, the jog wheel, the speaker, the battery, the RGB light and sleep.

This is the library. For the JogDeck board itself (how to plug in the ESP32-S3, the examples and
projects, the 3D-printed case and flashing from the browser), see
[ESP32-S3-JogDeck](https://github.com/Lonely-Binary/ESP32-S3-JogDeck).

```cpp
#include <LonelyBinaryJogDeck.h>

void setup() {
  JogDeck.begin();
  JogDeck.display.fillScreen(LB_BLACK);
  JogDeck.display.setTextColor(LB_WHITE);
  JogDeck.display.drawString("Hello", 10, 10);
  JogDeck.display.flush();                        // now show it
}

void loop() {
  if (JogDeck.jog() == JOG_UP)  JogDeck.speaker.tone(880, 100);
  if (JogDeck.idle() > 60000)   JogDeck.sleep();  // the wheel wakes it
}
```

Want to see how each part works underneath? The
[JogDeck basics](https://github.com/Lonely-Binary/ESP32-S3-JogDeck/tree/main/examples/01_Basics)
do the same things without this library.

## Board settings

| **Tools** menu | Value |
|---|---|
| Board | ESP32S3 Dev Module |
| Flash Size | 16MB (128Mb) |
| PSRAM | OPI PSRAM |
| Partition Scheme | 16M Flash (3MB APP/9.9MB FATFS) |
| USB CDC On Boot | **Disabled** on the port marked UART, **Enabled** on the port marked USB |

## Screen

`JogDeck.display` is an `LB_Display`, so everything in
[Lonely Binary Display](https://github.com/Lonely-Binary/LonelyBinaryDisplay) works. It is 284 × 76
pixels. Drawing goes into memory first; `flush()` shows the finished picture, so nothing flickers.

| | |
|---|---|
| `JogDeck.begin()` | start everything; `begin(3)` turns the picture round |
| `JogDeck.brightness(50)` | the light of the screen, 0 - 100 |

## Wheel

`JogDeck.jog()` tells you what happened since you last asked. It never waits, so call it on every
`loop()`.

| | |
|---|---|
| `JOG_UP`, `JOG_DOWN` | pushed; repeats while you hold it there |
| `JOG_CENTER` | pressed in and let go |
| `JOG_HOLD` | pressed in and held (0.6 s); in a program with the [settings menu](#settings-menu-on-jogdeck), when it is let go |
| `JOG_NONE` | nothing |

For things that go on while you hold the wheel, ask `JogDeck.held(JOG_UP)`, `held(JOG_DOWN)` or
`held(JOG_CENTER)`: `true` while it is held there, debounced. It does not use up the events of
`jog()`, so you can use both.

```cpp
if (JogDeck.held(JOG_DOWN)) reelIn();
```

`JogDeck.idle()` is the time since the last touch in milliseconds. `JogDeck.stayAwake()` starts it
from zero again.

The press that switches JogDeck on again (after [`powerOff()`](#power-off) or `sleep()`) is not a
command: `jog()` and `held()` see nothing until it is let go.

## Speaker

You need a small speaker in the SPEAKER connector. Sounds play **in the background**, one after the
other, while your sketch carries on.

| | |
|---|---|
| `JogDeck.speaker.volume(30)` | 0 - 100; it starts at 30 |
| `JogDeck.speaker.tone(440, 200)` | a note: Hz, milliseconds. 0 Hz is a silence |
| `JogDeck.speaker.playWav(LittleFS, "/hi.wav")` | a WAV from LittleFS, FFat or an SD card |
| `JogDeck.speaker.playWav(array, sizeof(array))` | a WAV inside your sketch |
| `JogDeck.speaker.write(samples, count, 16000)` | your own 16-bit samples; this one waits |
| `JogDeck.speaker.playing()` | still something to hear? |
| `JogDeck.speaker.wait()` | wait until it is quiet |
| `JogDeck.speaker.stop()` | stop, and forget the sounds still to come |

WAV files must be 16-bit PCM, mono or stereo, 8000 - 48000 Hz. Up to 32 sounds can wait their turn;
`tone()` returns `false` when the queue is full.

## Battery and light

| | |
|---|---|
| `JogDeck.batteryVolts()` | for example 3.92 |
| `JogDeck.batteryPercent()` | a rough guess from the voltage |
| `JogDeck.charging()` | `false` with USB plugged in usually means the battery is full |
| `JogDeck.rgb(0, 40, 0)` | the light on the ESP32-S3 board; `rgb(0, 0, 0)` is off |

With USB plugged in and no battery, the voltage and `charging()` jump about and mean nothing.

## Sleep

JogDeck has no power switch, so on battery your sketch should sleep when nobody uses it.

| | |
|---|---|
| `JogDeck.sleep()` | until the wheel is pressed in or pushed UP |
| `JogDeck.sleep(600)` | the same, or after 600 seconds |
| `JogDeck.wokeBy()` | `WOKE_NOT`, `WOKE_UP`, `WOKE_CENTER` or `WOKE_TIMER` |
| `JogDeck.sleptSeconds()` | how long it slept |

- Waking up starts the sketch again from `setup()`. Put `RTC_DATA_ATTR` in front of a variable to
  keep its value.
- DOWN cannot wake it: deep sleep only listens to GPIO0 - GPIO21, and DOWN is on GPIO42.
- Sleep still uses a little current. Unplug the battery if you put JogDeck away for long.

## Power off

JogDeck has no power switch; `powerOff()` is the next best thing. It shows a short goodbye, fades
the screen's light out, switches off the sound, the RGB light, Wi-Fi and the screen, waits until
the wheel is let go, and sleeps until the wheel is **pressed in**. That press starts the program
again from `setup()`; settings and Wi-Fi are kept as always. UP and DOWN do not wake it, so a bump in
a bag does not either.

| | |
|---|---|
| `JogDeck.powerOff()` | off now; it does not return |
| `JogDeck.autoOff(10)` | off after 10 minutes without the wheel being touched (checked in `jog()`; `stayAwake()` counts from zero again). `autoOff(0)`, the default, never |
| `JogDeck.onPowerOff(save)` | `save()` runs first, e.g. to keep where the program was |
| `JogDeck.wokeFromPowerOff()` | this start was the press after `powerOff()` (`wokeBy()` is `WOKE_CENTER`) |

In every program with the [settings menu](#settings-menu-on-jogdeck): hold the wheel in for 3
seconds, **Power off**, press. `~off` on Serial does the same.

- The speaker goes quiet first, before the goodbye, even if another task of the program keeps
  sending it sound (`JogDeck.speaker.silence()`; `sleep()` starts with it too).
- On USB it switches off too. The USB serial port goes away while it is off; press the wheel in
  before uploading, or hold BOOT and press RESET. The battery still charges while it is off: the
  charger works without the ESP32-S3.

**Charging while off.** Plug in a charger while JogDeck is off (or asleep) and it wakes into a
charging view instead of the program: the battery fills on the screen for 10 seconds, then the
screen goes dark and the RGB light breathes slowly in teal while it charges. UP or DOWN shows the
screen again; a press in starts the program (the press is not passed on to it).

- Charged: **FULL**, and the light is green for a minute; then off again.
- Unplugged before it is full: off again at once.
- Powering off (or `sleep()`) while it charges goes straight to the charging view.
- A battery that is already full does not make the charger signal, so plugging that in shows nothing.
- The percentage is read while it charges, so it shows higher than the battery really is.
- `~charge` on Serial shows the view for testing (20 seconds as if charging; `~c` starts the program).
- Off is deep sleep, not a cut-off: a little current still flows. Some of it is fixed by the board:
  the battery-voltage divider (two 100 kΩ resistors, so about 20 µA at 4.2 V), the 3.3 V regulator
  of the battery, the speaker amplifier, which has no off pin (it gets no clock or data while
  off), and the parts on the ESP32-S3 board itself. Unplug the battery if you put JogDeck away for weeks.

## Settings page

Programs with things to set (a city, radio stations, timer lengths, pictures) get a web page for
them on your phone. The first time, JogDeck opens its own Wi-Fi, **JogDeck-XXXX**: scan the code on
the screen, join it, and the page opens by itself. Pick your home Wi-Fi there and fill in the
settings. After that the page is at **http://jogdeck.local** (or the address on the screen) on your
home Wi-Fi. The Wi-Fi is shared by all programs, so you type it in only once. Up to 5 networks
are kept (home, office, a phone hotspot): JogDeck joins the first one in the list it can see, and
the page lets you add, forget and reorder them. A network is kept only once JogDeck has joined it,
so a wrong password says so at once. Passwords are never shown again. The page follows the
phone's light or dark mode.

```cpp
#include <LonelyBinaryJogDeck.h>
#include <JogDeckSettings.h>

JogDeckSettings settings("Weather", "1.2.0");  // the title of the page, and your program's version (optional)

void setup() {
  JogDeck.begin();
  settings.text("city", "City", "Sydney", "The weather of which place");
  settings.number("every", "Update every (minutes)", 15, 5, 120);
  settings.begin();                            // join Wi-Fi, or open JogDeck-XXXX
}

void loop() {
  settings.loop();                             // call it every loop()
  if (!settings.online() && settings.screenChanged()) settings.drawScreen();
  if (settings.changed()) Serial.println(settings.get("city"));
}
```

| Field | On the page |
|---|---|
| `text(key, label, default, help)` | one line of text |
| `secret(key, label, help)` | a password or API key, never shown again |
| `number(key, label, default, min, max, help)` | a whole number |
| `toggle(key, label, default, help)` | on / off |
| `choice(key, label, "A\|B\|C", defaultIndex, help)` | one of a list |
| `list(key, label, defaultLines, help)` | many lines, e.g. `BBC \| http://...` each |
| `files(key, label, "/pictures", ".bmp,.png", help)` | upload files to LittleFS |
| `time(key, label, "07:00", help)` | a time of day, picked; "HH:MM" |
| `dateTime(key, label, help)` | a date and time, picked, or "Use this phone's time"; UTC Unix time in digits, zone name in key + "tz" |
| `picks(key, label, "Option A\|Option B", def, maxItems, help)` | a list of items picked from the options and named; lines "Name \| index" |
| `rows(key, label, "symbol:upper:7\|type:choice:Crypto,Stock\|on:toggle", def, maxRows, help)` | a list edited row by row: move up/down, switch on/off, delete, add |

`help` can be left out; an `https://` address in it becomes a link. `settings.group("Alarm")` puts
the fields after it in their own card, titled "Alarm" (before any group: "Settings"). Read the values with `get(key)`, `getInt(key)` and `getBool(key)`; a list
with `lines(key)` and `line(key, i)`, and `line(key, i, 1)` is the part after the first `|`.
`fileCount(key)`, `file(key, i)` and `settings.files().open(...)` read the uploaded files.
A rows field is kept as lines like `BTC | Crypto | 1`, so `lines(key)` and `line(key, i, part)` read
it; `rowOn(key, i)` is its on/off switch. Column kinds: `text:20`, `upper:7` (capitals), `choice:A,B`,
`toggle`, `number:0,100`. `rowsHint(key, "BTC,ETH")` adds one-tap suggestions and
`rowsGuess(key, "Crypto=BTC,ETH;Stock=*")` picks the choice each suggestion gets.
The page sends files in 32 KB pieces, so photos of several MB work. From a computer, a small file
can also go up in one go: `curl -F "f=@pic.png" "http://jogdeck.local/api/files?key=pictures"`.
`set(key, value)` keeps a value from the program itself, such as the last station.

| | |
|---|---|
| `settings.begin()` | join the saved Wi-Fi (up to 10 s); otherwise open the setup network |
| `settings.load()` | only read the values, no Wi-Fi: for programs that need no internet |
| `settings.openSetup()` | open JogDeck-XXXX now, from a menu |
| `settings.forgetWifi()` | forget all saved Wi-Fi networks and open setup |
| `settings.end()` | Wi-Fi off, to save battery |
| `settings.online()`, `setupOpen()` | where it is |
| `settings.changed()` / `onChange(fn)` | the page saved something |
| `settings.showAddress()` | a "SETTINGS" menu item in one call: the code, the IP number and jogdeck.local, until the wheel moves |
| `settings.drawScreen()` | the code and two lines of text, ready made |
| `settings.drawQr(x, y)`, `message(1)`, `message(2)` | the same parts, to draw in your own style |

**Finding the page later:** hold the wheel in for 3 seconds and open **About** in the
[settings menu](#settings-menu-on-jogdeck), or give your menu a SETTINGS item that calls `settings.showAddress()`.
It shows the IP number (Android phones often cannot open `.local` names) and a code that opens
it; the IP is also printed on Serial when the Wi-Fi connects.

**Back to setup:** hold the wheel in while JogDeck starts (switching on or RESET, not waking from
sleep or power off), or let your program call `settings.openSetup()`, as `06_Settings` does on a long press.

The page's source is in `extras/settings-page`; after changing it, run
`python3 extras/settings-page/build.py` to make `src/JogDeckSettingsPage.h` again.

The files go to LittleFS in the partition the **16M Flash (3MB APP/9.9MB FATFS)** scheme calls
`ffat`; it is formatted the first time a program with a `files` field starts. Wi-Fi and values are
kept in flash (NVS) and survive new uploads.

## Settings menu on JogDeck

In every program with `JogDeckSettings` or `JogDeckApps`, **hold the wheel in for 3 seconds**: a ring
fills on the screen from 0.6 s, and when it is full the settings menu opens. Let go before that and
the program gets its `JOG_HOLD` as always; it comes when the wheel is let go.

The menu shows one card at a time: UP / DOWN move, press opens, hold goes back.

| Card | What it does |
|---|---|
| Wi-Fi | the saved networks with their signal: press one to use it now. Nearby networks: open ones join at once, a password is typed letter by letter with the wheel (hold for Done, Delete, abc / ABC / 123 / symbols) or on the phone. Add on the phone, forget a network |
| Brightness, Volume, Time zone | only when the program has such a setting (key `bright`, `volume`, `tz` or `zone`). A text time zone (a POSIX TZ string) gets a list of cities |
| *the program* | its other settings: numbers, on/off, choices and times are set right there; text, lists, rows, files and secrets show the QR code of the phone page |
| Apps | the Apps screen: update, or install another project |
| About | the program's and the library's version, IP, jogdeck.local, battery, the page's QR code |
| Power off | asked once (press: off, hold: back): [`JogDeck.powerOff()`](#power-off). Pressing the wheel in starts the program again |
| Reset | forget all Wi-Fi, or a factory reset (every program's settings, Wi-Fi and files), each asked twice |

A program needs no code for it. While the menu is open, `jog()` does not return: the menu draws
the screen and has the wheel. When it closes, the program's screen is put back as it was, with
its font and text colours. A value set in the menu is saved like one from the phone page, so
`settings.changed()` and `onChange` tell the program, once the menu has closed.

| | |
|---|---|
| `settings.openMenu()` | open it from your own menu |
| `JogDeck.menuOpen()` | it is on the screen now (for code that runs in a callback or another task) |
| `JogDeck.menuClosed()` | true once after it closed, if you would rather draw your screen again |
| `JogDeck.menuPause()` / `menuResume()` | a part where a long press must stay yours, such as a game |

For testing without touching the board, send `~menu` on Serial; then `~u`, `~d`, `~c` (press),
`~h` (hold), `~t text` (type into a password) and `~close`; `~off` powers off. Each screen is printed as a line that
starts with `Menu:`. Only lines that start with `~` are read, so the program's own Serial commands
are left alone.

## Apps: updates over Wi-Fi

`JogDeckApps` lets JogDeck update the program on it, or swap it for another JogDeck project,
over Wi-Fi, without a computer. Add one line after `JogDeck.begin()`:

```cpp
#include <JogDeckApps.h>
#define APP_VERSION "1.2.0"

JogDeckApps.begin("Weather", APP_VERSION);   // the project's folder name and version
JogDeckApps.begin(settings);                 // or: with a settings page, it takes both from there
```

- **Hold the wheel UP while switching on**: the Apps screen opens. UP / DOWN to look through the
  projects, press to update or install, hold to leave. It works even when the program itself
  would not start properly.
- `JogDeckApps.open()` opens the same screen from your own menu. Draw your screen again after it.
- With a settings page, the page gets a **Software** card: this program's version, an update
  button when there is a newer one, and the other projects to install.
- Wi-Fi is the one saved by `JogDeckSettings`, shared by every program. A program without a
  settings page shows the QR code for the setup page the first time.

How it stays safe:

- It only installs when someone asks. The list (`firmware/apps.txt` on the JogDeck install page)
  and the programs come over HTTPS, with the certificate checked.
- The program is downloaded in 32 KB pieces into the spare half of the flash, and used only if
  its SHA-256 matches the list. If anything goes wrong, the half-written copy is thrown away and
  the program that is running keeps running. Nothing restarts.
- A new program is on trial: it has to run for 20 seconds (or go to sleep) before it stays. If it
  restarts before that, JogDeck goes back to the program before and says so on the screen.
- Your settings, Wi-Fi and files stay through every update.

## LVGL

With [Lonely Binary LVGL](https://github.com/Lonely-Binary/LonelyBinaryLVGL) installed, the wheel
works your widgets with two lines:

```cpp
#include <LonelyBinaryJogDeck.h>
#include <LonelyBinaryJogDeckLVGL.h>

void setup() {
  JogDeck.begin();
  JogDeckLVGL.begin();
  // make your widgets here
}

void loop() {
  JogDeckLVGL.loop();
}
```

UP and DOWN move between widgets and pressing in is a click. On a slider, press in, change it, and
press in again when you are done.

## Examples

`01_Hello`, `02_Sounds`, `03_Battery`, `04_Sleep`, `05_LVGL`, `06_Settings`: **File > Examples > Lonely Binary
JogDeck**.

## Versions

This library's history is in [CHANGELOG.md](CHANGELOG.md). Your sketch can check which version it was built with: `JOGDECK_LIBRARY_VERSION`.

## License

[MIT](LICENSE) © 2026 Lonely Binary
