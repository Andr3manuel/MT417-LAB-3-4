#include "dsp_wavelet.h"
#include <Arduino.h>
#include <SD.h>
#include <esp_cpu.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

static constexpr float kSqrt2   = 1.4142135623730951f;
static constexpr float kInvSq2  = 0.7071067811865475f;
static constexpr float kSqrt3   = 1.7320508075688772f;
static constexpr float kDbC1    = kSqrt3 * 0.25f;                // sqrt(3)/4
static constexpr float kDbC2    = (kSqrt3 - 2.0f) * 0.25f;       // (sqrt(3)-2)/4
static constexpr float kDbScaleS = (kSqrt3 - 1.0f) / kSqrt2;     // ~0.51763809
static constexpr float kDbScaleD = (kSqrt3 + 1.0f) / kSqrt2;     // ~1.93185165

// Coeficientes ortonormales db2 para referencia por convolucion
static const float kDb2Lo[4] = {
    (1.0f + kSqrt3) / (4.0f * kSqrt2),
    (3.0f + kSqrt3) / (4.0f * kSqrt2),
    (3.0f - kSqrt3) / (4.0f * kSqrt2),
    (1.0f - kSqrt3) / (4.0f * kSqrt2)
};
static const float kDb2Hi[4] = {
     kDb2Lo[3],
    -kDb2Lo[2],
     kDb2Lo[1],
    -kDb2Lo[0]
};

// Buffers de trabajo estaticos para lifting sin asignacion dinamica en tiempo real
static float s_liftS[WVL_FRAME_LEN / 2];
static float s_liftD[WVL_FRAME_LEN / 2];

// Acumulador de espectro en tiempo real (Core 1)
static float  s_specAccum[WVL_FRAME_LEN];
static size_t s_specPos = 0;

static void haar_fwd_step(float* data, size_t n) {
  size_t m = n >> 1;
  for (size_t i = 0; i < m; ++i) {
    float even = data[2 * i];
    float odd  = data[2 * i + 1];
    float d = odd - even;
    float s = even + 0.5f * d;
    s_liftS[i] = s * kSqrt2;
    s_liftD[i] = d * kInvSq2;
  }
  memcpy(data,     s_liftS, m * sizeof(float));
  memcpy(data + m, s_liftD, m * sizeof(float));
}

static void haar_inv_step(float* data, size_t n) {
  size_t m = n >> 1;
  for (size_t i = 0; i < m; ++i) {
    float s = data[i] * kInvSq2;
    float d = data[m + i] * kSqrt2;
    float even = s - 0.5f * d;
    float odd  = even + d;
    s_liftS[i] = even;
    s_liftD[i] = odd;
  }
  for (size_t i = 0; i < m; ++i) {
    data[2 * i]     = s_liftS[i];
    data[2 * i + 1] = s_liftD[i];
  }
}

static void db2_fwd_step(float* data, size_t n) {
  size_t m = n >> 1;
  // Split + Update 1
  for (size_t i = 0; i < m; ++i) {
    float d = data[2 * i + 1];
    s_liftD[i] = d;
    s_liftS[i] = data[2 * i] + kSqrt3 * d;
  }
  // Predict (frontera periodica para reconstruccion perfecta exacta)
  s_liftD[0] -= kDbC1 * s_liftS[0] + kDbC2 * s_liftS[m - 1];
  for (size_t i = 1; i < m; ++i) {
    s_liftD[i] -= kDbC1 * s_liftS[i] + kDbC2 * s_liftS[i - 1];
  }
  // Update 2
  for (size_t i = 0; i < m - 1; ++i) {
    s_liftS[i] -= s_liftD[i + 1];
  }
  s_liftS[m - 1] -= s_liftD[0];
  // Normalizacion ortonormal
  for (size_t i = 0; i < m; ++i) {
    data[i]     = s_liftS[i] * kDbScaleS;
    data[m + i] = s_liftD[i] * kDbScaleD;
  }
}

static void db2_inv_step(float* data, size_t n) {
  size_t m = n >> 1;
  // Inversa normalizacion (kDbScaleS * kDbScaleD == 1.0)
  for (size_t i = 0; i < m; ++i) {
    s_liftS[i] = data[i] * kDbScaleD;
    s_liftD[i] = data[m + i] * kDbScaleS;
  }
  // Inversa Update 2
  for (size_t i = 0; i < m - 1; ++i) {
    s_liftS[i] += s_liftD[i + 1];
  }
  s_liftS[m - 1] += s_liftD[0];
  // Inversa Predict
  s_liftD[0] += kDbC1 * s_liftS[0] + kDbC2 * s_liftS[m - 1];
  for (size_t i = 1; i < m; ++i) {
    s_liftD[i] += kDbC1 * s_liftS[i] + kDbC2 * s_liftS[i - 1];
  }
  // Inversa Update 1 + Merge
  for (size_t i = 0; i < m; ++i) {
    float d = s_liftD[i];
    data[2 * i]     = s_liftS[i] - kSqrt3 * d;
    data[2 * i + 1] = d;
  }
}

void dsp_wavelet_forward_lifting(float* data, size_t n, uint8_t levels, WaveletType type) {
  if (!data || n < 2 || n > WVL_FRAME_LEN) return;
  size_t cur = n;
  for (uint8_t lv = 0; lv < levels && cur >= 2; ++lv) {
    if (type == WVL_HAAR) haar_fwd_step(data, cur);
    else                  db2_fwd_step(data, cur);
    cur >>= 1;
  }
}

void dsp_wavelet_inverse_lifting(float* data, size_t n, uint8_t levels, WaveletType type) {
  if (!data || n < 2 || n > WVL_FRAME_LEN) return;
  size_t sizes[10];
  uint8_t actualLevels = 0;
  size_t cur = n;
  while (actualLevels < levels && cur >= 2 && actualLevels < 10) {
    sizes[actualLevels++] = cur;
    cur >>= 1;
  }
  for (int lv = (int)actualLevels - 1; lv >= 0; --lv) {
    if (type == WVL_HAAR) haar_inv_step(data, sizes[lv]);
    else                  db2_inv_step(data, sizes[lv]);
  }
}

void dsp_wavelet_forward_conv(const float* in, float* out, size_t n, uint8_t levels, WaveletType type) {
  if (!in || !out || n < 2 || n > WVL_FRAME_LEN) return;
  memcpy(out, in, n * sizeof(float));
  static float tmp[WVL_FRAME_LEN];

  size_t cur = n;
  for (uint8_t lv = 0; lv < levels && cur >= 2; ++lv) {
    size_t m = cur >> 1;
    if (type == WVL_HAAR) {
      for (size_t i = 0; i < m; ++i) {
        float x0 = out[2 * i];
        float x1 = out[2 * i + 1];
        tmp[i]     = (x0 + x1) * kInvSq2;
        tmp[m + i] = (x1 - x0) * kInvSq2;
      }
    } else {
      for (size_t i = 0; i < m; ++i) {
        size_t base = 2 * i;
        float x0 = out[base];
        float x1 = out[(base + 1) % cur];
        float x2 = out[(base + 2) % cur];
        float x3 = out[(base + 3) % cur];
        tmp[i]     = kDb2Lo[0]*x0 + kDb2Lo[1]*x1 + kDb2Lo[2]*x2 + kDb2Lo[3]*x3;
        tmp[m + i] = kDb2Hi[0]*x0 + kDb2Hi[1]*x1 + kDb2Hi[2]*x2 + kDb2Hi[3]*x3;
      }
    }
    memcpy(out, tmp, cur * sizeof(float));
    cur >>= 1;
  }
}

void dsp_wavelet_reset_spectrum() {
  s_specPos = 0;
  for (int i = 0; i < 6; ++i) {
    g_tel.octaveDb[i] = -80.0f;
  }
}

void dsp_wavelet_feed_spectrum(const float* samples, size_t len, WaveletType type) {
  if (!samples || len == 0) return;
  size_t idx = 0;
  while (idx < len) {
    size_t copy = WVL_FRAME_LEN - s_specPos;
    if (copy > (len - idx)) copy = len - idx;
    memcpy(s_specAccum + s_specPos, samples + idx, copy * sizeof(float));
    s_specPos += copy;
    idx += copy;

    if (s_specPos >= WVL_FRAME_LEN) {
      s_specPos = 0;
      static float frame[WVL_FRAME_LEN];
      memcpy(frame, s_specAccum, sizeof(frame));
      dsp_wavelet_forward_lifting(frame, WVL_FRAME_LEN, WVL_LEVELS, type);

      // Subbandas para N=1024, J=5:
      // [0] a5: 0..31   (32)   | [1] d5: 32..63   (32)
      // [2] d4: 64..127 (64)   | [3] d3: 128..255 (128)
      // [4] d2: 256..511 (256) | [5] d1: 512..1023 (512)
      const size_t starts[6] = {0, 32, 64, 128, 256, 512};
      const size_t counts[6] = {32, 32, 64, 128, 256, 512};
      for (int b = 0; b < 6; ++b) {
        float e = 0.0f;
        for (size_t k = 0; k < counts[b]; ++k) {
          float v = frame[starts[b] + k];
          e += v * v;
        }
        float rms = sqrtf(e / (float)WVL_FRAME_LEN + 1e-12f);
        float db = 20.0f * log10f(rms + 1e-6f);
        if (db < -80.0f) db = -80.0f;
        if (db > 0.0f)   db = 0.0f;
        // Suavizado rapido de visualizacion
        float prev = g_tel.octaveDb[b];
        g_tel.octaveDb[b] = (db > prev) ? (0.65f * db + 0.35f * prev)
                                        : (0.25f * db + 0.75f * prev);
      }
    }
  }
}

static int cmp_float_asc(const void* a, const void* b) {
  float fa = *(const float*)a;
  float fb = *(const float*)b;
  return (fa > fb) - (fa < fb);
}

static inline float soft_thresh(float v, float lambda) {
  if (v > lambda)  return v - lambda;
  if (v < -lambda) return v + lambda;
  return 0.0f;
}

bool dsp_wavelet_denoise_buffer(const int16_t* srcPcm, int16_t* dstPcm,
                                size_t totalSamples, WaveletType type,
                                float* outSigmaEst, float* outLambda) {
  if (!srcPcm || !dstPcm || totalSamples < WVL_FRAME_LEN) return false;

  // Buffers temporales (OLA 50% con ventana Hann: suma exacta = 1.0 en todo el interior)
  float* accum = (float*)ps_malloc(totalSamples * sizeof(float));
  float* wsum  = (float*)ps_malloc(totalSamples * sizeof(float));
  if (!accum || !wsum) {
    if (accum) free(accum);
    if (wsum)  free(wsum);
    return false;
  }
  memset(accum, 0, totalSamples * sizeof(float));
  memset(wsum,  0, totalSamples * sizeof(float));

  static float hann[WVL_FRAME_LEN];
  static bool hannInit = false;
  if (!hannInit) {
    for (size_t i = 0; i < WVL_FRAME_LEN; ++i) {
      hann[i] = 0.5f * (1.0f - cosf(2.0f * (float)M_PI * (float)i / (float)WVL_FRAME_LEN));
    }
    hannInit = true;
  }

  static float frame[WVL_FRAME_LEN];
  static float absD1[WVL_FRAME_LEN / 2];

  const size_t hop = WVL_FRAME_LEN / 2; // 512
  const float sqrt2LnN = sqrtf(2.0f * logf((float)WVL_FRAME_LEN));
  double sigmaSum = 0.0, lambdaSum = 0.0;
  size_t frameCount = 0;

  for (size_t start = 0; start < totalSamples; start += hop) {
    for (size_t i = 0; i < WVL_FRAME_LEN; ++i) {
      size_t idx = start + i;
      frame[i] = (idx < totalSamples) ? ((float)srcPcm[idx] / 32768.0f) : 0.0f;
    }

    dsp_wavelet_forward_lifting(frame, WVL_FRAME_LEN, WVL_LEVELS, type);

    // Estimacion insesgada de ruido Donoho-Johnstone sobre detalle d1 (indices 512..1023)
    constexpr size_t d1Len = WVL_FRAME_LEN / 2;
    for (size_t i = 0; i < d1Len; ++i) {
      absD1[i] = fabsf(frame[d1Len + i]);
    }
    qsort(absD1, d1Len, sizeof(float), cmp_float_asc);
    float mad = 0.5f * (absD1[d1Len / 2 - 1] + absD1[d1Len / 2]);
    float sigma = mad / 0.6745f;
    float lambda = sigma * sqrt2LnN;
    sigmaSum += sigma;
    lambdaSum += lambda;
    frameCount++;

    // Umbralado suave sobre todos los detalles d1..d5 (indices 32..1023), conservando a5 (0..31)
    size_t approxLen = WVL_FRAME_LEN >> WVL_LEVELS; // 32
    for (size_t i = approxLen; i < WVL_FRAME_LEN; ++i) {
      frame[i] = soft_thresh(frame[i], lambda);
    }

    dsp_wavelet_inverse_lifting(frame, WVL_FRAME_LEN, WVL_LEVELS, type);

    // Sintesis OLA 50% con ventana Hann (elimina artefactos de borde de trama)
    for (size_t i = 0; i < WVL_FRAME_LEN && (start + i) < totalSamples; ++i) {
      accum[start + i] += frame[i] * hann[i];
      wsum[start + i]  += hann[i];
    }
  }

  for (size_t i = 0; i < totalSamples; ++i) {
    float v = (wsum[i] > 1e-4f) ? (accum[i] / wsum[i]) : accum[i];
    if (v >  1.0f) v =  1.0f;
    if (v < -1.0f) v = -1.0f;
    dstPcm[i] = (int16_t)(v * 32767.0f);
  }

  free(accum);
  free(wsum);

  float avgSigma  = (frameCount > 0) ? (float)(sigmaSum / (double)frameCount) : 0.0f;
  float avgLambda = (frameCount > 0) ? (float)(lambdaSum / (double)frameCount) : 0.0f;
  if (outSigmaEst) *outSigmaEst = avgSigma;
  if (outLambda)   *outLambda   = avgLambda;
  g_tel.wvlLastSigma  = avgSigma;
  g_tel.wvlLastLambda = avgLambda;
  return true;
}

static size_t rle_encode_coeffs(const int16_t* q, size_t n, uint8_t* out, size_t maxOut) {
  size_t pos = 0;
  size_t i = 0;
  while (i < n) {
    if (q[i] == 0) {
      uint8_t run = 0;
      while (i < n && q[i] == 0 && run < 127) {
        run++;
        i++;
      }
      if (pos + 1 > maxOut) return 0;
      out[pos++] = (uint8_t)(0x80u | run);
    } else if (q[i] >= -63 && q[i] <= 63) {
      if (pos + 1 > maxOut) return 0;
      out[pos++] = (uint8_t)(q[i] + 64); // 1..127
      i++;
    } else {
      if (pos + 3 > maxOut) return 0;
      out[pos++] = 0x00;
      out[pos++] = (uint8_t)(q[i] & 0xFF);
      out[pos++] = (uint8_t)((q[i] >> 8) & 0xFF);
      i++;
    }
  }
  return pos;
}

static bool rle_decode_coeffs(const uint8_t* in, size_t inLen, int16_t* qOut, size_t n) {
  size_t pos = 0;
  size_t k = 0;
  while (pos < inLen && k < n) {
    uint8_t tag = in[pos++];
    if (tag & 0x80u) {
      uint8_t run = tag & 0x7Fu;
      for (uint8_t r = 0; r < run && k < n; ++r) {
        qOut[k++] = 0;
      }
    } else if (tag == 0x00u) {
      if (pos + 2 > inLen) return false;
      int16_t v = (int16_t)((uint16_t)in[pos] | ((uint16_t)in[pos + 1] << 8));
      pos += 2;
      qOut[k++] = v;
    } else {
      qOut[k++] = (int16_t)((int)tag - 64);
    }
  }
  while (k < n) qOut[k++] = 0;
  return true;
}

bool dsp_wavelet_compress_to_file(const int16_t* srcPcm, size_t totalSamples,
                                  uint32_t sampleRate, WaveletType type,
                                  float quantStep, const char* path,
                                  WvlCompStats* stats) {
  if (!srcPcm || totalSamples == 0 || !path || quantStep < 1e-4f) return false;

  File f = SD.open(path, FILE_WRITE);
  if (!f) return false;

  WvlFileHeader hdr;
  memcpy(hdr.magic, "WVL1", 4);
  hdr.sampleRate   = sampleRate;
  hdr.totalSamples = (uint32_t)totalSamples;
  hdr.frameLen     = (uint16_t)WVL_FRAME_LEN;
  hdr.levels       = WVL_LEVELS;
  hdr.waveletType  = (uint8_t)type;
  hdr.quantStep    = quantStep;
  f.write((const uint8_t*)&hdr, sizeof(hdr));

  static float   frame[WVL_FRAME_LEN];
  static int16_t qbuf[WVL_FRAME_LEN];
  static uint8_t payload[WVL_FRAME_LEN * 3];

  uint32_t compBytes = sizeof(hdr);
  double sigPow = 0.0, errPow = 0.0;
  float invQ = 1.0f / quantStep;
  float deadzone = quantStep * 0.65f; // Umbralado ligero en detalles

  for (size_t start = 0; start < totalSamples; start += WVL_FRAME_LEN) {
    size_t valid = totalSamples - start;
    if (valid > WVL_FRAME_LEN) valid = WVL_FRAME_LEN;

    for (size_t i = 0; i < WVL_FRAME_LEN; ++i) {
      frame[i] = (i < valid) ? ((float)srcPcm[start + i] / 32768.0f) : 0.0f;
    }

    dsp_wavelet_forward_lifting(frame, WVL_FRAME_LEN, WVL_LEVELS, type);

    size_t approxLen = WVL_FRAME_LEN >> WVL_LEVELS;
    for (size_t i = 0; i < WVL_FRAME_LEN; ++i) {
      float v = frame[i];
      if (i >= approxLen && fabsf(v) < deadzone) {
        qbuf[i] = 0;
      } else {
        int32_t qi = (int32_t)lroundf(v * invQ);
        if (qi > 32767) qi = 32767;
        if (qi < -32768) qi = -32768;
        qbuf[i] = (int16_t)qi;
      }
    }

    size_t encLen = rle_encode_coeffs(qbuf, WVL_FRAME_LEN, payload, sizeof(payload));
    if (encLen == 0) {
      f.close();
      return false;
    }

    uint16_t len16 = (uint16_t)encLen;
    f.write((const uint8_t*)&len16, sizeof(len16));
    f.write(payload, encLen);
    compBytes += 2 + (uint32_t)encLen;

    // Reconstruir localmente para calcular SNR exacta tasa-distorsion
    for (size_t i = 0; i < WVL_FRAME_LEN; ++i) {
      frame[i] = (float)qbuf[i] * quantStep;
    }
    dsp_wavelet_inverse_lifting(frame, WVL_FRAME_LEN, WVL_LEVELS, type);
    for (size_t i = 0; i < valid; ++i) {
      double orig = (double)srcPcm[start + i] / 32768.0;
      double rec  = (double)frame[i];
      if (rec >  1.0) rec =  1.0;
      if (rec < -1.0) rec = -1.0;
      double e = orig - rec;
      sigPow += orig * orig;
      errPow += e * e;
    }
  }
  f.close();

  uint32_t rawBytes = (uint32_t)(totalSamples * sizeof(int16_t));
  float durSec = (float)totalSamples / (float)sampleRate;
  float kbps   = (durSec > 0.0f) ? ((float)compBytes * 8.0f / (durSec * 1000.0f)) : 0.0f;
  float ratio  = (compBytes > 0) ? ((float)rawBytes / (float)compBytes) : 1.0f;
  float snrDb  = (float)(10.0 * log10((sigPow + 1e-12) / (errPow + 1e-12)));

  g_tel.wvlLastRatio = ratio;
  g_tel.wvlLastSnrDb = snrDb;
  g_tel.wvlLastKbps  = kbps;

  if (stats) {
    stats->rawBytes    = rawBytes;
    stats->compBytes   = compBytes;
    stats->bitrateKbps = kbps;
    stats->ratio       = ratio;
    stats->snrDb       = snrDb;
  }
  return true;
}

bool dsp_wavelet_decode_frame(const uint8_t* payload, size_t payloadBytes,
                              float quantStep, WaveletType type,
                              int16_t* outPcm1024) {
  if (!payload || !outPcm1024) return false;
  static int16_t qbuf[WVL_FRAME_LEN];
  static float   frame[WVL_FRAME_LEN];

  if (!rle_decode_coeffs(payload, payloadBytes, qbuf, WVL_FRAME_LEN)) {
    return false;
  }
  for (size_t i = 0; i < WVL_FRAME_LEN; ++i) {
    frame[i] = (float)qbuf[i] * quantStep;
  }
  dsp_wavelet_inverse_lifting(frame, WVL_FRAME_LEN, WVL_LEVELS, type);
  for (size_t i = 0; i < WVL_FRAME_LEN; ++i) {
    float v = frame[i];
    if (v >  1.0f) v =  1.0f;
    if (v < -1.0f) v = -1.0f;
    outPcm1024[i] = (int16_t)(v * 32767.0f);
  }
  return true;
}

void dsp_wavelet_run_benchmark() {
  app_dsp_hold_begin();
  static float orig[WVL_FRAME_LEN];
  static float work[WVL_FRAME_LEN];
  static float convOut[WVL_FRAME_LEN];

  for (size_t i = 0; i < WVL_FRAME_LEN; ++i) {
    float t = (float)i / 16000.0f;
    orig[i] = 0.5f * sinf(2.0f * (float)M_PI * 440.0f * t) +
              0.25f * sinf(2.0f * (float)M_PI * 2800.0f * t) +
              ((i == 300 || i == 700) ? 0.4f : 0.0f);
  }

  Serial.println("=== BENCHMARK WAVELET DWT/IDWT (Prob. 13b, N=1024, J=5) ===");
  const WaveletType types[2] = {WVL_HAAR, WVL_DB2};
  const char* names[2] = {"Haar", "db2 (Daubechies-4)"};

  constexpr int kRuns = 100;
  for (int t = 0; t < 2; ++t) {
    // Verificar reconstruccion perfecta
    memcpy(work, orig, sizeof(orig));
    dsp_wavelet_forward_lifting(work, WVL_FRAME_LEN, WVL_LEVELS, types[t]);
    dsp_wavelet_inverse_lifting(work, WVL_FRAME_LEN, WVL_LEVELS, types[t]);

    double mse = 0.0, maxErr = 0.0;
    for (size_t i = 0; i < WVL_FRAME_LEN; ++i) {
      double e = fabs((double)orig[i] - (double)work[i]);
      mse += e * e;
      if (e > maxErr) maxErr = e;
    }
    mse /= (double)WVL_FRAME_LEN;

    // Medir ciclos lifting (forward)
    uint32_t c0 = esp_cpu_get_cycle_count();
    for (int r = 0; r < kRuns; ++r) {
      memcpy(work, orig, sizeof(orig));
      dsp_wavelet_forward_lifting(work, WVL_FRAME_LEN, WVL_LEVELS, types[t]);
    }
    uint32_t cycLiftFwd = (esp_cpu_get_cycle_count() - c0) / kRuns;

    // Medir ciclos lifting (inverse)
    uint32_t c1 = esp_cpu_get_cycle_count();
    for (int r = 0; r < kRuns; ++r) {
      dsp_wavelet_inverse_lifting(work, WVL_FRAME_LEN, WVL_LEVELS, types[t]);
    }
    uint32_t cycLiftInv = (esp_cpu_get_cycle_count() - c1) / kRuns;

    // Medir ciclos convolucion (forward)
    uint32_t c2 = esp_cpu_get_cycle_count();
    for (int r = 0; r < kRuns; ++r) {
      dsp_wavelet_forward_conv(orig, convOut, WVL_FRAME_LEN, WVL_LEVELS, types[t]);
    }
    uint32_t cycConvFwd = (esp_cpu_get_cycle_count() - c2) / kRuns;

    Serial.printf("[%s] Reconstruccion: MSE=%.3e | maxErr=%.3e\n", names[t], mse, maxErr);
    Serial.printf("  Lifting Fwd : %lu ciclos/trama (%.1f ciclos/m, %.1f us @ 240MHz)\n",
                  (unsigned long)cycLiftFwd, (float)cycLiftFwd / 1024.0f, (float)cycLiftFwd / 240.0f);
    Serial.printf("  Lifting Inv : %lu ciclos/trama (%.1f ciclos/m)\n",
                  (unsigned long)cycLiftInv, (float)cycLiftInv / 1024.0f);
    Serial.printf("  Conv Fwd    : %lu ciclos/trama (%.1f ciclos/m) -> Speedup %.2fx\n",
                  (unsigned long)cycConvFwd, (float)cycConvFwd / 1024.0f,
                  (float)cycConvFwd / (float)(cycLiftFwd + 1));
  }
  app_dsp_hold_end();
}
