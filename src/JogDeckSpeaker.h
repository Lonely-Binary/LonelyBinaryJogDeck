// The speaker output of JogDeck: an NS4168 amplifier on I2S.
//
// tone() and playWav() do not wait. They put the sound in a queue and return,
// and a background task plays the queue in order, so a few tone() calls in a
// row make a melody while your sketch goes on drawing.
#ifndef JOGDECK_SPEAKER_H
#define JOGDECK_SPEAKER_H

#include <Arduino.h>
#include <FS.h>
#include <atomic>
#include <driver/i2s_std.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/semphr.h>

#define JOGDECK_PIN_BCLK   40
#define JOGDECK_PIN_LRCLK  39
#define JOGDECK_PIN_DIN    41

class JogDeckSpeaker {
 public:
  // 0 (silent) to 100. Small speakers sound best well below 100.
  void volume(uint8_t percent) { _volume = percent > 100 ? 100 : percent; }
  uint8_t volume() const { return _volume; }

  // Add a note to the queue. A frequency of 0 is a silence. False if the queue
  // is full (32 sounds) or the speaker could not start.
  bool tone(float hz, uint32_t ms);

  // Add a WAV to the queue: 16-bit PCM, mono or stereo, 8000 - 48000 Hz. From
  // a file system that has been started (LittleFS, FFat, SD) ...
  bool playWav(fs::FS &fs, const char *path);
  // ... or from an array in your sketch, which must stay where it is
  bool playWav(const uint8_t *wav, size_t bytes);

  // Play your own samples, 16-bit mono. Waits for the queue to finish first,
  // and then until the samples are on their way.
  bool write(const int16_t *samples, size_t count, uint32_t sampleRate = 16000);

  bool playing() const;          // still something to hear?
  void wait();                   // until it is quiet
  void stop();                   // silence now, and empty the queue

  // Give the pins back. The next sound starts the speaker again.
  void end();

  // Silent at once, and until JogDeck starts again: what is in the buffers is
  // cut off and every sound after it is refused (write() returns false, after
  // waiting as long as the samples would have played, so a task that feeds
  // the speaker in a loop does not spin). powerOff() and sleep() start with it.
  void silence();
  bool silenced() const { return _muted; }

 private:
  struct Sound {
    uint32_t       round;        // sounds from before the last stop() are skipped
    float          hz;           // a note...
    uint32_t       ms;
    fs::File      *file;         // ...or a WAV from a file...
    const uint8_t *data;         // ...or from memory
    size_t         bytes;        // of sound that are left
    uint32_t       rate;
    uint8_t        channels;
  };

  bool begin();
  bool add(const Sound &sound);
  bool setRate(uint32_t rate);
  void playTone(const Sound &sound);
  void playData(Sound &sound);
  bool send(int16_t *stereo, size_t frames);
  static void task(void *self);

  i2s_chan_handle_t     _tx = nullptr;
  QueueHandle_t         _queue = nullptr;
  TaskHandle_t          _player = nullptr;
  SemaphoreHandle_t     _lock = nullptr;       // who may use the I2S channel
  uint32_t              _rate = 16000;
  std::atomic<uint8_t>  _volume{30};
  std::atomic<uint32_t> _round{0};
  std::atomic<int>      _waiting{0};           // sounds not finished yet
  std::atomic<uint32_t> _quietAt{0};           // when the last one is really over
  std::atomic<bool>     _muted{false};         // silence(): no more sound until a restart
  bool                  _cut = false;          // silence() stopped the channel
};

#endif  // JOGDECK_SPEAKER_H
