# 07_sleep - switch JogDeck "off" and wake it with the wheel
#
# JogDeck has no power switch, so on battery your program has to put it to
# sleep. This one sleeps when you hold the wheel in, or after 30 seconds
# without a touch. Press the wheel in, or push it UP, to wake it.
#
# Save this file on the board as main.py. Waking up starts MicroPython again,
# and MicroPython then runs main.py. Started from the computer it goes to sleep
# as well, but nothing runs when it wakes.

import time
import machine
from jogdeck import JogDeck, HOLD, BLACK, WHITE, CYAN, GREEN, GRAY

SLEEP_AFTER_S = 30

deck = JogDeck()
deck.begin()
canvas = deck.canvas()

# Variables are lost in deep sleep. The RTC memory keeps a few bytes for you.
# Read it after begin().
rtc = machine.RTC()
kept = rtc.memory()
sleeps = kept[0] if len(kept) == 1 else 0

if deck.woke_by() is None:
    story = "Fresh start"
else:
    story = "{} woke me after {} s".format(deck.woke_by(), deck.slept_seconds())
print(story)


def go_to_sleep():
    rtc.memory(bytes([(sleeps + 1) % 256]))
    print("Going to sleep")
    deck.sleep()             # the program stops here


def show(seconds_left):
    canvas.fill(BLACK)
    canvas.text(story, 8, 10, WHITE)
    canvas.text("Sleeping in {} s".format(seconds_left), 8, 34, CYAN)
    canvas.text("or hold the wheel in", 8, 56, GRAY)
    canvas.text("{:.2f} V".format(deck.battery_volts()), 212, 34, GREEN)
    canvas.text("Slept {}".format(sleeps), 212, 56, GRAY)
    canvas.flush()


shown = None
while True:
    if deck.jog() == HOLD:
        go_to_sleep()

    left = SLEEP_AFTER_S - deck.idle() // 1000
    if left <= 0:
        go_to_sleep()
    if left != shown:
        shown = left
        show(left)
    time.sleep_ms(5)
