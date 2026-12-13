// 06_Settings - a settings page on your phone for your own program
// Board: ESP32S3 Dev Module, Flash Size 16MB, PSRAM: OPI PSRAM,
//        Partition Scheme: 16M Flash (3MB APP/9.9MB FATFS)
// Library: Lonely Binary JogDeck
//
// The first time, JogDeck opens its own Wi-Fi, JogDeck-XXXX. Scan the code
// on the screen with your phone, join it, and a page opens: pick your home
// Wi-Fi and fill in the settings. After that, press in: the screen shows
// the page's address on your home Wi-Fi (the IP number, like
// http://192.168.1.23, and http://jogdeck.local) and a code to scan.
//
//   UP / DOWN   the next / last message
//   press in    show where the settings page is (move or press: back)
//   hold in     open the setup network again (to change the Wi-Fi)
//   hold in while switching on: setup too

#include <LonelyBinaryJogDeck.h>
#include <JogDeckSettings.h>

JogDeckSettings settings("Hello Settings");

int  shown = 0;              // which message

const lb_color_t colors[] = {LB_WHITE, LB_CYAN, LB_YELLOW, LB_ORANGE};

void showMessage() {
    int count = settings.lines("messages");
    if (count == 0) count = 1;
    shown = (shown + count) % count;

    JogDeck.display.fillScreen(LB_BLACK);
    JogDeck.display.setTextSize(1);
    JogDeck.display.setTextColor(LB_RGB(140, 160, 160));
    String top = "Hi " + settings.get("name") + "   " + String(shown + 1) + "/" + String(count);
    JogDeck.display.drawString(top.c_str(), 10, 8);

    JogDeck.display.setTextColor(colors[settings.getInt("color")]);
    JogDeck.display.setTextSize(settings.getInt("size"));
    JogDeck.display.drawString(settings.line("messages", shown).c_str(), 10, 32);
    JogDeck.display.flush();
}

void settingsSaved() {
    Serial.println("New settings:");
    Serial.println("  name:  " + settings.get("name"));
    Serial.println("  size:  " + String(settings.getInt("size")));
    Serial.println("  sound: " + String(settings.getBool("sound") ? "on" : "off"));
    Serial.println("  color: " + settings.get("color"));
    Serial.println("  " + String(settings.lines("messages")) + " messages, " +
                   String(settings.fileCount("pictures")) + " pictures");
    if (settings.online()) showMessage();
}

void setup() {
    Serial.begin(115200);
    JogDeck.begin();

    // What can be set: key, label, default, (min, max,) help
    settings.text("name", "Your name", "maker", "Shown at the top of the screen");
    settings.number("size", "Text size", 2, 1, 3, "1 is small, 3 is big");
    settings.toggle("sound", "Click sound", true);
    settings.choice("color", "Text colour", "White|Cyan|Yellow|Orange", 1);
    settings.list("messages", "Messages", "Hello!\nFrom Zeros to Heroes\nOne Bit at a Time",
                  "One per line. UP and DOWN go through them.");
    settings.files("pictures", "Pictures", "/pictures", ".bmp,.png,.jpg",
                   "Not used here: a program could show them");
    settings.onChange(settingsSaved);

    JogDeck.display.fillScreen(LB_BLACK);
    JogDeck.display.setTextColor(LB_WHITE);
    JogDeck.display.drawString("Joining Wi-Fi...", 10, 30);
    JogDeck.display.flush();

    settings.begin();                     // join Wi-Fi, or open the setup network
    if (settings.online()) showMessage();
}

void loop() {
    settings.loop();

    // Not on Wi-Fi yet, or asked to: the settings screen
    static bool wasSettingsScreen = true;
    bool settingsScreen = !settings.online() || settings.setupOpen();
    if (settingsScreen) {
        if (settings.screenChanged()) settings.drawScreen();
    } else if (wasSettingsScreen) {
        showMessage();                    // just joined: back to the messages
    }
    wasSettingsScreen = settingsScreen;

    JogEvent e = JogDeck.jog();
    if (e == JOG_NONE) return;
    if (settings.getBool("sound")) JogDeck.speaker.tone(e == JOG_UP ? 880 : 660, 30);

    if (e == JOG_HOLD) {                  // change the Wi-Fi
        settings.openSetup();
        return;
    }
    if (settings.setupOpen()) return;

    if (e == JOG_CENTER) settings.showAddress();   // the "SETTINGS" screen, until you move or press
    if (e == JOG_UP)     shown++;
    if (e == JOG_DOWN)   shown--;
    showMessage();
}
