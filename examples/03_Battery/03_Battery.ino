// 03_Battery - voltage, a rough level, and charging
// Board: ESP32S3 Dev Module, Flash Size 16MB, PSRAM: OPI PSRAM
// Library: Lonely Binary JogDeck

#include <LonelyBinaryJogDeck.h>

void setup() {
    Serial.begin(115200);
    JogDeck.begin();
}

void loop() {
    char text[32];
    JogDeck.display.fillScreen(LB_BLACK);
    JogDeck.display.setTextColor(LB_WHITE);
    JogDeck.display.setTextSize(2);
    snprintf(text, sizeof(text), "%.2f V", JogDeck.batteryVolts());
    JogDeck.display.drawString(text, 10, 8);

    JogDeck.display.setTextSize(1);
    snprintf(text, sizeof(text), "about %d%%", JogDeck.batteryPercent());
    JogDeck.display.drawString(text, 10, 50);
    if (JogDeck.charging()) {
        JogDeck.display.setTextColor(LB_YELLOW);
        JogDeck.display.drawString("charging", 120, 50);
    }
    JogDeck.display.flush();
    delay(1000);
}
