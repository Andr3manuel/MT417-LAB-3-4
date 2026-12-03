#pragma once
#include <Arduino.h>
#include <stdint.h>
#include <stddef.h>

// =============================================================================
// MT417 - Laboratorio 3-4: Estado Global Compartido (Core 0 <-> Core 1)
// =============================================================================

enum AppMode : uint8_t {
  MODE_MENU = 0,
  MODE_PLAYER_SD,
  MODE_RECORD_SD,
  MODE_RECORD_RAM,
  MODE_MONITOR,
  MODE_WAVELET,
  MODE_TEST_TONE,
  MODE_CONFIG_DSP
};

enum DspFilterType : uint8_t {
  FLT_BYPASS = 0,
  FLT_FIR_LPF64,
  FLT_IIR_BUTTER_LPF,
  FLT_IIR_CHEBY_HPF,
  FLT_IIR_BANDPASS,
  FLT_IIR_NOTCH60,
  FLT_COUNT
};

enum RecFormat : uint8_t {
  REC_FMT_WAV_PCM = 0,
  REC_FMT_IMA_ADPCM = 1
};

enum WaveletType : uint8_t {
  WVL_HAAR = 0,
  WVL_DB2 = 1
};

enum WaveletSubMode : uint8_t {
  WVL_SUB_SPECTRUM = 0,
  WVL_SUB_DENOISE,
  WVL_SUB_COMPRESS,
  WVL_SUB_BENCH
};

struct AppConfig {
  volatile bool          eqEnabled        = true;
  volatile bool          recFxEnabled     = false;  // OFF por defecto (Prob. 7d / 10d limpios)
  volatile bool          preAtten6dB      = false;  // Preatenuacion opcional -6 dB + soft limiter
  volatile bool          monitorNoiseGate = true;   // Compuerta -48 dBFS anti-acople
  volatile bool          quant8BitSim     = false;  // Simulacion 8-bit para Prob. 11e (S3 sin DAC)
  volatile DspFilterType filterType       = FLT_BYPASS;
  volatile RecFormat     recFormat        = REC_FMT_WAV_PCM;
  volatile uint32_t      recSampleRate    = 22050;  // 16000, 22050 o 44100 Hz
  volatile WaveletType   waveletType      = WVL_DB2;
  volatile WaveletSubMode waveletSubMode  = WVL_SUB_SPECTRUM;
  volatile uint8_t       monitorGainPct   = 35;
  volatile bool          eqOverrideSerial = false;  // Permite fijar EQ desde CLI sin pelea con pots
};

struct AppTelemetry {
  volatile float    cpuDspPct        = 0.0f;
  volatile uint32_t i2sUnderruns     = 0;
  volatile uint32_t rxOverruns       = 0;
  volatile uint32_t sdErrors         = 0;
  volatile float    sdLatencyAvgMs   = 0.0f;
  volatile float    sdLatencyMaxMs   = 0.0f;
  volatile uint32_t lastDecodeUs     = 0;
  volatile uint32_t lastDspUs        = 0;
  volatile float    monitorLatencyMs = 0.0f;
  volatile float    micPeakDbfs      = -96.0f;
  volatile float    outPeak          = 0.0f;
  volatile float    octaveDb[6]      = {-80, -80, -80, -80, -80, -80}; // a5, d5, d4, d3, d2, d1
  volatile float    eqGainDb[3]      = {0.0f, 0.0f, 0.0f};             // Bass, Mid, Treble
  volatile uint32_t activeFs         = 22050;
  volatile bool     sdMounted        = false;
  volatile bool     psramReady       = false;
  volatile bool     ramPlaying       = false;
  volatile bool     ramPlayDenoised  = false;
  volatile float    ramPlayProgress  = 0.0f;
  volatile float    wvlLastSigma     = 0.0f;
  volatile float    wvlLastLambda    = 0.0f;
  volatile float    wvlLastRatio     = 0.0f;
  volatile float    wvlLastSnrDb     = 0.0f;
  volatile float    wvlLastKbps      = 0.0f;
};

extern volatile AppMode g_appMode;
extern AppConfig        g_cfg;
extern AppTelemetry     g_tel;

// --- API de orquestacion implementada en mt417_audio_dsp.ino ---
void app_dsp_hold_begin();
void app_dsp_hold_end();
void app_enter_mode(AppMode newMode);
bool app_start_sd_record(char* outPath, size_t outPathLen, const char* fixedPath = nullptr);
bool app_stop_sd_record(uint32_t* outBytes, uint32_t* outMs);
bool app_start_ram_record();
void app_stop_ram_record();
bool app_play_ram(bool denoised);
void app_stop_ram_play();
bool app_run_wavelet_denoise_ram();
bool app_run_wavelet_compress_ram(float quantStep, char* outPath, size_t outPathLen);
bool app_run_digital_sweep(bool withEq, bool withFilter, char* outPath, size_t outPathLen);
bool app_run_thd_capture(bool quant8Bit, char* outPath, size_t outPathLen);
bool app_apply_sample_rate(uint32_t newFs, bool reconfigMic = true);
void app_print_system_status();
