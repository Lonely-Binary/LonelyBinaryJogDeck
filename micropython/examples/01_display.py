# 01_display - colours, a border and text on the 2.25 inch screen
#
# Shows red, green, blue and white, then a test picture. Press the wheel in
# to turn the picture upside down, for holding the board the other way round.

import time
from jogdeck import JogDeck, CENTER, BLACK, WHITE, RED, GREEN, BLUE

deck = JogDeck()
deck.begin()
canvas = deck.canvas()       # draw here, then flush() shows the finished picture
rotation = 1                 # 1 and 3 are the two landscape ways round


def draw_test_picture():
    w = canvas.width
    h = canvas.height
    canvas.fill(BLACK)

    # One pixel wide, right on the edge: all four sides must be visible
    canvas.rect(0, 0, w, h, WHITE)

    canvas.text("JogDeck", 10, 12, WHITE, scale=2)
    canvas.text("{} x {}  rotation {}".format(w, h, rotation), 10, 48, WHITE)

    canvas.fill_rect(w - 80, 10, 20, h - 20, RED)
    canvas.fill_rect(w - 55, 10, 20, h - 20, GREEN)
    canvas.fill_rect(w - 30, 10, 20, h - 20, BLUE)
    canvas.flush()


for color in (RED, GREEN, BLUE, WHITE):
    canvas.fill(color)
    canvas.flush()
    time.sleep_ms(700)
draw_test_picture()

while True:
    if deck.jog() == CENTER:
        rotation = 3 if rotation == 1 else 1
        deck.display.set_rotation(rotation)
        draw_test_picture()
    time.sleep_ms(5)
