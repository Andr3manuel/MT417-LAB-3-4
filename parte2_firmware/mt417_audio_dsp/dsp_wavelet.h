#pragma once
#include "app_state.h"
#include <stddef.h>
#include <stdint.h>

// =============================================================================
// MT417 - Laboratorio 3-4 (Problema 13: Investigacion Wavelets en ESP32-S3)
// DWT/IDWT por lifting (Haar y Daubechies-4 db2, J=5 niveles, N=1024 muestras),
// referencia por convolucion, energia por octava en tiempo real, denoising
// Donoho-Johnstone con OLA 50% Hann y compresor wavelet (.wvl) con RLE.
// =============================================================================

static constexpr size_t  WVL_FRAME_LEN = 1024;
static constexpr uint8_t WVL_LEVELS    = 5;

struct WvlFileHeader {
  char     magic[4];      // "WVL1"
  uint32_t sampleRate;
  uint32_t totalSamples;
  uint16_t frameLen;      // 1024
  uint8_t  levels;        // 5
  uint8_t  waveletType;   // 0=Haar, 1=db2
  float    quantStep;
};

struct WvlCompStats {
  uint32_t rawBytes;
  uint32_t compBytes;
  float    bitrateKbps;
  float    ratio;
  float    snrDb;
};

void dsp_wavelet_forward_lifting(float* data, size_t n, uint8_t levels, WaveletType type);
void dsp_wavelet_inverse_lifting(float* data, size_t n, uint8_t levels, WaveletType type);
void dsp_wavelet_forward_conv(const float* in, float* out, size_t n, uint8_t levels, WaveletType type);

// Acumula audio reproducido y actualiza g_tel.octaveDb[0..5] (a5, d5, d4, d3, d2, d1)
void dsp_wavelet_reset_spectrum();
void dsp_wavelet_feed_spectrum(const float* samples, size_t len, WaveletType type);

// Denoising Donoho-Johnstone (OLA 50% Hann) sobre buffer PCM16
bool dsp_wavelet_denoise_buffer(const int16_t* srcPcm, int16_t* dstPcm,
                                size_t totalSamples, WaveletType type,
                                float* outSigmaEst, float* outLambda);

// Compresor wavelet -> archivo .wvl en microSD (y evaluacion SNR/tasa)
bool dsp_wavelet_compress_to_file(const int16_t* srcPcm, size_t totalSamples,
                                  uint32_t sampleRate, WaveletType type,
                                  float quantStep, const char* path,
                                  WvlCompStats* stats);

// Decodificador de una trama RLE .wvl de 1024 muestras para audio_player
bool dsp_wavelet_decode_frame(const uint8_t* payload, size_t payloadBytes,
                              float quantStep, WaveletType type,
                              int16_t* outPcm1024);

// Verificacion de reconstruccion perfecta y ciclos lifting vs convolucion
void dsp_wavelet_run_benchmark();
