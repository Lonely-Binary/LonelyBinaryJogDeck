"""
jogdeck.py - every part of JogDeck, in one line each.

    from jogdeck import JogDeck, UP, DOWN, CENTER, HOLD, BLACK, WHITE

    deck = JogDeck()
    deck.begin()

    canvas = deck.canvas()
    canvas.fill(BLACK)
    canvas.text("Hello", 10, 10, WHITE, scale=2)
    canvas.flush()

    while True:
        if deck.jog() == UP:
            deck.speaker.tone(880, 100)
        if deck.idle() > 60000:
            deck.sleep()

Runs on the stock MicroPython from micropython.org: ESP32_GENERIC_S3, the
"Octal-SPIRAM" firmware, v1.29 or newer.

Needs lb_display.py, lb_panels.py and st77xx.py from the Lonely Binary Display
library. mip installs them for you:

    mpremote mip install github:Lonely-Binary/LonelyBinaryJogDeck/micropython

MIT License - Lonely Binary
"""

import math
import struct
import time
from array import array

import esp32
import framebuf
import machine
import micropython
from machine import ADC, I2S, Pin
from micropython import const
from neopixel import NeoPixel

import lb_panels
import st77xx
from lb_display import (LBDisplay, BLACK, WHITE, RED, GREEN, BLUE, YELLOW,
                        MAGENTA, CYAN)
from st77xx import color565

ORANGE = color565(255, 140, 0)
GRAY = color565(128, 128, 128)
DARKGRAY = color565(64, 64, 64)

# What the wheel did: deck.jog() returns one of these, or None.
UP = "UP"            # pushed up; repeats while you hold it there
DOWN = "DOWN"        # pushed down; repeats while you hold it there
CENTER = "CENTER"    # pressed in and let go
HOLD = "HOLD"        # pressed in and held

# ---- The wiring ----
PIN_CS = 10
PIN_DC = 9
PIN_RST = 13
PIN_MOSI = 11
PIN_SCLK = 12
PIN_BL = 8           # the screen's light, on when LOW
PIN_UP = 1
PIN_DOWN = 42
PIN_CENTER = 2
PIN_BATTERY = 6      # half the battery voltage
PIN_CHARGING = 14    # LOW while charging
PIN_RGB = 48         # the light on the ESP32-S3 board
PIN_BCLK = 40
PIN_LRCLK = 39
PIN_DIN = 41

# ---- The wheel, in milliseconds ----
_DEBOUNCE = const(20)
_FIRST_REPEAT = const(400)
_REPEAT = const(120)
_HOLD = const(600)

# Battery voltage -> percent, a rough guess for any lithium battery
_BATTERY = ((3.30, 0), (3.60, 10), (3.70, 20), (3.75, 30), (3.80, 40),
            (3.90, 60), (4.00, 75), (4.10, 90), (4.20, 100))


# ============================================================================
# Screen
# ============================================================================

class Canvas(st77xx.ST77xx):
    """A picture in memory, with the same drawing functions as the screen.
    Nothing is visible until flush(), so a moving picture does not flicker.

    Everything the display library draws ends in fill_rect(), pixel() or
    blit(). Those three draw into memory here; the rest is inherited."""

    def __init__(self, tft, memory=None):
        self._tft = tft
        self.width = tft.width
        self.height = tft.height
        # 2 bytes for every pixel: 43 KB
        self._memory = memory or bytearray(self.width * self.height * 2)
        self._view = memoryview(self._memory)
        self._fb = framebuf.FrameBuffer(self._memory, self.width, self.height,
                                        framebuf.RGB565)

    @staticmethod
    def _swap(color):
        # The screen wants the two bytes of a colour the other way round
        return (color & 0xFF) << 8 | color >> 8

    def fill_rect(self, x, y, w, h, color):
        if w > 0 and h > 0:
            self._fb.fill_rect(x, y, w, h, self._swap(color))

    def pixel(self, x, y, color):
        self._fb.pixel(x, y, self._swap(color))

    def blit(self, buf, x, y, w, h):
        self._fb.blit(framebuf.FrameBuffer(buf, w, h, framebuf.RGB565), x, y)

    # These two are only here because they are much faster than the inherited ones
    def line(self, x0, y0, x1, y1, color):
        self._fb.line(x0, y0, x1, y1, self._swap(color))

    def text(self, s, x, y, color, bg=BLACK, scale=1):
        if scale == 1:
            self.fill_rect(x, y, 8 * len(s), 8, bg)
            self._fb.text(s, x, y, self._swap(color))
        else:
            super().text(s, x, y, color, bg, scale)

    def flush(self):
        """Show the picture. Takes about 45 ms. It goes out in strips of about
        4 ms, so that the speaker can be fed in between."""
        row = self.width * 2
        rows = 4092 // row
        for y in range(0, self.height, rows):
            h = min(rows, self.height - y)
            self._tft.blit(self._view[y * row:(y + h) * row], 0, y, self.width, h)


# ============================================================================
# Speaker
# ============================================================================
#
# How a sound gets out:
#
#   tone(), play_wav()  ->  _queue  ->  _pump()  ->  I2S buffers  ->  speaker
#
# _pump() prepares the next 48 ms of sound and gives it to I2S.write(), which
# returns at once. When the sound has been copied into the I2S buffers,
# MicroPython calls _pump() again, between two steps of your program. The I2S
# buffers hold about 125 ms, so a screen update or a garbage collection may
# keep _pump() waiting for about 100 ms before you hear a gap.
#
# The buffers are a ring that always turns, with silence in it when there is
# nothing to play. Two things follow from that:
#   - The first sound after the speaker starts is heard one whole round, 125 ms,
#     later. After that a new sound is heard within 16 ms. So longer buffers
#     are safer, but slower to start. To change them: _BUFFER_MS.
#   - When the ring has run empty, the next sound must start in a fresh buffer.
#
# Rules that the ESP32 version of machine.I2S makes necessary:
#   - Never start a write() while another one is under way: it can be dropped
#     without an error. _busy is True from a write() until its _pump().
#   - The memory given to write() must stay alive and unchanged until then.
#   - Do not deinit() I2S during a write(). stop() leaves that to _pump().
#   - The call to _pump() can get lost (a full scheduler, Ctrl-C). _check()
#     notices and starts again.

_DEFAULT_RATE = const(16000)
_BLOCK = const(256)          # samples in one I2S buffer, fixed by MicroPython
_BUFFER_MS = const(125)
_MAX_CHUNK = const(4096)     # samples in one write(), at most
_MAX_WAITING = const(32)     # sounds in the queue

_sine_table = None


@micropython.viper
def _silence(out, at: int, count: int):
    o = ptr16(out)
    end = at + count
    while at < end:
        o[at] = 0
        at += 1


# Part of a sine wave. state: samples done, samples in all, samples of fade,
# step, angle (a full circle is 1 << 24). Returns how many samples it made.
@micropython.viper
def _sine(out, at: int, room: int, state, table, volume: int) -> int:
    o = ptr16(out)
    t = ptr16(table)
    s = ptr32(state)
    done = int(s[0])
    total = int(s[1])
    fade = int(s[2])
    step = int(s[3])
    angle = int(s[4])
    count = total - done
    if count > room:
        count = room
    end = at + count
    while at < end:
        v = int(t[angle >> 14])
        if v > 32767:                 # ptr16 reads without a sign
            v -= 65536
        v = (v * volume) >> 15
        left = total - done
        if done < fade:
            v = (v * done) // fade
        elif left < fade:
            v = (v * left) // fade
        o[at] = v
        angle = (angle + step) & 0xFFFFFF
        done += 1
        at += 1
    s[0] = done
    s[4] = angle
    return count


# Copy samples, with the volume. Stereo becomes mono: there is one speaker.
@micropython.viper
def _copy(out, at: int, samples, start: int, count: int, channels: int, volume: int):
    o = ptr16(out)
    r = ptr16(samples)
    end = at + count
    while at < end:
        v = int(r[start])
        if v > 32767:
            v -= 65536
        start += 1
        if channels == 2:
            b = int(r[start])
            if b > 32767:
                b -= 65536
            start += 1
            v = (v + b) >> 1
        o[at] = (v * volume) >> 15
        at += 1


def _read_wav_header(f):
    """(sample rate, channels, bytes of sound). Leaves f at the first sample."""
    h = f.read(12)
    if len(h) < 12 or h[:4] != b"RIFF" or h[8:] != b"WAVE":
        raise ValueError("not a WAV file")
    rate = channels = 0
    while True:
        h = f.read(8)
        if len(h) < 8:
            raise ValueError("no sound in the WAV")
        size = int.from_bytes(h[4:], "little")
        if h[:4] == b"data":
            if not rate:
                raise ValueError("the WAV has no format")
            if not size:
                raise ValueError("the WAV is empty")
            return rate, channels, size
        skip = size + (size & 1)
        if h[:4] == b"fmt " and size >= 16:
            h = f.read(16)
            if len(h) < 16:
                raise ValueError("no sound in the WAV")
            kind, channels, rate, _, _, bits = struct.unpack("<HHIIHH", h)
            if kind not in (1, 0xFFFE) or bits != 16:
                raise ValueError("the WAV must be 16-bit PCM")
            if channels not in (1, 2):
                raise ValueError("the WAV must be mono or stereo")
            if not 8000 <= rate <= 48000:
                raise ValueError("the WAV must be 8000 - 48000 Hz")
            skip -= 16
        f.seek(skip, 1)


# The three kinds of sound. fill() puts up to `room` samples into `out` and
# returns how many; 0 means the sound is over.

class _Tone:
    rate = 0                              # any sample rate will do

    def __init__(self, hz, ms):
        self._hz = hz
        self._ms = ms
        self._state = None

    def fill(self, out, at, room, rate, volume):
        if self._state is None:
            total = rate * self._ms // 1000
            fade = min(rate * 5 // 1000, total // 2)
            step = int(self._hz * (1 << 24) / rate) & 0xFFFFFF
            self._state = array("i", (0, total, fade, step, 0))
        return _sine(out, at, room, self._state, _sine_table, volume)

    def close(self):
        pass


class _Wav:
    def __init__(self, path, scratch):
        self._file = open(path, "rb")
        try:
            self.rate, self._channels, self._left = _read_wav_header(self._file)
        except ValueError as e:
            self._file.close()
            raise ValueError("{}: {}".format(path, e))
        self._scratch = scratch

    def fill(self, out, at, room, rate, volume):
        frame = 2 * self._channels
        got = self._file.readinto(self._scratch, min(room * frame, self._left))
        if not got:
            return 0
        self._left -= got
        count = got // frame
        _copy(out, at, self._scratch, 0, count, self._channels, volume)
        return count

    def close(self):
        self._file.close()


class _Samples:
    def __init__(self, samples, rate):
        self._samples = samples
        # An array counts in samples, a bytearray in bytes
        self._count = len(samples) if isinstance(samples, array) else len(samples) // 2
        self._at = 0
        self.rate = rate
        self.done = False

    def fill(self, out, at, room, rate, volume):
        count = min(room, self._count - self._at)
        _copy(out, at, self._samples, self._at, count, 1, volume)
        self._at += count
        return count

    def close(self):
        self.done = True


class Speaker:
    """The speaker. tone() and play_wav() do not wait: they put the sound in a
    queue and return, so a few tone() calls in a row make a melody while your
    program goes on."""

    def __init__(self):
        self._level = 30
        self._i2s = None                  # started by the first sound
        self._rate = 0
        self._out = None                  # what write() reads from
        self._scratch = None              # what a WAV is read into
        self._queue = []
        self._sound = None                # the one that is playing
        self._busy = False                # a write() is under way
        self._cut = False                 # stop() wants silence
        self._end = None                  # when the I2S buffers run empty
        self._rest = 0                    # ...and the part of a millisecond
        self._at = 0                      # samples in the last, half-full buffer
        self._quiet = None                # when the old sample rate is finished
        self._chunk = 0
        self._ring_ms = 0                 # how much the I2S buffers hold
        self._block_ms = 0                # and one of them

    # ---- what you use ----

    def volume(self, percent=None):
        """0 (silent) to 100. Without a number: the volume now."""
        if percent is None:
            return self._level
        self._level = max(0, min(100, int(percent)))

    def tone(self, freq, ms):
        """Add a note to the queue. A frequency of 0 is a silence. False if
        the queue is full (32 sounds)."""
        if ms <= 0:
            return True
        return self._add(_Tone(max(0, freq), min(int(ms), 3600000)))

    def play_wav(self, path):
        """Add a WAV file to the queue: 16-bit PCM, mono or stereo, 8000 -
        48000 Hz. ValueError if it is another kind of file."""
        if len(self._queue) >= _MAX_WAITING:
            return False
        if self._scratch is None:
            self._scratch = bytearray(_MAX_CHUNK * 4)
        return self._add(_Wav(path, self._scratch))

    def write(self, samples, rate=_DEFAULT_RATE):
        """Play your own samples: 16-bit mono, an array("h", ...) or a
        bytearray. Waits until they are on their way to the speaker, so you can
        make the next ones and call write() again without a gap."""
        if not 8000 <= rate <= 48000:
            raise ValueError("the sample rate must be 8000 - 48000 Hz")
        sound = _Samples(samples, rate)
        while not self._add(sound):
            time.sleep_ms(5)
        while not sound.done:
            time.sleep_ms(1)
            self._check()

    def playing(self):
        """True while there is still something to hear."""
        self._check()
        if self._queue or self._sound is not None:
            return True
        return not self._cut and self._left() > 0

    def wait(self):
        """Wait until it is quiet."""
        while self.playing():
            time.sleep_ms(5)

    def stop(self):
        """Silence, and empty the queue. The sound ends within 0.1 second."""
        waiting = self._queue
        self._queue = []                  # first, so that _pump() finds nothing new
        sound = self._sound
        self._sound = None
        if sound is not None:
            sound.close()
        for s in waiting:
            s.close()
        if self._busy:
            self._cut = True
        elif self._i2s is not None:
            self._close()

    def end(self):
        """Stop, and give the pins back. The next sound starts it again."""
        self.stop()
        while self._busy:
            time.sleep_ms(2)
            self._check()

    # ---- how it works ----

    def _add(self, sound):
        global _sine_table
        if len(self._queue) >= _MAX_WAITING:
            return False
        if self._out is None:
            self._out = array("h", bytearray(_MAX_CHUNK * 2))
            _sine_table = array("h", (int(32767 * math.sin(math.pi * i / 512))
                                      for i in range(1024)))
        self._check()
        self._queue.append(sound)
        if not self._busy:
            self._pump()
        return True

    def _open(self, rate):
        blocks = max(4, rate * _BUFFER_MS // (_BLOCK * 1000) + 1)
        self._close()
        self._i2s = I2S(1, sck=Pin(PIN_BCLK), ws=Pin(PIN_LRCLK), sd=Pin(PIN_DIN),
                        mode=I2S.TX, bits=16, format=I2S.MONO, rate=rate,
                        ibuf=blocks * _BLOCK * 2)
        self._i2s.irq(self._pump)
        self._rate = rate
        self._chunk = min(_MAX_CHUNK, blocks * 96)        # 3/8 of the ring
        self._ring_ms = blocks * _BLOCK * 1000 // rate
        self._block_ms = _BLOCK * 1000 // rate + 1
        # The ring starts full of silence, and that plays first
        self._end = time.ticks_add(time.ticks_ms(), self._ring_ms)

    def _close(self):
        if self._i2s is not None:
            self._i2s.deinit()
        self._i2s = None
        self._rate = 0
        self._at = 0
        self._rest = 0
        self._end = None
        self._quiet = None

    def _left(self):
        """Milliseconds of sound that are still in the I2S buffers."""
        end = self._end                   # once: _pump() may run in between
        if end is None:
            return 0
        # A sound can start up to one buffer later than we count
        left = (time.ticks_diff(end, time.ticks_ms())
                + self._block_ms + 5)
        if left <= 0 and not self._busy:
            self._end = None              # ticks cannot be compared for ever
        return max(0, left)

    def _check(self):
        """Start _pump() again if its call got lost."""
        if self._busy and self._late():
            time.sleep_ms(20)             # it may only be waiting for its turn
            if self._busy and self._late():
                self._pump()
        elif not self._busy:
            self._left()

    def _late(self):
        # The last write() is certainly finished when its sound has been heard
        end = self._end
        return end is None or time.ticks_diff(time.ticks_ms(), end) > 300

    def _pump(self, i2s=None):
        # MicroPython calls this when the last write() is finished; _add()
        # calls it when nothing is going on.
        if self._cut:
            self._cut = False
            self._close()

        now = time.ticks_ms()
        if i2s is not None and self._end is not None:
            # There cannot be more left than the buffers hold
            most = time.ticks_add(now, self._ring_ms)
            if time.ticks_diff(self._end, most) > 0:
                self._end = most
        empty = self._end is None or time.ticks_diff(now, self._end) >= 0

        out = self._out
        n = 0
        while True:
            sound = self._sound
            if sound is None:
                if not self._queue:
                    break
                sound = self._sound = self._queue.pop(0)

            rate = sound.rate or self._rate or _DEFAULT_RATE
            if rate != self._rate:
                if n:
                    break                 # send what we have, then change
                if self._rate and self._still_old(now):
                    # Silence pushes the last of the old sound out
                    _silence(out, 0, _BLOCK)
                    n = _BLOCK
                    break
                try:
                    self._open(rate)
                except Exception as e:
                    print("JogDeck: the speaker did not start:", e)
                    self._close()
                    self._busy = False
                    self.stop()
                    return
                empty = False

            if empty and not n and self._at:
                # The buffers ran empty in the middle of one. Fill that one up,
                # or the start of this sound would be heard a whole round later.
                n = _BLOCK - self._at
                _silence(out, 0, n)

            if n >= self._chunk:
                break
            try:
                count = sound.fill(out, n, self._chunk - n, rate,
                                   self._level * 32767 // 100)
            except Exception as e:
                print("JogDeck: this sound cannot go on:", e)
                count = 0
            if count:
                n += count
            else:
                self._sound = None
                sound.close()

        if not n:
            self._busy = False
            return

        # Work out when all of this will have been heard
        if empty:
            self._end = now
            self._rest = 0
        self._rest += n * 1000
        self._end = time.ticks_add(self._end, self._rest // self._rate)
        self._rest %= self._rate
        self._at = (self._at + n) % _BLOCK
        self._busy = True
        self._i2s.write(out, n * 2)       # last: the next _pump() may follow at once

    def _still_old(self, now):
        if self._quiet is None:
            if self._end is None:
                return False
            self._quiet = time.ticks_add(self._end, self._block_ms + 5)
        return time.ticks_diff(self._quiet, now) > 0


# ============================================================================
# JogDeck
# ============================================================================

_SLEPT = b"JogDeck"          # marks our few bytes at the end of the RTC memory


def _keep_locked(on):
    """Keep the locked pins locked during deep sleep. GPIO22 and up need this.
    esp32.gpio_deep_sleep_hold() does it, but v1.29 does not have it on the
    ESP32-S3, so we set the same two bits of RTC_CNTL_DIG_ISO_REG ourselves."""
    if hasattr(esp32, "gpio_deep_sleep_hold"):
        esp32.gpio_deep_sleep_hold(on)
    elif on:
        machine.mem32[0x60008094] = machine.mem32[0x60008094] & ~(1 << 14) | (1 << 11)
    else:
        machine.mem32[0x60008094] = machine.mem32[0x60008094] & ~(1 << 11)


def _hold(pin, level):
    """Set a pin and lock it, so that it stays like that during deep sleep."""
    Pin(pin, Pin.OUT, None, value=level, hold=True)


class JogDeck:
    def __init__(self):
        pins = dict(lb_panels.WIRING["esp32s3"])
        pins["cs"] = PIN_CS
        pins["dc"] = PIN_DC
        pins["rst"] = PIN_RST
        pins["mosi"] = PIN_MOSI
        pins["sclk"] = PIN_SCLK
        pins["backlight"] = PIN_BL
        self.display = LBDisplay(lb_panels.NARROW_225, wiring=pins, board="esp32s3")
        self.speaker = Speaker()

        self._canvas = None
        self._brightness = 100
        self._woke_by = None
        self._slept = 0

        self._last_touch = time.ticks_ms()
        self._candidate = None            # the contact in use, None = none
        self._pressed = None
        self._candidate_at = 0
        self._pressed_at = 0
        self._next_repeat = 0
        self._held = False
        self._ignore = True               # until the wheel is let go once
        self._held_now = {UP: False, DOWN: False, CENTER: False}
        self._held_at = {UP: 0, DOWN: 0, CENTER: 0}

    def begin(self, rotation=1):
        """Start everything. rotation: 1, or 3 if you hold the board the other
        way round."""
        if self.display.tft is None:
            self._unlock()
        self._up = Pin(PIN_UP, Pin.IN)            # the board has the pull-downs
        self._down = Pin(PIN_DOWN, Pin.IN)
        self._center = Pin(PIN_CENTER, Pin.IN)
        self._charging = Pin(PIN_CHARGING, Pin.IN, Pin.PULL_UP)
        self._battery = ADC(Pin(PIN_BATTERY), atten=ADC.ATTN_11DB)
        self._led = NeoPixel(Pin(PIN_RGB, Pin.OUT), 1)
        self.rgb(0, 0, 0)                 # it remembers its colour through a reset

        if self.display.tft is None:
            self.display.begin()
            self.brightness(self._brightness)
        self.display.set_rotation(rotation)
        self._last_touch = time.ticks_ms()

    # ---- Screen ----

    def canvas(self):
        """A picture in memory: draw on it, then flush() shows it all at once.
        Call canvas() again if you change between landscape and portrait."""
        tft = self.display.tft
        c = self._canvas
        if c is None:
            c = self._canvas = Canvas(tft)
        elif c.width != tft.width:
            c = self._canvas = Canvas(tft, c._memory)
        return c

    # ---- Wheel ----

    def jog(self):
        """What happened since the last call: UP, DOWN, CENTER, HOLD or None.
        Never waits, so call it often."""
        self.speaker._check()
        now = time.ticks_ms()
        contact = self._contact()
        if contact is not None:
            self._last_touch = now

        # The press that woke us is not a command: wait for it to end
        if self._ignore:
            if contact is not None:
                return None
            self._ignore = False

        if contact != self._candidate:
            self._candidate = contact
            self._candidate_at = now

        if (self._candidate != self._pressed
                and time.ticks_diff(now, self._candidate_at) >= _DEBOUNCE):
            tapped = self._pressed == CENTER and not self._held
            self._pressed = self._candidate
            self._pressed_at = now
            self._next_repeat = time.ticks_add(now, _FIRST_REPEAT)
            self._held = False
            if self._pressed == UP or self._pressed == DOWN:
                return self._pressed
            return CENTER if tapped else None

        if self._pressed == CENTER:
            if not self._held and time.ticks_diff(now, self._pressed_at) >= _HOLD:
                self._held = True
                return HOLD
        elif (self._pressed is not None
                and time.ticks_diff(now, self._next_repeat) >= 0):
            self._next_repeat = time.ticks_add(now, _REPEAT)
            return self._pressed
        return None

    def held(self, where):
        """True while the wheel is held at UP, DOWN or CENTER (HOLD means
        CENTER). Debounced: a change counts at once, the 20 ms after it are
        ignored. Does not use up the events of jog()."""
        if where == HOLD:
            where = CENTER
        pin = {UP: self._up, DOWN: self._down, CENTER: self._center}.get(where)
        if pin is None:
            return False
        now = time.ticks_ms()
        on = bool(pin())
        if on:
            self._last_touch = now
        if (on != self._held_now[where]
                and time.ticks_diff(now, self._held_at[where]) >= _DEBOUNCE):
            self._held_now[where] = on
            self._held_at[where] = now
        return self._held_now[where]

    def idle(self):
        """Milliseconds since the wheel was last touched."""
        now = time.ticks_ms()
        if self._contact() is not None:
            self._last_touch = now
        ms = time.ticks_diff(now, self._last_touch)
        if not 0 <= ms < 432000000:
            # ticks_ms() can only compare times a few days apart: stay at 5 days
            ms = 432000000
            self._last_touch = time.ticks_add(now, -ms)
        return ms

    def stay_awake(self):
        """Let idle() count from zero again, for example while music plays."""
        self._last_touch = time.ticks_ms()

    def _contact(self):
        if self._up():
            return UP
        if self._down():
            return DOWN
        if self._center():
            return CENTER
        return None

    # ---- Lights ----

    def brightness(self, percent=None):
        """The light of the screen, 0 (off) to 100. Without a number: the
        brightness now."""
        if percent is None:
            return self._brightness
        self._brightness = max(0, min(100, int(percent)))
        self.display.backlight((self._brightness * 255 + 50) // 100)

    def rgb(self, r, g, b):
        """The RGB light on the ESP32-S3 board, 0 - 255 each. (0, 0, 0) is off."""
        self._led[0] = (r, g, b)
        self._led.write()

    # ---- Battery ----

    def battery_volts(self):
        """The battery voltage. With USB in and no battery, this shows the
        charger and not a battery."""
        uv = 0
        for _ in range(16):
            uv += self._battery.read_uv()
        return uv / 16 * 2 / 1000000

    def battery_percent(self):
        """A rough guess, 0 - 100, from the voltage."""
        return _percent(self.battery_volts())

    def charging(self):
        return self._charging() == 0

    # ---- Sleep ----

    def sleep(self, wake_after_s=0):
        """Switch off what can be switched off, and stop. Pressing the wheel in
        or pushing it UP wakes it (DOWN cannot), and so does the time, if you
        give one. The program then starts again from main.py."""
        self.speaker.end()

        # The screen's light is on when its pin is LOW, so off is HIGH
        self.display.backlight(0)
        _hold(PIN_BL, 1)

        # A reset puts the screen's chip to sleep, until begin() wakes it
        Pin(PIN_RST, Pin.OUT, value=0)
        time.sleep_ms(10)
        _hold(PIN_RST, 1)
        _hold(PIN_CS, 1)
        if self.display.spi is not None:
            self.display.spi.deinit()
        for pin in (PIN_DC, PIN_MOSI, PIN_SCLK, PIN_BCLK, PIN_LRCLK, PIN_DIN):
            _hold(pin, 0)

        self.rgb(0, 0, 0)
        time.sleep_ms(1)
        _hold(PIN_RGB, 0)

        # The board drives these two, so just disconnect them: mode 0 is
        # neither input nor output
        Pin(PIN_BATTERY, 0, None, hold=True)
        Pin(PIN_CHARGING, 0, None, hold=True)

        # Wait until the wheel is let go, or it would wake us straight away
        while self._up() or self._center():
            time.sleep_ms(10)
        time.sleep_ms(50)

        # Remember when, behind whatever your program keeps in the RTC memory
        rtc = machine.RTC()
        try:
            rtc.memory(rtc.memory() + _SLEPT + struct.pack("<I", time.time()))
        except ValueError:
            pass                          # no room left: slept_seconds() will be 0

        _keep_locked(True)
        esp32.wake_on_ext1(pins=(self._up, self._center), level=esp32.WAKEUP_ANY_HIGH)
        if wake_after_s > 0:
            # 24 days is the longest that fits
            machine.deepsleep(min(int(wake_after_s * 1000), 0x7FFFFFFF))
        else:
            machine.deepsleep()

    def woke_by(self):
        """What ended the last sleep: UP, CENTER, "timer", or None if JogDeck
        did not sleep (power on, reset, or started again from the computer)."""
        return self._woke_by

    def slept_seconds(self):
        """How long the last sleep was. The clock in deep sleep is a few percent
        off."""
        return self._slept

    def _unlock(self):
        _keep_locked(False)
        Pin(PIN_BL, Pin.OUT, value=1, hold=False)     # dark until there is a picture
        for pin in (PIN_RST, PIN_CS, PIN_DC, PIN_MOSI, PIN_SCLK, PIN_BCLK,
                    PIN_LRCLK, PIN_DIN, PIN_RGB, PIN_BATTERY, PIN_CHARGING):
            Pin(pin).init(hold=False)

        # Take our bytes out of the RTC memory again
        rtc = machine.RTC()
        kept = rtc.memory()
        slept_at = None
        if kept[-11:-4] == _SLEPT:
            slept_at = struct.unpack("<I", kept[-4:])[0]
            rtc.memory(kept[:-11])

        if machine.reset_cause() != machine.DEEPSLEEP_RESET:
            return
        reason = machine.wake_reason()
        if reason == machine.TIMER_WAKE:
            self._woke_by = "timer"
        elif reason == machine.EXT1_WAKE:
            if hasattr(machine, "wake_pins"):
                up = PIN_UP in machine.wake_pins()
            else:
                # Before v1.29 MicroPython could not say which one it was. Look
                # whether UP is still pushed; if not, this is only a guess.
                up = Pin(PIN_UP, Pin.IN)() == 1
            self._woke_by = UP if up else CENTER
        if slept_at is not None:
            self._slept = max(0, time.time() - slept_at)


def _percent(volts):
    v0, p0 = _BATTERY[0]
    if volts <= v0:
        return 0
    for v1, p1 in _BATTERY[1:]:
        if volts <= v1:
            return int(p0 + (volts - v0) / (v1 - v0) * (p1 - p0))
        v0, p0 = v1, p1
    return 100
