# 06_rgb - change the colour of the RGB light on the ESP32-S3 board
#
# UP and DOWN go round the colours. Press the wheel in to turn the light off
# and on. The light is on the back, on the ESP32-S3 board itself.

import time
from jogdeck import JogDeck, UP, DOWN, CENTER, BLACK, WHITE, GRAY, color565

BRIGHTNESS = 40              # 0 - 255. It is a bright little light.

deck = JogDeck()
deck.begin()
canvas = deck.canvas()

hue = 180                    # 0 - 359, once round the colour circle
light_on = True


# A pure colour from its place on the colour circle
def hue_to_rgb(h):
    up = (h % 60) * 255 // 60
    down = 255 - up
    return ((255, up, 0), (down, 255, 0), (0, 255, up),
            (0, down, 255), (up, 0, 255), (255, 0, down))[h // 60]


def show():
    r, g, b = hue_to_rgb(hue)
    if light_on:
        deck.rgb(r * BRIGHTNESS // 255, g * BRIGHTNESS // 255, b * BRIGHTNESS // 255)
    else:
        deck.rgb(0, 0, 0)

    canvas.fill(BLACK)

    # The whole colour circle as a strip, with a marker at our place
    for x in range(260):
        canvas.vline(12 + x, 50, 14, color565(*hue_to_rgb(x * 359 // 259)))
    canvas.fill_rect(10 + hue * 259 // 359, 46, 5, 22, WHITE)

    if light_on:
        canvas.fill_rect(12, 8, 60, 30, color565(r, g, b))
        text = "R {}  G {}  B {}".format(r, g, b)
    else:
        canvas.rect(12, 8, 60, 30, GRAY)
        text = "off"
    canvas.text(text, 84, 19, WHITE)
    canvas.flush()


show()
while True:
    event = deck.jog()
    if event in (UP, DOWN, CENTER):
        if event == UP:
            hue = (hue + 10) % 360
        if event == DOWN:
            hue = (hue + 350) % 360
        if event == CENTER:
            light_on = not light_on
        show()
    time.sleep_ms(1)
