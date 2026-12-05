#include "audio_mic.h"
#include "app_state.h"
#include "pinout_config.h"
#include <driver/i2s_std.h>
#include <math.h>

static i2s_chan_handle_t s_rxChan     = nullptr;
static volatile uint32_t s_sampleRate = DEFAULT_REC_SAMPLE_RATE;
static volatile float    s_peakDbfs   = -96.0f;

// Filtro paso-alto de 1.er orden para eliminar componente DC del INMP441 (fc = 20 Hz)
// H(z) = (1 - z^-1) / (1 - R*z^-1), R = exp(-2*pi*fc/fs)
static float s_hpfR     = 0.9943f;
static float s_hpfPrevX = 0.0f;
static float s_hpfPrevY = 0.0f;

static int32_t s_rawBuf[AUDIO_MAX_BLOCK_FRAMES];

static void update_hpf_coeff(uint32_t fs) {
  constexpr float kFcHz = 20.0f;
  s_hpfR = expf(-2.0f * (float)M_PI * kFcHz / (float)fs);
}

bool audio_mic_init(uint32_t sampleRate) {
  i2s_chan_config_t chan_cfg = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
  chan_cfg.dma_desc_num  = 6;
  chan_cfg.dma_frame_num = 256;
  if (i2s_new_channel(&chan_cfg, nullptr, &s_rxChan) != ESP_OK) {
    return false;
  }

  i2s_std_config_t std_cfg = {
      .clk_cfg  = I2S_STD_CLK_DEFAULT_CONFIG(sampleRate),
      .slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_32BIT, I2S_SLOT_MODE_MONO),
      .gpio_cfg = {
          .mclk = I2S_GPIO_UNUSED,
          .bclk = (gpio_num_t)PIN_MIC_SCK,
          .ws   = (gpio_num_t)PIN_MIC_WS,
          .dout = I2S_GPIO_UNUSED,
          .din  = (gpio_num_t)PIN_MIC_SD,
          .invert_flags = {
              .mclk_inv = false,
              .bclk_inv = false,
              .ws_inv   = false,
          },
      },
  };
  // INMP441 con L/R a GND transmite en la ranura izquierda
  std_cfg.slot_cfg.slot_mask = I2S_STD_SLOT_LEFT;

  if (i2s_channel_init_std_mode(s_rxChan, &std_cfg) != ESP_OK) {
    return false;
  }
  if (i2s_channel_enable(s_rxChan) != ESP_OK) {
    return false;
  }

  s_sampleRate = sampleRate;
  update_hpf_coeff(sampleRate);
  audio_mic_reset_hpf();
  return true;
}

bool audio_mic_set_sample_rate(uint32_t sampleRate) {
  if (!s_rxChan || sampleRate < 8000 || sampleRate > 48000) return false;
  if (sampleRate == s_sampleRate) return true;

  if (i2s_channel_disable(s_rxChan) != ESP_OK) return false;
  i2s_std_clk_config_t clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(sampleRate);
  esp_err_t err = i2s_channel_reconfig_std_clock(s_rxChan, &clk_cfg);
  esp_err_t errEn = i2s_channel_enable(s_rxChan);
  if (err != ESP_OK || errEn != ESP_OK) return false;

  s_sampleRate = sampleRate;
  update_hpf_coeff(sampleRate);
  audio_mic_reset_hpf();
  return true;
}

uint32_t audio_mic_get_sample_rate() {
  return s_sampleRate;
}

void audio_mic_reset_hpf() {
  s_hpfPrevX = 0.0f;
  s_hpfPrevY = 0.0f;
}

size_t audio_mic_read_block(float* outMono, size_t numFrames, uint32_t timeoutMs) {
  if (!s_rxChan || !outMono || numFrames == 0) return 0;
  if (numFrames > AUDIO_MAX_BLOCK_FRAMES) numFrames = AUDIO_MAX_BLOCK_FRAMES;

  size_t bytesToRead = numFrames * sizeof(int32_t);
  size_t bytesRead = 0;
  esp_err_t err = i2s_channel_read(s_rxChan, s_rawBuf, bytesToRead, &bytesRead, pdMS_TO_TICKS(timeoutMs));
  if (err != ESP_OK || bytesRead < sizeof(int32_t)) {
    return 0;
  }

  size_t got = bytesRead / sizeof(int32_t);
  float maxAbs = 0.0f;
  constexpr float kInv24 = 1.0f / 8388608.0f; // 2^23

  for (size_t i = 0; i < got; ++i) {
    // 24 bits con signo justificados a la izquierda en palabra de 32 bits
    int32_t s24 = s_rawBuf[i] >> 8;
    float x = (float)s24 * kInv24;
    // Eliminacion de DC (HPF 1.er orden fc=20 Hz)
    float y = x - s_hpfPrevX + s_hpfR * s_hpfPrevY;
    s_hpfPrevX = x;
    s_hpfPrevY = y;

    if (y >  1.0f) y =  1.0f;
    if (y < -1.0f) y = -1.0f;
    outMono[i] = y;

    float ay = fabsf(y);
    if (ay > maxAbs) maxAbs = ay;
  }

  float dbfs = 20.0f * log10f(maxAbs + 1e-6f);
  if (dbfs < -96.0f) dbfs = -96.0f;
  float prev = s_peakDbfs;
  s_peakDbfs = (dbfs > prev) ? dbfs : (prev * 0.85f + dbfs * 0.15f);
  g_tel.micPeakDbfs = s_peakDbfs;
  return got;
}

float audio_mic_get_peak_dbfs() {
  return s_peakDbfs;
}
