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
| `JOG_HOLD` | pressed in and held |
| `JOG_NONE` | nothing |

For things that go on while you hold the wheel, ask `JogDeck.held(JOG_UP)`, `held(JOG_DOWN)` or
`held(JOG_CENTER)`: `true` while it is held there, debounced. It does not use up the events of
`jog()`, so you can use both.

```cpp
if (JogDeck.held(JOG_DOWN)) reelIn();
```

`JogDeck.idle()` is the time since the last touch in milliseconds. `JogDeck.stayAwake()` starts it
from zero again.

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

`01_Hello`, `02_Sounds`, `03_Battery`, `04_Sleep`, `05_LVGL`: **File > Examples > Lonely Binary
JogDeck**.

## License

[MIT](LICENSE) © 2026 Lonely Binary
