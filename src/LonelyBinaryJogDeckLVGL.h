/*
  LVGL on JogDeck, with the wheel already connected. Needs the Lonely Binary
  LVGL library. Include this file only if you use LVGL.

      #include <LonelyBinaryJogDeck.h>
      #include <LonelyBinaryJogDeckLVGL.h>

      void setup() {
        JogDeck.begin();
        JogDeckLVGL.begin();
        lv_obj_t *button = lv_button_create(lv_screen_active());
      }

      void loop() {
        JogDeckLVGL.loop();
      }

  UP and DOWN move between the widgets, pressing in is a click. On a slider,
  press in to change it, UP for more and DOWN for less, and press again when
  you are done.
*/
#ifndef LONELY_BINARY_JOGDECK_LVGL_H
#define LONELY_BINARY_JOGDECK_LVGL_H

#include <LonelyBinaryJogDeck.h>
#include <LonelyBinaryLVGL.h>

class JogDeckLVGLClass {
 public:
  // After JogDeck.begin()
  bool begin() {
    if (!LB_LVGL.begin(JogDeck.display)) return false;
    _group = lv_group_create();
    lv_group_set_default(_group);              // new widgets join by themselves
    lv_indev_t *wheel = lv_indev_create();
    lv_indev_set_type(wheel, LV_INDEV_TYPE_ENCODER);
    lv_indev_set_read_cb(wheel, read);
    lv_indev_set_group(wheel, _group);
    return true;
  }

  // Call it on every loop(). Returns what the wheel did, in case your sketch
  // wants to know too: JOG_HOLD is free for you, LVGL does not use it.
  JogEvent loop() {
    JogEvent e = JogDeck.jog();
    if (enabled) {
      if (e == JOG_UP)     turn(-1);
      if (e == JOG_DOWN)   turn(+1);
      if (e == JOG_CENTER) _pressUntil = millis() + 80;
    }
    LB_LVGL.loop();
    delay(2);
    return e;
  }

  // The widgets the wheel can reach
  lv_group_t *group() const { return _group; }

  // Set to false to keep the wheel to yourself for a while
  bool enabled = true;

 private:
  // In a list, UP is the line above: one step back. On a slider, UP is more.
  void turn(int direction) {
    lv_obj_t *now = lv_group_get_focused(_group);
    if (now && lv_group_get_editing(_group)) {
      if (lv_obj_check_type(now, &lv_slider_class) || lv_obj_check_type(now, &lv_arc_class)) {
        _steps -= direction * 5;
        return;
      }
      if (lv_obj_check_type(now, &lv_spinbox_class)) {
        _steps -= direction;
        return;
      }
    }
    _steps += direction;
  }

  static inline int      _steps = 0;           // turns LVGL has not seen yet
  static inline uint32_t _pressUntil = 0;

  static void read(lv_indev_t *, lv_indev_data_t *data) {
    data->enc_diff = _steps;
    _steps = 0;
    data->state = (int32_t)(_pressUntil - millis()) > 0 ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
  }

  lv_group_t *_group = nullptr;
};

inline JogDeckLVGLClass JogDeckLVGL;

#endif  // LONELY_BINARY_JOGDECK_LVGL_H
