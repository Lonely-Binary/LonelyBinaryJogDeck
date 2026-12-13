// 02_Sounds - a melody plays in the background while the screen keeps moving
// Board: ESP32S3 Dev Module, Flash Size 16MB, PSRAM: OPI PSRAM
// Library: Lonely Binary JogDeck
//
// You need a small speaker in the SPEAKER connector.
//   UP / DOWN   volume
//   press in    play the melody, or stop it

#include <LonelyBinaryJogDeck.h>

struct Note { int hz, ms; };
const Note melody[] = {                   // 0 Hz is a silence
    {523, 150}, {659, 150}, {784, 150}, {1047, 300}, {0, 100},
    {784, 150}, {1047, 450}, {0, 100},
    {698, 150}, {880, 150}, {1047, 150}, {1397, 300}, {0, 100},
    {1319, 150}, {1047, 450},
};

int ballX = 20, stepX = 3;

void setup() {
    Serial.begin(115200);
    JogDeck.begin();
}

void loop() {
    JogEvent e = JogDeck.jog();
    int volume = JogDeck.speaker.volume();
    if (e == JOG_UP)   JogDeck.speaker.volume(min(volume + 5, 100));
    if (e == JOG_DOWN) JogDeck.speaker.volume(max(volume - 5, 0));
    if (e == JOG_CENTER) {
        if (JogDeck.speaker.playing()) {
            JogDeck.speaker.stop();
        } else {
            // This puts all the notes in the queue and carries on at once
            for (const Note &n : melody) JogDeck.speaker.tone(n.hz, n.ms);
        }
    }

    ballX += stepX;
    if (ballX < 12 || ballX > 272) stepX = -stepX;

    char text[24];
    snprintf(text, sizeof(text), "volume %d", JogDeck.speaker.volume());
    JogDeck.display.fillScreen(LB_BLACK);
    JogDeck.display.setTextColor(LB_WHITE);
    JogDeck.display.drawString(text, 10, 6);
    JogDeck.display.fillCircle(ballX, 52, 10, JogDeck.speaker.playing() ? LB_ORANGE : LB_GRAY);
    JogDeck.display.flush();
}
