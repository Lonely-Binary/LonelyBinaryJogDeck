# 04_speaker - pick a note with the wheel, press to play them all
#
# You need a small speaker in the SPEAKER connector.
#   UP / DOWN   choose a note and hear it
#   press in    play the whole scale, or stop it
#
# tone() does not wait: the sound plays while the program goes on. That is why
# the bars can move along with the scale.

import time
from jogdeck import JogDeck, UP, DOWN, CENTER, BLACK, WHITE, ORANGE, DARKGRAY

deck = JogDeck()
deck.begin()
deck.speaker.volume(30)      # 0 - 100
canvas = deck.canvas()

NAMES = ("C4", "D4", "E4", "F4", "G4", "A4", "B4", "C5")
FREQS = (262, 294, 330, 349, 392, 440, 494, 523)
NOTE_MS = 250

note = 0
scale_started = None         # when the scale began, None = it is not playing


# Eight bars, one for each note; the chosen one is lit
def show():
    canvas.fill(BLACK)
    canvas.text(NAMES[note], 10, 10, WHITE, scale=3)
    canvas.text("{} Hz".format(FREQS[note]), 10, 52, WHITE)
    for i in range(8):
        h = 20 + i * 6
        canvas.fill_rect(88 + i * 24, 70 - h, 18, h, ORANGE if i == note else DARKGRAY)
    canvas.flush()


show()
while True:
    event = deck.jog()

    if event in (UP, DOWN):
        deck.speaker.stop()
        scale_started = None
        note = max(0, min(7, note + (1 if event == UP else -1)))
        deck.speaker.tone(FREQS[note], 150)
        show()

    if event == CENTER:
        if deck.speaker.playing():
            deck.speaker.stop()
            scale_started = None
        else:
            # This puts all the notes in the queue and carries on at once
            for freq in FREQS:
                deck.speaker.tone(freq, NOTE_MS)
            scale_started = time.ticks_ms()

    # Move the lit bar along with the scale
    if scale_started is not None:
        i = time.ticks_diff(time.ticks_ms(), scale_started) // NOTE_MS
        if i > 7:
            scale_started = None
        elif i != note:
            note = i
            show()
    time.sleep_ms(1)
