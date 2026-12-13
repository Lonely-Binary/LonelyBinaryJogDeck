# 03_brightness - set the brightness of the screen with the wheel
#
# UP and DOWN change the brightness. Press the wheel in to turn the light off
# and on again.

import time
from jogdeck import JogDeck, UP, DOWN, CENTER, BLACK, WHITE, YELLOW, GRAY

deck = JogDeck()
deck.begin()
canvas = deck.canvas()

percent = 80
light_on = True


def show():
    deck.brightness(percent if light_on else 0)

    text = "{}%".format(percent)
    canvas.fill(BLACK)
    canvas.text("Brightness", 12, 18, WHITE)
    canvas.text(text, canvas.width - 12 - 16 * len(text), 14, WHITE, scale=2)

    w = canvas.width - 24
    canvas.rect(12, 46, w, 18, GRAY)
    canvas.fill_rect(15, 49, (w - 6) * percent // 100, 12, YELLOW)
    canvas.flush()


show()
while True:
    event = deck.jog()
    if event in (UP, DOWN, CENTER):
        if event == UP:
            percent = min(percent + 5, 100)
        if event == DOWN:
            percent = max(percent - 5, 5)
        light_on = not light_on if event == CENTER else True
        show()
    time.sleep_ms(1)
