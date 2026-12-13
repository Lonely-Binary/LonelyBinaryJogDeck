// 05_LVGL - two sliders, worked with the wheel
// Board: ESP32S3 Dev Module, Flash Size 16MB, PSRAM: OPI PSRAM
// Library: Lonely Binary JogDeck
// Also needs: Lonely Binary LVGL
//
//   UP / DOWN   choose a slider
//   press in    change it with UP / DOWN, and press in again when done

#include <LonelyBinaryJogDeck.h>
#include <LonelyBinaryJogDeckLVGL.h>

lv_obj_t *addSlider(const char *name, int y, int low, int value, lv_event_cb_t changed) {
    lv_obj_t *label = lv_label_create(lv_screen_active());
    lv_label_set_text(label, name);
    lv_obj_align(label, LV_ALIGN_TOP_LEFT, 10, y);

    lv_obj_t *slider = lv_slider_create(lv_screen_active());
    lv_obj_set_size(slider, 160, 10);
    lv_obj_align(slider, LV_ALIGN_TOP_RIGHT, -16, y + 4);
    lv_slider_set_range(slider, low, 100);
    lv_slider_set_value(slider, value, LV_ANIM_OFF);
    lv_obj_add_event_cb(slider, changed, LV_EVENT_VALUE_CHANGED, nullptr);
    return slider;
}

void setup() {
    Serial.begin(115200);
    JogDeck.begin();
    JogDeckLVGL.begin();

    addSlider("Light", 12, 5, 100, [](lv_event_t *e) {
        JogDeck.brightness(lv_slider_get_value((lv_obj_t *)lv_event_get_target(e)));
    });
    addSlider("Volume", 44, 0, JogDeck.speaker.volume(), [](lv_event_t *e) {
        JogDeck.speaker.volume(lv_slider_get_value((lv_obj_t *)lv_event_get_target(e)));
        JogDeck.speaker.tone(880, 40);
    });
}

void loop() {
    JogDeckLVGL.loop();
}
