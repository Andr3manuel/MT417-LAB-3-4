#include "audio_i2s.h"
#include "pinout_config.h"
#include <esp_idf_version.h>
#include <math.h>

#if ESP_IDF_VERSION >= ESP_IDF_VERSION_VAL(5, 0, 0)
  #include <driver/i2s_std.h>
  static i2s_chan_handle_t s_tx_chan = nullptr;
#else
  #include <driver/i2s.h>
  static const i2s_port_t I2S_TX_PORT = I2S_NUM_1;
#endif

static volatile uint8_t s_volumePct = DEFAULT_VOLUME_PCT;
static volatile float s_peakLevel = 0.0f;
static int16_t s_stereoBuf[AUDIO_BLOCK_FRAMES * 2];

bool audio_i2s_init(uint32_t sampleRate) {
#if ESP_IDF_VERSION >= ESP_IDF_VERSION_VAL(5, 0, 0)
  i2s_chan_config_t chan_cfg = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_1, I2S_ROLE_MASTER);
  chan_cfg.dma_desc_num = 8;
  chan_cfg.dma_frame_num = 256;
  chan_cfg.auto_clear = true;
  if (i2s_new_channel(&chan_cfg, &s_tx_chan, nullptr) != ESP_OK) {
    return false;
  }

  i2s_std_config_t std_cfg = {
      .clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(sampleRate),
      .slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO),
      .gpio_cfg = {
          .mclk = I2S_GPIO_UNUSED,
          .bclk = (gpio_num_t)PIN_I2S_TX_BCLK,
          .ws = (gpio_num_t)PIN_I2S_TX_LRC,
          .dout = (gpio_num_t)PIN_I2S_TX_DIN,
          .din = I2S_GPIO_UNUSED,
          .invert_flags = {
              .mclk_inv = false,
              .bclk_inv = false,
              .ws_inv = false,
          },
      },
  };
  if (i2s_channel_init_std_mode(s_tx_chan, &std_cfg) != ESP_OK) {
    return false;
  }
  return (i2s_channel_enable(s_tx_chan) == ESP_OK);
#else
  i2s_config_t i2s_config = {};
  i2s_config.mode = (i2s_mode_t)(I2S_MODE_MASTER | I2S_MODE_TX);
  i2s_config.sample_rate = sampleRate;
  i2s_config.bits_per_sample = I2S_BITS_PER_SAMPLE_16BIT;
  i2s_config.channel_format = I2S_CHANNEL_FMT_RIGHT_LEFT;
  i2s_config.communication_format = I2S_COMM_FORMAT_STAND_I2S;
  i2s_config.intr_alloc_flags = ESP_INTR_FLAG_LEVEL1;
  i2s_config.dma_buf_count = 8;
  i2s_config.dma_buf_len = 256;
  i2s_config.use_apll = false;
  i2s_config.tx_desc_auto_clear = true;
  i2s_config.fixed_mclk = 0;

  if (i2s_driver_install(I2S_TX_PORT, &i2s_config, 0, nullptr) != ESP_OK) {
    return false;
  }

  i2s_pin_config_t pin_config = {};
  pin_config.mck_io_num = I2S_PIN_NO_CHANGE;
  pin_config.bck_io_num = PIN_I2S_TX_BCLK;
  pin_config.ws_io_num = PIN_I2S_TX_LRC;
  pin_config.data_out_num = PIN_I2S_TX_DIN;
  pin_config.data_in_num = I2S_PIN_NO_CHANGE;

  if (i2s_set_pin(I2S_TX_PORT, &pin_config) != ESP_OK) {
    return false;
  }
  i2s_zero_dma_buffer(I2S_TX_PORT);
  return true;
#endif
}

static void transmit_buffer(const int16_t* buf, size_t numFrames) {
  size_t bytesToWrite = numFrames * 2 * sizeof(int16_t);
  size_t bytesWritten = 0;
#if ESP_IDF_VERSION >= ESP_IDF_VERSION_VAL(5, 0, 0)
  if (s_tx_chan) {
    i2s_channel_write(s_tx_chan, buf, bytesToWrite, &bytesWritten, portMAX_DELAY);
  }
#else
  i2s_write(I2S_TX_PORT, buf, bytesToWrite, &bytesWritten, portMAX_DELAY);
#endif
}

void audio_i2s_write_mono(const float* monoSamples, size_t numFrames) {
  if (numFrames > AUDIO_BLOCK_FRAMES) {
    numFrames = AUDIO_BLOCK_FRAMES;
  }

  // Curva perceptual suave que alcanza el 100% digital (0 dBFS) al 100%
  float normVol = (float)s_volumePct / 100.0f;
  float gain = (normVol > 0.0f) ? ((0.25f + 0.75f * normVol) * normVol) : 0.0f;
  float maxAbs = 0.0f;

  for (size_t i = 0; i < numFrames; ++i) {
    float x = monoSamples[i] * gain;
    if (x > 1.0f) x = 1.0f;
    if (x < -1.0f) x = -1.0f;

    float ax = fabsf(x);
    if (ax > maxAbs) maxAbs = ax;

    int16_t pcm = (int16_t)(x * 32767.0f);
    s_stereoBuf[2 * i] = pcm;
    s_stereoBuf[2 * i + 1] = pcm;
  }

  // Suavizado decaimiento rapido del indicador VU
  float prevPeak = s_peakLevel * 0.82f;
  s_peakLevel = (maxAbs > prevPeak) ? maxAbs : prevPeak;

  transmit_buffer(s_stereoBuf, numFrames);
}

void audio_i2s_write_silence(size_t numFrames) {
  if (numFrames > AUDIO_BLOCK_FRAMES) {
    numFrames = AUDIO_BLOCK_FRAMES;
  }
  memset(s_stereoBuf, 0, numFrames * 2 * sizeof(int16_t));
  s_peakLevel = s_peakLevel * 0.70f;
  transmit_buffer(s_stereoBuf, numFrames);
}

void audio_i2s_set_volume(uint8_t volumePct) {
  if (volumePct > 100) volumePct = 100;
  s_volumePct = volumePct;
}

uint8_t audio_i2s_get_volume() {
  return s_volumePct;
}

float audio_i2s_get_peak() {
  return s_peakLevel;
}
