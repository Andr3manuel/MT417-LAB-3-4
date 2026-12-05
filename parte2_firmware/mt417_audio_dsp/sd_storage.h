#pragma once
#include "app_state.h"
#include <Arduino.h>
#include <stddef.h>
#include <stdint.h>

// =============================================================================
// MT417 - Laboratorio 3-4 (Problema 10a y 10e)
// Gestor MicroSD sobre SPI3 (HSPI), grabacion WAV PCM / IMA ADPCM en bloques
// multiplos de 512 B con buffer circular de 256 KB en PSRAM, estadisticas de
// latencia SD y grabadora de 6 segundos en PSRAM (Original + Denoised).
// =============================================================================

enum MediaKind : uint8_t {
  MEDIA_WAV = 0,
  MEDIA_MP3 = 1,
  MEDIA_WVL = 2
};

struct MediaFileEntry {
  char      path[64];
  char      name[40];
  MediaKind kind;
  uint32_t  sizeBytes;
};

struct SdLatencyStats {
  uint32_t writeCount;
  float    avgMs;
  float    maxMs;
  uint32_t overruns;
};

bool   sd_storage_init();
bool   sd_storage_is_mounted();
void   sd_storage_poll_hotplug();
void   sd_storage_lock();
void   sd_storage_unlock();
size_t sd_storage_scan_files(MediaFileEntry* outList, size_t maxFiles);

// --- Grabacion SD con buffer circular SPSC en PSRAM (256 KB) ---
bool     sd_rec_start(RecFormat fmt, uint32_t sampleRate, char* outPath, size_t outPathLen, const char* fixedPath = nullptr);
size_t   sd_rec_push_bytes(const uint8_t* data, size_t len, uint32_t samplesAdded);
void     sd_rec_service_io();
bool     sd_rec_stop(uint32_t* outTotalBytes, uint32_t* outDurationMs);
bool     sd_rec_is_active();
uint32_t sd_rec_elapsed_ms();
float    sd_rec_ring_fill_pct();
SdLatencyStats sd_rec_get_latency_stats();

// --- Utilidades de guardado WAV directo (sweep XY, THD, denoise) ---
bool sd_storage_save_mono_wav(const char* path, const int16_t* mono, size_t frames, uint32_t sampleRate);
bool sd_storage_save_stereo_wav(const char* path, const int16_t* interleavedLR, size_t frames, uint32_t sampleRate);

// --- Grabadora de 6 s en PSRAM (Prob. 10e y comparacion A/B Prob. 13d) ---
bool           ram_rec_init();
bool           ram_rec_start(uint32_t sampleRate);
bool           ram_rec_push_samples(const float* mono, size_t count);
void           ram_rec_stop();
bool           ram_rec_is_recording();
bool           ram_rec_has_audio();
float          ram_rec_progress();
const int16_t* ram_rec_get_raw(size_t* outCount, uint32_t* outRate);
int16_t*       ram_rec_get_proc_buf();
void           ram_rec_set_proc_valid(bool valid);
bool           ram_rec_has_proc();
