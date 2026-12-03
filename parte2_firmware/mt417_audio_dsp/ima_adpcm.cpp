#include "ima_adpcm.h"
#include <Arduino.h>
#include <esp_cpu.h>
#include <math.h>
#include <string.h>

static const int8_t kImaIndexTable[16] = {
    -1, -1, -1, -1, 2, 4, 6, 8,
    -1, -1, -1, -1, 2, 4, 6, 8
};

static const int16_t kImaStepTable[89] = {
    7, 8, 9, 10, 11, 12, 13, 14, 16, 17,
    19, 21, 23, 25, 28, 31, 34, 37, 41, 45,
    50, 55, 60, 66, 73, 80, 88, 97, 107, 118,
    130, 143, 157, 173, 190, 209, 230, 253, 279, 307,
    337, 371, 408, 449, 494, 544, 598, 658, 724, 796,
    876, 963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066,
    2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428, 4871, 5358,
    5894, 6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899,
    15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767
};

static inline int32_t clamp_s16(int32_t v) {
  if (v > 32767) return 32767;
  if (v < -32768) return -32768;
  return v;
}

static inline int8_t clamp_idx(int32_t idx) {
  if (idx < 0) return 0;
  if (idx > 88) return 88;
  return (int8_t)idx;
}

static inline uint8_t encode_nibble(int16_t sample, int32_t& predictor, int8_t& stepIndex) {
  int32_t step = kImaStepTable[stepIndex];
  int32_t diff = (int32_t)sample - predictor;
  uint8_t sign = 0;
  if (diff < 0) {
    sign = 8;
    diff = -diff;
  }

  uint8_t code = 0;
  int32_t vpdiff = step >> 3;
  if (diff >= step) {
    code |= 4;
    diff -= step;
    vpdiff += step;
  }
  step >>= 1;
  if (diff >= step) {
    code |= 2;
    diff -= step;
    vpdiff += step;
  }
  step >>= 1;
  if (diff >= step) {
    code |= 1;
    vpdiff += step;
  }

  predictor = clamp_s16(sign ? (predictor - vpdiff) : (predictor + vpdiff));
  uint8_t nibble = code | sign;
  stepIndex = clamp_idx((int32_t)stepIndex + kImaIndexTable[nibble]);
  return nibble;
}

static inline int16_t decode_nibble(uint8_t nibble, int32_t& predictor, int8_t& stepIndex) {
  int32_t step = kImaStepTable[stepIndex];
  int32_t vpdiff = step >> 3;
  if (nibble & 4) vpdiff += step;
  if (nibble & 2) vpdiff += (step >> 1);
  if (nibble & 1) vpdiff += (step >> 2);

  predictor = clamp_s16((nibble & 8) ? (predictor - vpdiff) : (predictor + vpdiff));
  stepIndex = clamp_idx((int32_t)stepIndex + kImaIndexTable[nibble & 0x0F]);
  return (int16_t)predictor;
}

void ima_adpcm_init(ImaAdpcmState* st) {
  if (!st) return;
  st->predictor = 0;
  st->stepIndex = 0;
}

size_t ima_adpcm_encode_block(const int16_t* pcmIn, size_t numSamples,
                              uint8_t* blockOut, ImaAdpcmState* st) {
  if (!pcmIn || !blockOut || !st || numSamples == 0) return 0;

  int32_t predictor = pcmIn[0];
  int8_t  stepIndex = clamp_idx(st->stepIndex);

  // Cabecera de bloque de 4 bytes: int16 predictor LE, uint8 stepIndex, uint8 reserved=0
  int16_t pred16 = (int16_t)predictor;
  blockOut[0] = (uint8_t)(pred16 & 0xFF);
  blockOut[1] = (uint8_t)((pred16 >> 8) & 0xFF);
  blockOut[2] = (uint8_t)stepIndex;
  blockOut[3] = 0;

  size_t outPos = IMA_HEADER_BYTES;
  for (size_t pair = 0; pair < IMA_DATA_BYTES; ++pair) {
    size_t i0 = 1 + 2 * pair;
    size_t i1 = i0 + 1;
    int16_t s0 = (i0 < numSamples) ? pcmIn[i0] : (int16_t)predictor;
    uint8_t n0 = encode_nibble(s0, predictor, stepIndex);
    int16_t s1 = (i1 < numSamples) ? pcmIn[i1] : (int16_t)predictor;
    uint8_t n1 = encode_nibble(s1, predictor, stepIndex);
    // Nibble bajo primero (LSN first) conforme a Microsoft WAVE 0x0011
    blockOut[outPos++] = (uint8_t)((n0 & 0x0F) | ((n1 & 0x0F) << 4));
  }

  st->predictor = predictor;
  st->stepIndex = stepIndex;
  return IMA_BLOCK_ALIGN;
}

size_t ima_adpcm_decode_block(const uint8_t* blockIn, size_t blockBytes, int16_t* pcmOut) {
  if (!blockIn || !pcmOut || blockBytes < IMA_HEADER_BYTES) return 0;

  int16_t pred16 = (int16_t)((uint16_t)blockIn[0] | ((uint16_t)blockIn[1] << 8));
  int32_t predictor = (int32_t)pred16;
  int8_t  stepIndex = clamp_idx(blockIn[2]);

  size_t dataBytes = blockBytes - IMA_HEADER_BYTES;
  if (dataBytes > IMA_DATA_BYTES) dataBytes = IMA_DATA_BYTES;

  size_t k = 0;
  pcmOut[k++] = pred16;
  for (size_t i = 0; i < dataBytes; ++i) {
    uint8_t b = blockIn[IMA_HEADER_BYTES + i];
    pcmOut[k++] = decode_nibble(b & 0x0F, predictor, stepIndex);
    pcmOut[k++] = decode_nibble((b >> 4) & 0x0F, predictor, stepIndex);
  }
  return k;
}

void ima_adpcm_run_benchmark() {
  static int16_t s_src[IMA_SAMPLES_PER_BLOCK];
  static int16_t s_rec[IMA_SAMPLES_PER_BLOCK];
  static uint8_t s_blk[IMA_BLOCK_ALIGN];

  const float fs = 22050.0f;
  for (size_t i = 0; i < IMA_SAMPLES_PER_BLOCK; ++i) {
    float t = (float)i / fs;
    float s = 0.55f * sinf(2.0f * (float)M_PI * 300.0f * t) +
              0.30f * sinf(2.0f * (float)M_PI * 900.0f * t);
    s_src[i] = (int16_t)(s * 28000.0f);
  }

  ImaAdpcmState st;
  ima_adpcm_init(&st);

  constexpr int kRuns = 200;
  uint32_t c0 = esp_cpu_get_cycle_count();
  for (int r = 0; r < kRuns; ++r) {
    st.stepIndex = 0;
    ima_adpcm_encode_block(s_src, IMA_SAMPLES_PER_BLOCK, s_blk, &st);
  }
  uint32_t encCycles = esp_cpu_get_cycle_count() - c0;

  uint32_t c1 = esp_cpu_get_cycle_count();
  for (int r = 0; r < kRuns; ++r) {
    ima_adpcm_decode_block(s_blk, IMA_BLOCK_ALIGN, s_rec);
  }
  uint32_t decCycles = esp_cpu_get_cycle_count() - c1;

  double sigPow = 0.0, errPow = 0.0;
  for (size_t i = 0; i < IMA_SAMPLES_PER_BLOCK; ++i) {
    double x = (double)s_src[i];
    double e = x - (double)s_rec[i];
    sigPow += x * x;
    errPow += e * e;
  }
  double snrDb = 10.0 * log10((sigPow + 1e-12) / (errPow + 1e-12));

  float encCps = (float)encCycles / (float)(kRuns * IMA_SAMPLES_PER_BLOCK);
  float decCps = (float)decCycles / (float)(kRuns * IMA_SAMPLES_PER_BLOCK);
  float ratio = (float)(IMA_SAMPLES_PER_BLOCK * 2) / (float)IMA_BLOCK_ALIGN;

  Serial.println("=== BENCHMARK IMA ADPCM (Prob. 10c/10d) ===");
  Serial.printf("nBlockAlign=%u B | Muestras/bloque=%u | Razon=%.4f:1\n",
                (unsigned)IMA_BLOCK_ALIGN, (unsigned)IMA_SAMPLES_PER_BLOCK, ratio);
  Serial.printf("Encode: %.2f ciclos/muestra | Decode: %.2f ciclos/muestra\n", encCps, decCps);
  Serial.printf("SNR reconstruccion (tono compuesto 300+900 Hz @ 22.05k): %.2f dB\n", snrDb);
}
