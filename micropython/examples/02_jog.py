# 02_jog - shows what the wheel does, and counts it
#
#   UP / DOWN   push the wheel; keep pushing and it repeats
#   CENTER      press the wheel in and let go
#   HOLD        press it in and keep it there for a moment

import time
from jogdeck import JogDeck, UP, DOWN, CENTER, HOLD, BLACK, WHITE, CYAN, GRAY

deck = JogDeck()
deck.begin()
canvas = deck.canvas()

NAMES = (UP, CENTER, HOLD, DOWN)
count = {UP: 0, CENTER: 0, HOLD: 0, DOWN: 0}


def centered(text, x, width, y, color, back):
    canvas.text(text, x + (width - 8 * len(text)) // 2, y, color, bg=back)


# One box for each event; the last one is filled
def draw(last):
    canvas.fill(BLACK)
    for i, name in enumerate(NAMES):
        x = 5 + i * 69
        if name == last:
            canvas.fill_rect(x, 8, 66, 60, CYAN)
            color, back = BLACK, CYAN
        else:
            canvas.rect(x, 8, 66, 60, GRAY)
            color, back = WHITE, BLACK
        centered(name, x, 66, 20, color, back)
        centered(str(count[name]), x, 66, 44, color, back)
    canvas.flush()


draw(None)
while True:
    event = deck.jog()
    if event:
        count[event] += 1
        print(event)
        draw(event)
    time.sleep_ms(1)
