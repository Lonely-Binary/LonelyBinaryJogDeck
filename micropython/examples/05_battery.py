# 05_battery - battery voltage, level and charging state on the screen
#
# With USB plugged in and no battery, the voltage you see is the charger's
# output, not a battery, and the charging state can flicker.

import time
from jogdeck import JogDeck, BLACK, WHITE, RED, GREEN, YELLOW, ORANGE

deck = JogDeck()
deck.begin()
canvas = deck.canvas()


def show(volts, percent, charging):
    color = GREEN if percent > 50 else ORANGE if percent > 20 else RED
    canvas.fill(BLACK)

    # The battery: an outline, the tip, and the level inside
    canvas.rect(12, 14, 96, 48, WHITE)
    canvas.fill_rect(110, 28, 6, 20, WHITE)
    canvas.fill_rect(16, 18, 88 * percent // 100, 40, color)

    canvas.text("{:.2f} V".format(volts), 134, 14, WHITE, scale=2)
    canvas.text("about {}%".format(percent), 134, 48, WHITE)
    if charging:
        canvas.text("charging", 216, 48, YELLOW)
    canvas.flush()


while True:
    volts = deck.battery_volts()
    percent = deck.battery_percent()
    charging = deck.charging()
    show(volts, percent, charging)
    print("Battery {:.2f} V  about {}%  {}".format(
        volts, percent, "charging" if charging else "not charging"))
    time.sleep(1)
