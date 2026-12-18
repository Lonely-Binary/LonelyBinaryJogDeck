#include "JogDeckSpeaker.h"
#include <math.h>

#define QUEUE_LENGTH  32
#define DMA_BLOCKS    6
#define DMA_FRAMES    240          // 6 x 240 frames: 90 ms at 16 kHz, 33 ms at 44.1 kHz
#define CHUNK_FRAMES  256

// ── Start and stop ───────────────────────────────────────────────────────────

bool JogDeckSpeaker::begin() {
  if (_muted) return false;
  if (_tx && _player) return true;             // never wait for the sound that is playing
  if (!_lock) _lock = xSemaphoreCreateMutex();
  if (!_queue) _queue = xQueueCreate(QUEUE_LENGTH, sizeof(Sound));
  if (!_lock || !_queue) return false;

  xSemaphoreTake(_lock, portMAX_DELAY);
  if (!_tx) {
    i2s_chan_config_t chan = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_1, I2S_ROLE_MASTER);
    chan.dma_desc_num = DMA_BLOCKS;
    chan.dma_frame_num = DMA_FRAMES;
    chan.auto_clear = true;        // silence when there is nothing to play
    i2s_std_config_t cfg = {
      .clk_cfg  = I2S_STD_CLK_DEFAULT_CONFIG(_rate),
      .slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO),
      .gpio_cfg = {
        .mclk = I2S_GPIO_UNUSED,
        .bclk = (gpio_num_t)JOGDECK_PIN_BCLK,
        .ws   = (gpio_num_t)JOGDECK_PIN_LRCLK,
        .dout = (gpio_num_t)JOGDECK_PIN_DIN,
        .din  = I2S_GPIO_UNUSED,
        .invert_flags = {false, false, false},
      },
    };
    if (i2s_new_channel(&chan, &_tx, nullptr) != ESP_OK) {
      _tx = nullptr;
    } else if (i2s_channel_init_std_mode(_tx, &cfg) != ESP_OK || i2s_channel_enable(_tx) != ESP_OK) {
      i2s_del_channel(_tx);
      _tx = nullptr;
    }
    if (!_tx) Serial.println("JogDeck: the speaker did not start.");
  }
  bool ok = _tx != nullptr;
  xSemaphoreGive(_lock);
  if (!ok) return false;

  if (!_player) xTaskCreatePinnedToCore(task, "jogdeck_speaker", 6144, this, 5, &_player, 0);
  return _player != nullptr;
}

void JogDeckSpeaker::end() {
  if (!_tx) return;
  stop();
  wait();
  xSemaphoreTake(_lock, portMAX_DELAY);
  if (!_cut) i2s_channel_disable(_tx);         // silence() may have already
  i2s_del_channel(_tx);
  _tx = nullptr;
  xSemaphoreGive(_lock);
}

// ── Things to play ───────────────────────────────────────────────────────────

bool JogDeckSpeaker::add(const Sound &sound) {
  if (!begin()) return false;
  _waiting++;
  if (xQueueSend(_queue, &sound, 0) == pdTRUE) return true;
  _waiting--;
  return false;
}

bool JogDeckSpeaker::tone(float hz, uint32_t ms) {
  Sound s = {};
  s.round = _round;
  s.hz = hz;
  s.ms = ms;
  return add(s);
}

// Where a WAV is read from
struct WavSource {
  fs::File      *file;
  const uint8_t *data;
  size_t         size, at;
  bool read(void *to, size_t n) {
    if (at + n > size) return false;
    if (file) { if (file->read((uint8_t *)to, n) != n) return false; }
    else memcpy(to, data + at, n);
    at += n;
    return true;
  }
  bool skip(size_t n) {
    if (n > size - at) return false;
    at += n;
    return file ? file->seek(at) : true;
  }
};

// Find the sound inside a WAV. Returns nullptr when all is well, or the problem.
static const char *readWavHeader(WavSource &in, uint32_t &rate, uint8_t &channels, size_t &bytes) {
  uint8_t h[16];
  if (!in.read(h, 12) || memcmp(h, "RIFF", 4) || memcmp(h + 8, "WAVE", 4)) return "not a WAV file";
  bool known = false;
  while (in.read(h, 8)) {
    uint32_t size = h[4] | h[5] << 8 | h[6] << 16 | (uint32_t)h[7] << 24;
    if (!memcmp(h, "data", 4)) {
      if (!known) return "the WAV has no format";
      bytes = min((size_t)size, in.size - in.at);
      return bytes ? nullptr : "the WAV is empty";
    }
    if (!memcmp(h, "fmt ", 4) && size >= 16) {
      if (!in.read(h, 16)) break;
      uint16_t kind = h[0] | h[1] << 8, bits = h[14] | h[15] << 8;
      channels = h[2];
      rate = h[4] | h[5] << 8 | h[6] << 16 | (uint32_t)h[7] << 24;
      if ((kind != 1 && kind != 0xFFFE) || bits != 16) return "the WAV must be 16-bit PCM";
      if (channels < 1 || channels > 2) return "the WAV must be mono or stereo";
      if (rate < 8000 || rate > 48000) return "the WAV must be 8000 - 48000 Hz";
      known = true;
      size -= 16;
    }
    if (!in.skip((size_t)size + (size & 1))) break;
  }
  return "no sound in the WAV";
}

bool JogDeckSpeaker::playWav(const uint8_t *wav, size_t bytes) {
  Sound s = {};
  s.round = _round;
  WavSource in = {nullptr, wav, bytes, 0};
  const char *problem = readWavHeader(in, s.rate, s.channels, s.bytes);
  if (problem) {
    Serial.printf("JogDeck: %s.\n", problem);
    return false;
  }
  s.data = wav + in.at;
  return add(s);
}

bool JogDeckSpeaker::playWav(fs::FS &fs, const char *path) {
  Sound s = {};
  s.round = _round;
  s.file = new fs::File(fs.open(path, "r"));
  const char *problem = "could not open the file";
  if (*s.file && !s.file->isDirectory()) {
    WavSource in = {s.file, nullptr, s.file->size(), 0};
    problem = readWavHeader(in, s.rate, s.channels, s.bytes);
  }
  if (problem) Serial.printf("JogDeck: %s: %s.\n", path, problem);
  if (!problem && add(s)) return true;
  s.file->close();
  delete s.file;
  return false;
}

bool JogDeckSpeaker::write(const int16_t *samples, size_t count, uint32_t sampleRate) {
  if (_muted) {                      // as long as it would have played, then no
    uint32_t ms = count * 1000 / (sampleRate >= 8000 ? sampleRate : 8000);
    delay(ms ? ms : 1);
    return false;
  }
  if (sampleRate < 8000 || sampleRate > 48000 || !begin()) return false;
  while (_waiting > 0 && !_muted) delay(1);
  int16_t stereo[CHUNK_FRAMES * 2];
  uint32_t round = _round;
  bool ok = true;
  xSemaphoreTake(_lock, portMAX_DELAY);
  if (_muted || !_tx) {
    xSemaphoreGive(_lock);
    return false;
  }
  ok = setRate(sampleRate);
  while (ok && count && round == _round) {
    size_t n = min(count, (size_t)CHUNK_FRAMES);
    for (size_t i = 0; i < n; i++) stereo[2 * i] = stereo[2 * i + 1] = samples[i];
    ok = send(stereo, n);
    samples += n;
    count -= n;
  }
  xSemaphoreGive(_lock);
  return ok;
}

// ── State ────────────────────────────────────────────────────────────────────

bool JogDeckSpeaker::playing() const {
  return _waiting > 0 || (int32_t)(_quietAt - millis()) > 0;
}

void JogDeckSpeaker::wait() {
  while (playing()) delay(2);
}

void JogDeckSpeaker::stop() { _round++; }

void JogDeckSpeaker::silence() {
  _muted = true;
  _round++;                          // what plays or waits stops after its chunk
  if (!_tx || !_lock) return;
  // A write() or the player has the channel for one chunk at most (6 ms at
  // 44.1 kHz); then stopping the clock cuts off what is left in the buffers
  if (xSemaphoreTake(_lock, pdMS_TO_TICKS(1500)) != pdTRUE) return;
  if (_tx && !_cut) i2s_channel_disable(_tx);
  _cut = true;
  _quietAt = millis();
  xSemaphoreGive(_lock);
}

// ── The background task ──────────────────────────────────────────────────────

void JogDeckSpeaker::task(void *self) {
  JogDeckSpeaker &me = *(JogDeckSpeaker *)self;
  Sound sound;
  for (;;) {
    xQueueReceive(me._queue, &sound, portMAX_DELAY);
    if (sound.round == me._round) {
      xSemaphoreTake(me._lock, portMAX_DELAY);
      if (me._tx) {
        if (sound.file || sound.data) me.playData(sound);
        else                          me.playTone(sound);
      }
      xSemaphoreGive(me._lock);
    }
    if (sound.file) {
      sound.file->close();
      delete sound.file;
    }
    me._waiting--;
  }
}

// Change the speed of the clock, after the sound in the buffers has played
bool JogDeckSpeaker::setRate(uint32_t rate) {
  if (rate == _rate) return true;
  int32_t left = _quietAt - millis();
  if (left > 0) delay(left);
  i2s_std_clk_config_t clock = I2S_STD_CLK_DEFAULT_CONFIG(rate);
  i2s_channel_disable(_tx);
  bool ok = i2s_channel_reconfig_std_clock(_tx, &clock) == ESP_OK;
  if (ok) _rate = rate;
  i2s_channel_enable(_tx);
  return ok;
}

// Volume, and out. Waits while the buffers are full.
bool JogDeckSpeaker::send(int16_t *stereo, size_t frames) {
  int32_t volume = _volume * 256 / 100;
  for (size_t i = 0; i < frames * 2; i++) stereo[i] = stereo[i] * volume / 256;
  size_t written;
  bool ok = i2s_channel_write(_tx, stereo, frames * 4, &written, 1000) == ESP_OK;
  _quietAt = millis() + DMA_BLOCKS * DMA_FRAMES * 1000 / _rate + 1;
  return ok;
}

// A sine wave. The first and last 5 ms fade, so there is no click.
void JogDeckSpeaker::playTone(const Sound &sound) {
  int16_t  stereo[CHUNK_FRAMES * 2];
  uint32_t total = (uint64_t)_rate * sound.ms / 1000;
  uint32_t fade = min(_rate * 5 / 1000, total / 2);
  float    step = 2 * (float)M_PI * sound.hz / _rate, angle = 0;

  for (uint32_t at = 0; at < total && sound.round == _round;) {
    size_t n = min(total - at, (uint32_t)CHUNK_FRAMES);
    for (size_t i = 0; i < n; i++, at++) {
      float level = 1;
      if (at < fade)              level = (float)at / fade;
      else if (total - at < fade) level = (float)(total - at) / fade;
      stereo[2 * i] = stereo[2 * i + 1] = sinf(angle) * level * 32767;
      angle += step;
      if (angle > 2 * (float)M_PI) angle -= 2 * (float)M_PI;
    }
    if (!send(stereo, n)) return;
  }
}

void JogDeckSpeaker::playData(Sound &sound) {
  int16_t stereo[CHUNK_FRAMES * 2];
  int     frameBytes = sound.channels * 2;
  if (!setRate(sound.rate)) return;

  while (sound.bytes >= (size_t)frameBytes && sound.round == _round) {
    size_t n = min(sound.bytes / frameBytes, (size_t)CHUNK_FRAMES);
    if (sound.file) {
      n = sound.file->read((uint8_t *)stereo, n * frameBytes) / frameBytes;
      if (n == 0) return;
    } else {
      memcpy(stereo, sound.data, n * frameBytes);
      sound.data += n * frameBytes;
    }
    sound.bytes -= n * frameBytes;
    // Mono: spread the samples out to left and right, from the back
    if (sound.channels == 1) {
      for (int i = n - 1; i >= 0; i--) stereo[2 * i] = stereo[2 * i + 1] = stereo[i];
    } else {
      // There is one speaker, and the amplifier plays one side only: mix them
      for (size_t i = 0; i < n; i++) {
        stereo[2 * i] = stereo[2 * i + 1] = (stereo[2 * i] + stereo[2 * i + 1]) / 2;
      }
    }
    if (!send(stereo, n)) return;
  }
}
