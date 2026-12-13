# JogDeck for MicroPython

Every part of JogDeck in one line each: the screen, the wheel, the speaker, the
battery, the RGB light and deep sleep. The functions are the same as in the
Arduino library, written the Python way (`batteryVolts()` is `battery_volts()`).

This is the library. For the JogDeck board itself (how to plug in the ESP32-S3, the examples and
projects, the 3D-printed case and flashing from the browser), see
[ESP32-S3-JogDeck](https://github.com/Lonely-Binary/ESP32-S3-JogDeck).

## Install

1. Put MicroPython on the ESP32-S3: open
   [ESP32_GENERIC_S3](https://micropython.org/download/ESP32_GENERIC_S3/) and
   follow the steps there. Take the firmware under **"Support for
   Octal-SPIRAM"**, v1.29 or newer.
2. Install the library. On your computer:

   ```bash
   pip install mpremote
   ```

   ```bash
   mpremote mip install github:Lonely-Binary/LonelyBinaryJogDeck/micropython
   ```

   This also installs the Lonely Binary Display library, which drives the screen.

3. **Installing runs nothing**, so the screen stays dark. The board runs
   `main.py` when it starts, so copy an example to it under that name, then
   press RESET on the board:

   ```bash
   mpremote cp examples/04_speaker.py :main.py
   ```

   Run this in the `micropython` folder of this repository. You should see
   eight bars: push the wheel up or down to hear a note, press it in to play
   them all.

Without `mip`, copy these files to the `lib` folder on the board: `jogdeck.py`
from here, and `lb_display.py`, `lb_panels.py` and `st77xx.py` from
[LonelyBinaryDisplay/micropython](https://github.com/Lonely-Binary/LonelyBinaryDisplay/tree/main/micropython).

## First program

```python
from jogdeck import JogDeck, UP, DOWN, BLACK, WHITE

deck = JogDeck()
deck.begin()
canvas = deck.canvas()
number = 0


def show():
    canvas.fill(BLACK)
    canvas.text(str(number), 10, 22, WHITE, scale=4)
    canvas.flush()


show()
while True:
    event = deck.jog()
    if event == UP:
        number += 1
        deck.speaker.tone(880, 50)
        show()
    if event == DOWN:
        number -= 1
        deck.speaker.tone(440, 50)
        show()
```

Save it on the board as `main.py` and it starts by itself. The
[examples](examples) show one part each.

## Functions

| Function | What it does |
|---|---|
| `deck.begin()` | Starts everything. `begin(3)` if you hold the board the other way round |
| `deck.canvas()` | A picture in memory to draw on. Nothing is visible until `canvas.flush()` |
| `deck.display` | The screen itself, an `LBDisplay`. `deck.display.gfx()` draws without `flush()` |
| `deck.jog()` | `UP`, `DOWN`, `CENTER`, `HOLD` or `None`. Never waits, so call it often |
| `deck.held(DOWN)` | `True` while the wheel is held at `UP`, `DOWN` or `CENTER`. Debounced, and it leaves `jog()` alone |
| `deck.idle()` | Milliseconds since the wheel was last touched |
| `deck.stay_awake()` | Lets `idle()` count from zero again |
| `deck.brightness(percent)` | The light of the screen, 0 to 100 |
| `deck.rgb(r, g, b)` | The light on the ESP32-S3 board, 0 to 255 each |
| `deck.battery_volts()` | Battery voltage |
| `deck.battery_percent()` | A rough guess from the voltage, 0 to 100 |
| `deck.charging()` | `True` while the battery charges |
| `deck.speaker.volume(percent)` | 0 to 100. It starts at 30 |
| `deck.speaker.tone(freq, ms)` | Adds a note to the queue. `tone(0, ms)` is a silence |
| `deck.speaker.play_wav(path)` | Adds a WAV file on the board to the queue |
| `deck.speaker.write(samples)` | Plays your own samples: 16-bit mono in an `array("h", ...)`, 16000 a second. For another speed: `write(samples, 22050)` |
| `deck.speaker.playing()` | `True` while there is something to hear |
| `deck.speaker.wait()` | Waits until it is quiet |
| `deck.speaker.stop()` | Silence, and empties the queue |
| `deck.speaker.end()` | Stops and gives the three speaker pins back |
| `deck.sleep()` | Deep sleep. `sleep(60)` also wakes after 60 seconds |
| `deck.woke_by()` | After `begin()`: `UP`, `CENTER`, `"timer"`, or `None` if it did not sleep |
| `deck.slept_seconds()` | How long the last sleep was |

`UP`, `DOWN` and the others are imported from `jogdeck`. So are the colours
`BLACK`, `WHITE`, `RED`, `GREEN`, `BLUE`, `YELLOW`, `MAGENTA`, `CYAN`, `ORANGE`,
`GRAY`, `DARKGRAY`, and `color565(r, g, b)` for any other.

### Drawing

`canvas` and `deck.display.gfx()` have the same functions: `fill(color)`,
`fill_rect(x, y, w, h, color)`, `rect(...)`, `line(x0, y0, x1, y1, color)`,
`hline(x, y, w, color)`, `vline(x, y, h, color)`, `pixel(x, y, color)`,
`circle(x, y, r, color)`, `fill_circle(...)`, `fill_triangle(...)` and
`text(string, x, y, color, bg=BLACK, scale=1)`. A character is 8 x 8 pixels
times `scale`. The screen is 284 x 76.

Use the canvas for anything that moves. `gfx()` draws straight on the screen,
so clearing and drawing again flickers; it is good for changing one small part,
and it does not need the 43 KB of the canvas.

### Sound

`tone()` and `play_wav()` do not wait. The sounds play one after the other
while your program goes on, so this is a melody:

```python
for freq in (523, 659, 784, 1047):
    deck.speaker.tone(freq, 150)
```

MicroPython prepares the next bit of sound between two steps of your program.
Drawing is no problem: on JogDeck, a 44.1 kHz stereo WAV played without a gap
while the canvas was redrawn as fast as it could go. A single step that takes
longer than about 0.1 second can leave a gap.

Copy a WAV file to the board with `mpremote cp hello.wav :hello.wav`, then
`deck.speaker.play_wav("hello.wav")`. It must be 16-bit PCM, mono or stereo,
8000 to 48000 Hz. With any other file you get a `ValueError` that says what is
wrong.

## Limits

- **`flush()` takes about 55 ms.** If you call it on every loop, `jog()` can miss
  a very quick press. Draw when something has changed.
- **The first sound comes about 1/8 second late**, while the speaker starts.
  This is also so after `stop()`, and between a WAV and a sound with another
  sample rate.
- **Very many objects make the sound stop and start.** MicroPython cleans up
  its memory from time to time. With a few hundred objects that takes 5 ms;
  with 40,000 small ones (a long list of lists, say) it took 0.4 second, and
  the sound had gaps. Keep big data in a `bytearray` or an `array`.
- **32 sounds** fit in the queue. When it is full, `tone()` and `play_wav()`
  return `False`. With a `tone()` in a loop that runs fast, check `playing()`
  first.
- **DOWN cannot wake JogDeck**, only UP and CENTER. Deep sleep does not listen
  to the pin that DOWN is on.
- **Waking up starts MicroPython again**, and it runs `main.py`. Variables are
  gone. `machine.RTC().memory()` keeps a few bytes; read it after
  `deck.begin()`.
- **`woke_by()` needs MicroPython v1.29** to tell UP from CENTER. Older versions
  cannot say which one it was: then you get `UP` if the wheel is still pushed up
  when the program starts, and `CENTER` in every other case, which can be wrong.
- **`woke_by()` is `None` after a restart from the computer.** Thonny and
  `mpremote` restart MicroPython, and that hides how the board woke up.
- **`slept_seconds()` is a few percent off.** The clock that runs in deep sleep
  is not exact.
- **Sleep is not off.** The small power light, the USB chip and the speaker
  amplifier go on using a little current. Unplug the battery if you put JogDeck
  away for long.
- With USB in and no battery, the battery functions show the charger, not a
  battery.

MIT License - Lonely Binary
