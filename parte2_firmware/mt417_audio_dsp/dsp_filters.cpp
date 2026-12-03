#include "dsp_filters.h"
#include "filter_coeffs.h"
#include <Arduino.h>
#include <dsps_biquad.h>
#include <dsps_fir.h>
#include <esp_cpu.h>
#include <math.h>
#include <string.h>

// Estados y arreglos alineados a 16 bytes (exigencia de dsps_fir_f32_aes3 en ESP32-S3)
alignas(16) static float s_firDelay[FIR_LPF64_TAPS + 4];
static fir_f32_t s_firInst;

// Coeficientes biquad activos {b0, b1, b2, a1, a2} y linea de retardo w[2]
// Convencion esp-dsp: H(z) = (b0 + b1*z^-1 + b2*z^-2) / (1 + a1*z^-1 + a2*z^-2)
static float s_iirCoeffs[FLT_COUNT][5];
static float s_iirState[2] = {0.0f, 0.0f};

static volatile uint32_t      s_sampleRate   = 22050;
static volatile DspFilterType s_activeType   = FLT_BYPASS;
static volatile bool          s_resetPending = true;
static portMUX_TYPE           s_fltMux       = portMUX_INITIALIZER_UNLOCKED;

static float* select_fir_table(uint32_t fs) {
  if (fs <= 18000) return kFirLpf64_16k;
  if (fs <= 32000) return kFirLpf64_22k;
  return kFirLpf64_44k;
}

static void design_butterworth_lpf(float fc, float fs, float coef[5]) {
  if (fc > 0.45f * fs) fc = 0.45f * fs;
  float K = tanf((float)M_PI * fc / fs);
  constexpr float Q = 0.70710678f;
  float norm = 1.0f / (1.0f + K / Q + K * K);
  float b0 = K * K * norm;
  coef[0] = b0;
  coef[1] = 2.0f * b0;
  coef[2] = b0;
  coef[3] = 2.0f * (K * K - 1.0f) * norm;
  coef[4] = (1.0f - K / Q + K * K) * norm;
}

// Chebyshev Tipo I paso-alto de 2.o orden (rizado en banda de paso = 1.0 dB)
// Prototipo analogico pasa-bajo normalizado -> transformacion s -> wc/s -> bilineal
static void design_chebyshev_hpf(float fc, float fs, float rippleDb, float coef[5]) {
  if (fc > 0.45f * fs) fc = 0.45f * fs;
  float eps = sqrtf(powf(10.0f, rippleDb / 10.0f) - 1.0f);
  float gamma = 0.5f * asinhf(1.0f / eps);
  // Polos pasa-bajo normalizados: p = -sigma +- j*omega_p
  float sigma  = sinhf(gamma) * 0.70710678f;
  float omegap = coshf(gamma) * 0.70710678f;
  float p2     = sigma * sigma + omegap * omegap; // |p|^2
  float twoSig = 2.0f * sigma;
  // Ganancia DC/HF en banda de paso de orden par Chebyshev: 1 / sqrt(1 + eps^2)
  float gPass  = 1.0f / sqrtf(1.0f + eps * eps);

  // Transformacion LP -> HP (s -> K/s) y bilineal:
  // H_HP(s) = gPass * s^2 / (s^2 + (2*sigma/p2)*K*s + (1/p2)*K^2)
  // Sustituyendo s = (1 - z^-1)/(1 + z^-1) con K = tan(pi*fc/fs):
  float K  = tanf((float)M_PI * fc / fs);
  float c1 = (twoSig / p2) * K;
  float c0 = (1.0f / p2) * K * K;

  float a0 = 1.0f + c1 + c0;
  float a1 = 2.0f * (c0 - 1.0f);
  float a2 = 1.0f - c1 + c0;
  float invA0 = 1.0f / a0;

  coef[0] = gPass * invA0;
  coef[1] = -2.0f * gPass * invA0;
  coef[2] = gPass * invA0;
  coef[3] = a1 * invA0;
  coef[4] = a2 * invA0;
}

static void design_bandpass(float f0, float Q, float fs, float coef[5]) {
  if (f0 > 0.45f * fs) f0 = 0.45f * fs;
  float w0 = 2.0f * (float)M_PI * f0 / fs;
  float cw = cosf(w0);
  float sw = sinf(w0);
  float alpha = sw / (2.0f * Q);
  float invA0 = 1.0f / (1.0f + alpha);
  coef[0] = alpha * invA0;
  coef[1] = 0.0f;
  coef[2] = -alpha * invA0;
  coef[3] = (-2.0f * cw) * invA0;
  coef[4] = (1.0f - alpha) * invA0;
}

static void design_notch(float f0, float Q, float fs, float coef[5]) {
  if (f0 > 0.45f * fs) f0 = 0.45f * fs;
  float w0 = 2.0f * (float)M_PI * f0 / fs;
  float cw = cosf(w0);
  float sw = sinf(w0);
  float alpha = sw / (2.0f * Q);
  float invA0 = 1.0f / (1.0f + alpha);
  coef[0] = 1.0f * invA0;
  coef[1] = (-2.0f * cw) * invA0;
  coef[2] = 1.0f * invA0;
  coef[3] = (-2.0f * cw) * invA0;
  coef[4] = (1.0f - alpha) * invA0;
}

static void rebuild_all_coeffs(uint32_t fs) {
  float cButter[5], cCheby[5], cBp[5], cNotch[5];
  design_butterworth_lpf(4000.0f, (float)fs, cButter);
  design_chebyshev_hpf(300.0f, (float)fs, 1.0f, cCheby);
  design_bandpass(1000.0f, 1.5f, (float)fs, cBp);
  design_notch(60.0f, 10.0f, (float)fs, cNotch);

  portENTER_CRITICAL(&s_fltMux);
  s_sampleRate = fs;
  memcpy(s_iirCoeffs[FLT_IIR_BUTTER_LPF], cButter, sizeof(cButter));
  memcpy(s_iirCoeffs[FLT_IIR_CHEBY_HPF],  cCheby,  sizeof(cCheby));
  memcpy(s_iirCoeffs[FLT_IIR_BANDPASS],   cBp,     sizeof(cBp));
  memcpy(s_iirCoeffs[FLT_IIR_NOTCH60],    cNotch,  sizeof(cNotch));
  s_resetPending = true;
  portEXIT_CRITICAL(&s_fltMux);
}

void dsp_filters_init(uint32_t sampleRate) {
  memset(s_iirCoeffs, 0, sizeof(s_iirCoeffs));
  s_iirCoeffs[FLT_BYPASS][0] = 1.0f;
  memset(s_firDelay, 0, sizeof(s_firDelay));
  dsps_fir_init_f32(&s_firInst, select_fir_table(sampleRate), s_firDelay, FIR_LPF64_TAPS);
  rebuild_all_coeffs(sampleRate);
}

void dsp_filters_set_rate(uint32_t sampleRate) {
  if (sampleRate < 8000 || sampleRate > 48000) return;
  if (sampleRate == s_sampleRate) return;
  rebuild_all_coeffs(sampleRate);
}

void dsp_filters_set_type(DspFilterType type) {
  if (type >= FLT_COUNT) type = FLT_BYPASS;
  if (type == s_activeType) return;
  portENTER_CRITICAL(&s_fltMux);
  s_activeType = type;
  s_resetPending = true;
  portEXIT_CRITICAL(&s_fltMux);
}

void dsp_filters_reset_state() {
  portENTER_CRITICAL(&s_fltMux);
  s_resetPending = true;
  portEXIT_CRITICAL(&s_fltMux);
}

void dsp_filters_process(const float* in, float* out, size_t len) {
  DspFilterType type;
  bool doReset;
  uint32_t fs;
  float coef[5];

  portENTER_CRITICAL(&s_fltMux);
  type    = s_activeType;
  doReset = s_resetPending;
  fs      = s_sampleRate;
  s_resetPending = false;
  if (type > FLT_FIR_LPF64 && type < FLT_COUNT) {
    memcpy(coef, s_iirCoeffs[type], sizeof(coef));
  }
  portEXIT_CRITICAL(&s_fltMux);

  // Reinicio de estados exclusivo en Core 1 (cero colisiones con Core 0)
  if (doReset) {
    s_iirState[0] = 0.0f;
    s_iirState[1] = 0.0f;
    memset(s_firDelay, 0, sizeof(s_firDelay));
    dsps_fir_init_f32(&s_firInst, select_fir_table(fs), s_firDelay, FIR_LPF64_TAPS);
  }

  if (type == FLT_BYPASS) {
    if (out != in) memcpy(out, in, len * sizeof(float));
    return;
  }
  if (type == FLT_FIR_LPF64) {
    dsps_fir_f32(&s_firInst, in, out, (int)len);
    return;
  }
  dsps_biquad_f32(in, out, (int)len, coef, s_iirState);
}

void dsp_filters_benchmark() {
  constexpr int N = 512;
  constexpr int kRuns = 200;
  alignas(16) static float x[N];
  alignas(16) static float yOpt[N];
  alignas(16) static float yAnsi[N];
  alignas(16) static float delayOpt[FIR_LPF64_TAPS + 4];
  alignas(16) static float delayAnsi[FIR_LPF64_TAPS + 4];

  for (int i = 0; i < N; ++i) {
    x[i] = 0.5f * sinf(2.0f * (float)M_PI * 1000.0f * i / 16000.0f) +
           0.3f * sinf(2.0f * (float)M_PI * 6000.0f * i / 16000.0f);
  }

  fir_f32_t firOpt, firAnsi;
  memset(delayOpt, 0, sizeof(delayOpt));
  memset(delayAnsi, 0, sizeof(delayAnsi));
  dsps_fir_init_f32(&firOpt, kFirLpf64_16k, delayOpt, FIR_LPF64_TAPS);
  dsps_fir_init_f32(&firAnsi, kFirLpf64_16k, delayAnsi, FIR_LPF64_TAPS);

  uint32_t c0 = esp_cpu_get_cycle_count();
  for (int r = 0; r < kRuns; ++r) {
    dsps_fir_f32(&firOpt, x, yOpt, N);
  }
  uint32_t cycFirOpt = esp_cpu_get_cycle_count() - c0;

  uint32_t c1 = esp_cpu_get_cycle_count();
  for (int r = 0; r < kRuns; ++r) {
    dsps_fir_f32_ansi(&firAnsi, x, yAnsi, N);
  }
  uint32_t cycFirAnsi = esp_cpu_get_cycle_count() - c1;

  float firMaxDiff = 0.0f;
  for (int i = 0; i < N; ++i) {
    float d = fabsf(yOpt[i] - yAnsi[i]);
    if (d > firMaxDiff) firMaxDiff = d;
  }

  float coefButter[5];
  memcpy(coefButter, kButterLpf2_16k, sizeof(coefButter));
  float wOpt[2] = {0, 0}, wAnsi[2] = {0, 0};

  uint32_t c2 = esp_cpu_get_cycle_count();
  for (int r = 0; r < kRuns; ++r) {
    dsps_biquad_f32(x, yOpt, N, coefButter, wOpt);
  }
  uint32_t cycIirOpt = esp_cpu_get_cycle_count() - c2;

  uint32_t c3 = esp_cpu_get_cycle_count();
  for (int r = 0; r < kRuns; ++r) {
    dsps_biquad_f32_ansi(x, yAnsi, N, coefButter, wAnsi);
  }
  uint32_t cycIirAnsi = esp_cpu_get_cycle_count() - c3;

  float iirMaxDiff = 0.0f;
  for (int i = 0; i < N; ++i) {
    float d = fabsf(yOpt[i] - yAnsi[i]);
    if (d > iirMaxDiff) iirMaxDiff = d;
  }

  float denom = (float)(kRuns * N);
  Serial.println("=== BENCHMARK FILTROS ESP-DSP (Prob. 8e) ===");
  Serial.printf("FIR N=64 (68 taps) opt  : %6.2f ciclos/muestra\n", cycFirOpt / denom);
  Serial.printf("FIR N=64 (68 taps) ansi : %6.2f ciclos/muestra (speedup %.2fx, maxDiff=%.2e)\n",
                cycFirAnsi / denom, (float)cycFirAnsi / (float)(cycFirOpt + 1), firMaxDiff);
  Serial.printf("IIR Biquad Butter2 opt  : %6.2f ciclos/muestra\n", cycIirOpt / denom);
  Serial.printf("IIR Biquad Butter2 ansi : %6.2f ciclos/muestra (speedup %.2fx, maxDiff=%.2e)\n",
                cycIirAnsi / denom, (float)cycIirAnsi / (float)(cycIirOpt + 1), iirMaxDiff);
}

const char* dsp_filter_name(DspFilterType type) {
  switch (type) {
    case FLT_BYPASS:         return "Bypass";
    case FLT_FIR_LPF64:      return "FIR LPF 4k";
    case FLT_IIR_BUTTER_LPF: return "Butter LPF";
    case FLT_IIR_CHEBY_HPF:  return "Cheby HPF";
    case FLT_IIR_BANDPASS:   return "Bandpass 1k";
    case FLT_IIR_NOTCH60:    return "Notch 60Hz";
    default:                 return "Bypass";
  }
}
