# Changelog

What changed in each version of the Lonely Binary JogDeck library, newest first.
Version numbers follow [Semantic Versioning](https://semver.org): a new feature raises the middle number, a fix raises the last one.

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
