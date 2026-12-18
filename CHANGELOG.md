# Changelog

What changed in each version of the Lonely Binary JogDeck library, newest first.
Version numbers follow [Semantic Versioning](https://semver.org): a new feature raises the middle number, a fix raises the last one.

## 0.7.1 · 2026-12-18
- Power off and sleep are silent at once: the speaker stops before the goodbye screen, even when another task of the program keeps sending it sound (Radio did, so it played on until the screen was dark). New: `JogDeck.speaker.silence()`; after it `write()` refuses sound (it waits as long as the sound would have played, so a feeding task does not spin), `tone()` and `playWav()` return false.
- Charging while off: plugging in a charger wakes JogDeck into a charging view instead of the program. The battery fills on the screen for 10 s (UP or DOWN shows it again) and the RGB light breathes in teal; a press in starts the program. Charged: FULL and a green light for a minute, then off again. Unplugged: off again at once. Powering off (or `sleep()`) while it charges goes straight to the view. `~charge` on Serial shows it for testing. A battery that is already full does not make the charger signal, so plugging in then shows nothing.

## 0.7.0 · 2026-12-17
- A settings menu on JogDeck itself, in every program with `JogDeckSettings` or `JogDeckApps`: hold the wheel in for 3 seconds. A ring fills from 0.6 s; when it is full the menu opens. Cards, one at a time: UP / DOWN move, press opens, hold goes back.
  - Wi-Fi: the saved networks with their signal, press one to use it now; nearby networks (open ones join at once, a password is typed letter by letter with the wheel or on the phone); forget a network.
  - Brightness, Volume and Time zone, when the program has such a setting (a text time zone gets a list of cities).
  - The program's own settings: numbers, on/off, choices and times are set right there; the rest shows the QR code of the phone page.
  - Apps, About (versions, IP, jogdeck.local, battery, the page's QR code), Power off (asked once) and Reset (forget all Wi-Fi, factory reset, each asked twice).
  - The program needs no change: while the menu is open `jog()` does not return, and the program's screen, font and text colours are put back when it closes. Values set there come like the page's: `changed()` and `onChange`.
  - On Serial, `~menu` opens it and `~u` `~d` `~c` `~h` move the wheel, for testing.
- `JOG_HOLD` now comes when the wheel is let go (after 0.6 s, before 3 s) in programs that have the menu. Programs without `JogDeckSettings` or `JogDeckApps` are as before.
- Power off, in every program: `JogDeck.powerOff()` shows a goodbye, fades the light, switches off sound, RGB light, Wi-Fi and the screen, and sleeps until the wheel is pressed in (UP and DOWN do not wake it); the press starts the program again. Also as Power off in the settings menu and `~off` on Serial. New: `JogDeck.autoOff(minutes)` (off by default), `onPowerOff(fn)`, `wokeFromPowerOff()`.
- The press that wakes JogDeck from `sleep()` or `powerOff()` is no longer seen by `held()` until it is let go (as `jog()` already did), so a program that checks `held(JOG_CENTER)` at the start does not open its Wi-Fi setup after waking.
- New: `JogDeck.menuOpen()`, `menuClosed()`, `menuPause()` / `menuResume()`, `openMenu()` and `settings.openMenu()`.
- Settings page, rows: a text column longer than 60 characters (a web address) gets a line of its own under the others, instead of a narrow box beside them.

## 0.6.1 · 2026-12-15
- Apps screens: messages show in their real colours (teal, orange-red) instead of cut-down ones.

## 0.6.0 · 2026-12-15
- `JogDeckApps`: update a program, or swap it for another JogDeck project, over Wi-Fi. Hold the wheel UP while switching on, call `JogDeckApps.open()` from a menu, or use the new Software card on the phone settings page.
- Programs come in small pieces with HTTPS, and are only used when their SHA-256 matches the list.
- A program installed this way that fails to start goes back to the one before, and says so.

## 0.5.0 · 2026-12-15
- Every program can now give its own version: `JogDeckSettings settings("Weather", "1.2.0");`. The phone settings page shows it at the foot, next to the library's version.
- `JOGDECK_LIBRARY_VERSION` tells a sketch which version of this library it was built with.

## 0.4.0 · 2026-12-15
- New look for the phone settings page, in light and dark, with settings grouped into cards (`settings.group("Alerts")`).
- Adding a Wi-Fi network on the page now waits until it really connects, and says so when the password is wrong or the network can't be found.
- Pictures upload in small pieces, so big files arrive safely.

## 0.3.1 · 2026-12-14
- Web addresses in a setting's help text can be tapped.
- A key or password that hasn't been set yet is marked "Not set yet".

## 0.3.0 · 2026-12-14
- New setting types: time, date and time (with "Use this phone's time"), and picks (choose from a list, then rename).
- The Wi-Fi card has a Connect button and can show the password while you type it.

## 0.2.0 · 2026-12-13
- `JogDeckSettings`: every program gets Wi-Fi (up to 5 saved networks) and a settings page you open on your phone by scanning the screen.
- `held()` for the wheel.

## 0.1.0 · 2026-12-13
- First release: the screen, jog wheel, speaker, battery, RGB light and sleep of JogDeck, for Arduino and MicroPython.
