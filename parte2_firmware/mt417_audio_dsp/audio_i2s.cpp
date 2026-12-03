#include "audio_i2s.h"
#include "app_state.h"
#include "pinout_config.h"
#include <driver/i2s_std.h>
#include <math.h>
#include <string.h>

static i2s_chan_handle_t s_txChan     = nullptr;
static volatile uint32_t s_sampleRate = DEFAULT_REC_SAMPLE_RATE;
static volatile uint8_t  s_volumePct  = DEFAULT_VOLUME_PCT;
static volatile float    s_peakLevel  = 0.0f;
static volatile bool     s_quant8Sim  = false;
static volatile uint32_t s_underruns  = 0;

// Rampa anti-clic al reconfigurar tasa o reanudar salida
static constexpr uint16_t kFadeLen = 128;
static volatile uint16_t  s_fadePos = kFadeLen;

static int16_t s_stereoBuf[AUDIO_MAX_BLOCK_FRAMES * 2];

bool audio_i2s_init(uint32_t sampleRate) {
  i2s_chan_config_t chan_cfg = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_1, I2S_ROLE_MASTER);
  chan_cfg.dma_desc_num  = 8;
  chan_cfg.dma_frame_num = 256;
  chan_cfg.auto_clear    = true;
  if (i2s_new_channel(&chan_cfg, &s_txChan, nullptr) != ESP_OK) {
    return false;
  }

  i2s_std_config_t std_cfg = {
      .clk_cfg  = I2S_STD_CLK_DEFAULT_CONFIG(sampleRate),
      .slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO),
      .gpio_cfg = {
          .mclk = I2S_GPIO_UNUSED,
          .bclk = (gpio_num_t)PIN_I2S_TX_BCLK,
          .ws   = (gpio_num_t)PIN_I2S_TX_LRC,
          .dout = (gpio_num_t)PIN_I2S_TX_DIN,
          .din  = I2S_GPIO_UNUSED,
          .invert_flags = {
              .mclk_inv = false,
              .bclk_inv = false,
              .ws_inv   = false,
          },
      },
  };
  if (i2s_channel_init_std_mode(s_txChan, &std_cfg) != ESP_OK) {
    return false;
  }
  if (i2s_channel_enable(s_txChan) != ESP_OK) {
    return false;
  }

  s_sampleRate = sampleRate;
  s_fadePos    = 0;
  return true;
}

bool audio_i2s_set_sample_rate(uint32_t sampleRate) {
  if (!s_txChan || sampleRate < 8000 || sampleRate > 48000) return false;
  if (sampleRate == s_sampleRate) return true;

  // Enviar un bloque de silencio breve antes de deshabilitar para evitar pop
  audio_i2s_write_silence(128);

  if (i2s_channel_disable(s_txChan) != ESP_OK) {
    return false;
  }
  i2s_std_clk_config_t clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(sampleRate);
  esp_err_t err = i2s_channel_reconfig_std_clock(s_txChan, &clk_cfg);
  esp_err_t errEn = i2s_channel_enable(s_txChan);
  if (err != ESP_OK || errEn != ESP_OK) {
    return false;
  }

  s_sampleRate = sampleRate;
  s_fadePos    = 0; // Rampa suave de entrada al retomar audio
  return true;
}

uint32_t audio_i2s_get_sample_rate() {
  return s_sampleRate;
}

void audio_i2s_arm_fade_in() {
  s_fadePos = 0;
}

static void transmit_buffer(const int16_t* buf, size_t numFrames) {
  if (!s_txChan || numFrames == 0) return;
  size_t bytesToWrite = numFrames * 2 * sizeof(int16_t);
  size_t bytesWritten = 0;
  esp_err_t err = i2s_channel_write(s_txChan, buf, bytesToWrite, &bytesWritten, pdMS_TO_TICKS(100));
  if (err != ESP_OK || bytesWritten < bytesToWrite) {
    uint32_t u = s_underruns + 1;
    s_underruns = u;
    g_tel.i2sUnderruns = u;
  }
}

void audio_i2s_write_mono(const float* monoSamples, size_t numFrames) {
  if (!monoSamples || numFrames == 0) return;
  if (numFrames > AUDIO_MAX_BLOCK_FRAMES) {
    numFrames = AUDIO_MAX_BLOCK_FRAMES;
  }

  float gain = 0.0f;
  uint8_t volPct = s_volumePct;
  if (volPct <= 100) {
    float normVol = (float)volPct / 100.0f;
    gain = (normVol > 0.0f) ? ((0.35f + 0.65f * normVol) * normVol) : 0.0f;
  } else {
    // Boost digital suave hasta 2.2x (+6.8 dB) con soft-clipping tanh para pistas bajas
    gain = 1.0f + ((float)(volPct - 100) / 50.0f) * 1.2f;
  }
  bool useSoftClip = (gain > 1.001f);
  bool q8 = s_quant8Sim;
  float maxAbs = 0.0f;

  uint16_t fade = s_fadePos;
  for (size_t i = 0; i < numFrames; ++i) {
    float x = monoSamples[i] * gain;
    if (fade < kFadeLen) {
      x *= ((float)fade / (float)kFadeLen);
      fade++;
    }
    if (useSoftClip) {
      x = tanhf(x);
    } else {
      if (x >  1.0f) x =  1.0f;
      if (x < -1.0f) x = -1.0f;
    }

    if (q8) {
      // Cuantizacion uniforme de 8 bits simulada (255 niveles) para Prob. 11e en ESP32-S3
      x = roundf(x * 127.0f) / 127.0f;
    }

    float ax = fabsf(x);
    if (ax > maxAbs) maxAbs = ax;

    int16_t pcm = (int16_t)(x * 32767.0f);
    s_stereoBuf[2 * i]     = pcm;
    s_stereoBuf[2 * i + 1] = pcm;
  }
  s_fadePos = fade;

  float prevPeak = s_peakLevel * 0.84f;
  s_peakLevel = (maxAbs > prevPeak) ? maxAbs : prevPeak;
  g_tel.outPeak = s_peakLevel;

  transmit_buffer(s_stereoBuf, numFrames);
}

void audio_i2s_write_silence(size_t numFrames) {
  if (numFrames > AUDIO_MAX_BLOCK_FRAMES) {
    numFrames = AUDIO_MAX_BLOCK_FRAMES;
  }
  memset(s_stereoBuf, 0, numFrames * 2 * sizeof(int16_t));
  s_peakLevel = s_peakLevel * 0.72f;
  g_tel.outPeak = s_peakLevel;
  transmit_buffer(s_stereoBuf, numFrames);
}

void audio_i2s_set_volume(uint8_t volumePct) {
  if (volumePct > MAX_VOLUME_PCT) volumePct = MAX_VOLUME_PCT;
  s_volumePct = volumePct;
}

uint8_t audio_i2s_get_volume() {
  return s_volumePct;
}

void audio_i2s_set_quant8_sim(bool enable) {
  s_quant8Sim = enable;
}

bool audio_i2s_get_quant8_sim() {
  return s_quant8Sim;
}

float audio_i2s_get_peak() {
  return s_peakLevel;
}

uint32_t audio_i2s_get_underruns() {
  return s_underruns;
}

void audio_i2s_reset_underruns() {
  s_underruns = 0;
  g_tel.i2sUnderruns = 0;
}
