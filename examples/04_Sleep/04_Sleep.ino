// 04_Sleep - sleep when nobody touches the wheel, and wake with the wheel
// Board: ESP32S3 Dev Module, Flash Size 16MB, PSRAM: OPI PSRAM
// Library: Lonely Binary JogDeck
//
// Hold the wheel in to sleep now, or leave it alone for 20 seconds.
// Press the wheel in or push it UP to wake it. DOWN cannot wake it.

#include <LonelyBinaryJogDeck.h>

RTC_DATA_ATTR int sleeps = 0;     // RTC_DATA_ATTR: keeps its value during sleep

void setup() {
    Serial.begin(115200);
    JogDeck.begin();
}

void loop() {
    if (JogDeck.jog() == JOG_HOLD || JogDeck.idle() > 20000) {
        sleeps++;
        JogDeck.sleep();          // the sketch stops here; waking starts at setup()
    }

    char text[40];
    JogDeck.display.fillScreen(LB_BLACK);
    JogDeck.display.setTextColor(LB_WHITE);
    if (JogDeck.wokeBy() == WOKE_NOT) {
        JogDeck.display.drawString("Fresh start", 10, 8);
    } else {
        snprintf(text, sizeof(text), "Sleep %d lasted %lu s", sleeps, (unsigned long)JogDeck.sleptSeconds());
        JogDeck.display.drawString(text, 10, 8);
    }
    int seconds = 20 - JogDeck.idle() / 1000;
    snprintf(text, sizeof(text), "Sleeping in %d s", seconds);
    JogDeck.display.setTextColor(LB_CYAN);
    JogDeck.display.drawString(text, 10, 44);
    JogDeck.display.flush();
    delay(20);
}
