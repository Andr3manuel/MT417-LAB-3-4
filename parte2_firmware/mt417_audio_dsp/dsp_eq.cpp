#include "dsp_eq.h"
#include "app_state.h"
#include <Arduino.h>
#include <dsps_biquad.h>
#include <math.h>
#include <string.h>

struct EqBank {
  float coef[3][5]; // [0]=Low-Shelf, [1]=Peaking, [2]=High-Shelf ({b0,b1,b2,a1,a2})
};

static EqBank        s_banks[2];
static volatile int  s_activeBank  = 0;
static volatile bool s_pendingSwap = false;
static float         s_w[3][2]     = {{0, 0}, {0, 0}, {0, 0}}; // Solo Core 1

static volatile uint32_t s_fs       = 22050;
static volatile float    s_gains[3] = {0.0f, 0.0f, 0.0f};
static portMUX_TYPE      s_eqMux    = portMUX_INITIALIZER_UNLOCKED;

static constexpr float kLowShelfHz  = 200.0f;
static constexpr float kPeakingHz   = 1000.0f;
static constexpr float kEqQ         = 0.70710678f; // Equivale a S=1 en shelving (Prob. 9a)

static float high_shelf_freq_for_rate(uint32_t fs) {
  // Prob. 9b: a fs=16 kHz, 8 kHz coincide con Nyquist (w0=pi -> alpha=0, degenera).
  // Desplazamos a 6 kHz cuando fs <= 16 kHz; para 22.05/44.1 kHz se mantiene en 8 kHz.
  return (fs <= 16000) ? 6000.0f : 8000.0f;
}

static void calc_low_shelf(float f0, float Q, float dbGain, float fs, float c[5]) {
  float A = powf(10.0f, dbGain / 40.0f);
  float w0 = 2.0f * (float)M_PI * f0 / fs;
  float cw = cosf(w0);
  float sw = sinf(w0);
  float alpha = sw / (2.0f * Q);
  float twoSqrtAAlpha = 2.0f * sqrtf(A) * alpha;

  float b0 = A * ((A + 1.0f) - (A - 1.0f) * cw + twoSqrtAAlpha);
  float b1 = 2.0f * A * ((A - 1.0f) - (A + 1.0f) * cw);
  float b2 = A * ((A + 1.0f) - (A - 1.0f) * cw - twoSqrtAAlpha);
  float a0 = (A + 1.0f) + (A - 1.0f) * cw + twoSqrtAAlpha;
  float a1 = -2.0f * ((A - 1.0f) + (A + 1.0f) * cw);
  float a2 = (A + 1.0f) + (A - 1.0f) * cw - twoSqrtAAlpha;

  float invA0 = 1.0f / a0;
  c[0] = b0 * invA0;
  c[1] = b1 * invA0;
  c[2] = b2 * invA0;
  c[3] = a1 * invA0;
  c[4] = a2 * invA0;
}

static void calc_peaking(float f0, float Q, float dbGain, float fs, float c[5]) {
  float A = powf(10.0f, dbGain / 40.0f);
  float w0 = 2.0f * (float)M_PI * f0 / fs;
  float cw = cosf(w0);
  float sw = sinf(w0);
  float alpha = sw / (2.0f * Q);

  float b0 = 1.0f + alpha * A;
  float b1 = -2.0f * cw;
  float b2 = 1.0f - alpha * A;
  float a0 = 1.0f + alpha / A;
  float a1 = -2.0f * cw;
  float a2 = 1.0f - alpha / A;

  float invA0 = 1.0f / a0;
  c[0] = b0 * invA0;
  c[1] = b1 * invA0;
  c[2] = b2 * invA0;
  c[3] = a1 * invA0;
  c[4] = a2 * invA0;
}

static void calc_high_shelf(float f0, float Q, float dbGain, float fs, float c[5]) {
  float A = powf(10.0f, dbGain / 40.0f);
  float w0 = 2.0f * (float)M_PI * f0 / fs;
  float cw = cosf(w0);
  float sw = sinf(w0);
  float alpha = sw / (2.0f * Q);
  float twoSqrtAAlpha = 2.0f * sqrtf(A) * alpha;

  float b0 = A * ((A + 1.0f) + (A - 1.0f) * cw + twoSqrtAAlpha);
  float b1 = -2.0f * A * ((A - 1.0f) + (A + 1.0f) * cw);
  float b2 = A * ((A + 1.0f) + (A - 1.0f) * cw - twoSqrtAAlpha);
  float a0 = (A + 1.0f) - (A - 1.0f) * cw + twoSqrtAAlpha;
  float a1 = 2.0f * ((A - 1.0f) - (A + 1.0f) * cw);
  float a2 = (A + 1.0f) - (A - 1.0f) * cw - twoSqrtAAlpha;

  float invA0 = 1.0f / a0;
  c[0] = b0 * invA0;
  c[1] = b1 * invA0;
  c[2] = b2 * invA0;
  c[3] = a1 * invA0;
  c[4] = a2 * invA0;
}

static void compute_bank(EqBank& bank, uint32_t fs, float bassDb, float midDb, float trebleDb) {
  float fHigh = high_shelf_freq_for_rate(fs);
  calc_low_shelf(kLowShelfHz, kEqQ, bassDb, (float)fs, bank.coef[0]);
  calc_peaking(kPeakingHz, kEqQ, midDb, (float)fs, bank.coef[1]);
  calc_high_shelf(fHigh, kEqQ, trebleDb, (float)fs, bank.coef[2]);
}

void dsp_eq_init(uint32_t sampleRate) {
  s_fs = sampleRate;
  s_gains[0] = 0.0f;
  s_gains[1] = 0.0f;
  s_gains[2] = 0.0f;
  compute_bank(s_banks[0], sampleRate, 0.0f, 0.0f, 0.0f);
  compute_bank(s_banks[1], sampleRate, 0.0f, 0.0f, 0.0f);
  s_activeBank = 0;
  s_pendingSwap = false;
  memset(s_w, 0, sizeof(s_w));
}

void dsp_eq_update_gains(float bassDb, float midDb, float trebleDb) {
  if (bassDb < -12.0f) bassDb = -12.0f;
  if (bassDb >  12.0f) bassDb =  12.0f;
  if (midDb < -12.0f)  midDb  = -12.0f;
  if (midDb >  12.0f)  midDb  =  12.0f;
  if (trebleDb < -12.0f) trebleDb = -12.0f;
  if (trebleDb >  12.0f) trebleDb =  12.0f;

  // Bucle seguro: si s_fs cambia concurrentemente en otro nucleo, recalcula con la tasa nueva
  for (;;) {
    portENTER_CRITICAL(&s_eqMux);
    uint32_t fsSnap = s_fs;
    portEXIT_CRITICAL(&s_eqMux);

    EqBank tmp;
    compute_bank(tmp, fsSnap, bassDb, midDb, trebleDb);

    portENTER_CRITICAL(&s_eqMux);
    if (s_fs == fsSnap) {
      int inactive = 1 - s_activeBank;
      s_banks[inactive] = tmp;
      s_gains[0] = bassDb;
      s_gains[1] = midDb;
      s_gains[2] = trebleDb;
      g_tel.eqGainDb[0] = bassDb;
      g_tel.eqGainDb[1] = midDb;
      g_tel.eqGainDb[2] = trebleDb;
      s_pendingSwap = true;
      portEXIT_CRITICAL(&s_eqMux);
      break;
    }
    portEXIT_CRITICAL(&s_eqMux);
  }
}

void dsp_eq_set_rate(uint32_t sampleRate) {
  if (sampleRate < 8000 || sampleRate > 48000) return;
  float b, m, t;
  portENTER_CRITICAL(&s_eqMux);
  s_fs = sampleRate;
  b = s_gains[0];
  m = s_gains[1];
  t = s_gains[2];
  portEXIT_CRITICAL(&s_eqMux);
  dsp_eq_update_gains(b, m, t);
}

void dsp_eq_reset_state() {
  memset(s_w, 0, sizeof(s_w));
}

// Limitador suave: lineal hasta +/-0.85, compresion asintotica tanh hacia +/-1.0
static inline float soft_limit(float x) {
  constexpr float kKnee = 0.85f;
  constexpr float kRoom = 1.0f - kKnee; // 0.15
  if (x > kKnee) {
    return kKnee + kRoom * tanhf((x - kKnee) / kRoom);
  }
  if (x < -kKnee) {
    return -kKnee + kRoom * tanhf((x + kKnee) / kRoom);
  }
  return x;
}

void dsp_eq_process(float* buf, size_t len, bool eqEnabled, bool preAtten6dB) {
  // Conmutacion atomica de banco al inicio del bloque (Codigo 2, sin clics)
  int bankIdx;
  portENTER_CRITICAL(&s_eqMux);
  if (s_pendingSwap) {
    s_activeBank = 1 - s_activeBank;
    s_pendingSwap = false;
  }
  bankIdx = s_activeBank;
  portEXIT_CRITICAL(&s_eqMux);

  if (!eqEnabled) {
    return;
  }

  if (preAtten6dB) {
    constexpr float kMinus6dB = 0.50118723f;
    for (size_t i = 0; i < len; ++i) {
      buf[i] *= kMinus6dB;
    }
  }

  EqBank& b = s_banks[bankIdx];
  dsps_biquad_f32(buf, buf, (int)len, b.coef[0], s_w[0]);
  dsps_biquad_f32(buf, buf, (int)len, b.coef[1], s_w[1]);
  dsps_biquad_f32(buf, buf, (int)len, b.coef[2], s_w[2]);

  for (size_t i = 0; i < len; ++i) {
    buf[i] = soft_limit(buf[i]);
  }
}

float dsp_eq_eval_mag_db(float freqHz) {
  uint32_t fs = s_fs;
  if (freqHz <= 0.0f || freqHz >= 0.499f * (float)fs) return 0.0f;

  EqBank copy;
  portENTER_CRITICAL(&s_eqMux);
  copy = s_banks[s_pendingSwap ? (1 - s_activeBank) : s_activeBank];
  portEXIT_CRITICAL(&s_eqMux);

  float w = 2.0f * (float)M_PI * freqHz / (float)fs;
  float cw1 = cosf(w),  sw1 = sinf(w);
  float cw2 = cosf(2.0f * w), sw2 = sinf(2.0f * w);

  float totalDb = 0.0f;
  for (int k = 0; k < 3; ++k) {
    const float* c = copy.coef[k];
    float numRe = c[0] + c[1] * cw1 + c[2] * cw2;
    float numIm = -c[1] * sw1 - c[2] * sw2;
    float denRe = 1.0f + c[3] * cw1 + c[4] * cw2;
    float denIm = -c[3] * sw1 - c[4] * sw2;
    float mag2 = (numRe * numRe + numIm * numIm) / (denRe * denRe + denIm * denIm + 1e-18f);
    totalDb += 10.0f * log10f(mag2 + 1e-18f);
  }
  return totalDb;
}

float dsp_eq_get_high_shelf_freq() {
  return high_shelf_freq_for_rate(s_fs);
}
