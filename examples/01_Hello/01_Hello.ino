// 01_Hello - the screen, the wheel, a sound and the light in one small sketch
// Board: ESP32S3 Dev Module, Flash Size 16MB, PSRAM: OPI PSRAM
// Library: Lonely Binary JogDeck
//
//   UP / DOWN   count
//   press in    start again from zero

#include <LonelyBinaryJogDeck.h>

int count = 0;

void show() {
    char text[16];
    snprintf(text, sizeof(text), "%d", count);

    JogDeck.display.fillScreen(LB_BLACK);
    JogDeck.display.setTextColor(LB_CYAN);
    JogDeck.display.setTextSize(1);
    JogDeck.display.drawString("Hello, JogDeck", 10, 8);
    JogDeck.display.setTextColor(LB_WHITE);
    JogDeck.display.setTextSize(2);
    JogDeck.display.drawString(text, 10, 34);
    JogDeck.display.flush();              // now show it
}

void setup() {
    Serial.begin(115200);
    JogDeck.begin();
    show();
}

void loop() {
    JogEvent e = JogDeck.jog();
    if (e == JOG_NONE) return;

    if (e == JOG_UP)     count++;
    if (e == JOG_DOWN)   count--;
    if (e == JOG_CENTER) count = 0;

    JogDeck.speaker.tone(e == JOG_UP ? 880 : 660, 40);
    JogDeck.rgb(0, count > 0 ? 30 : 0, count < 0 ? 30 : 0);
    show();
}
