#include "sd_storage.h"
#include "ima_adpcm.h"
#include "pinout_config.h"
#include <SD.h>
#include <SPI.h>
#include <atomic>
#include <driver/gpio.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <stdio.h>
#include <string.h>
#include "ui_display.h"

static SPIClass          s_spiSd(HSPI);
static SemaphoreHandle_t s_sdMutex    = nullptr;
static SemaphoreHandle_t s_recIoMutex = nullptr;
static volatile bool     s_sdMounted  = false;

// --- Buffer circular SPSC en PSRAM (Core 1 escribe -> Core 0 drena a SD en 512 B) ---
static uint8_t*            s_recRing    = nullptr;
static size_t              s_recRingCap = 0;
static std::atomic<size_t> s_ringHead{0}; // Escrito por productor (Core 1) con release
static std::atomic<size_t> s_ringTail{0}; // Escrito por consumidor (Core 0) con release

static File              s_recFile;
static volatile bool     s_recActive       = false;
static volatile bool     s_recClosing      = false;
static RecFormat         s_recFmt          = REC_FMT_WAV_PCM;
static uint32_t          s_recSampleRate   = DEFAULT_REC_SAMPLE_RATE;
static uint32_t          s_recStartMs      = 0;
static volatile uint32_t s_recDataBytes    = 0;
static volatile uint32_t s_recTotalSamples = 0;
static uint32_t          s_recWriteCount   = 0;
static double            s_recLatencySumUs = 0.0;
static float             s_recLatencyMaxMs = 0.0f;
static uint8_t           s_sdChunkBuf[4096]; // Multiplo exacto de 512 B

// --- Grabadora 6 s en PSRAM (Original + Procesado Wavelet Denoise) ---
static constexpr size_t  kMaxRamSamples = 44100u * RAM_REC_SECONDS;
static int16_t*          s_ramRawBuf    = nullptr;
static int16_t*          s_ramProcBuf   = nullptr;
static volatile size_t   s_ramTarget    = 0;
static volatile size_t   s_ramPos       = 0;
static volatile uint32_t s_ramRate      = DEFAULT_REC_SAMPLE_RATE;
static volatile bool     s_ramRecording = false;
static volatile bool     s_ramHasAudio  = false;
static volatile bool     s_ramHasProc   = false;

static void write_u16_le(uint8_t* p, uint16_t v) {
  p[0] = (uint8_t)(v & 0xFF);
  p[1] = (uint8_t)((v >> 8) & 0xFF);
}

static void write_u32_le(uint8_t* p, uint32_t v) {
  p[0] = (uint8_t)(v & 0xFF);
  p[1] = (uint8_t)((v >> 8) & 0xFF);
  p[2] = (uint8_t)((v >> 16) & 0xFF);
  p[3] = (uint8_t)((v >> 24) & 0xFF);
}

static void build_pcm_wav_header(uint8_t hdr[44], uint32_t sampleRate, uint16_t channels, uint32_t dataBytes) {
  memcpy(hdr + 0, "RIFF", 4);
  write_u32_le(hdr + 4, 36 + dataBytes);
  memcpy(hdr + 8, "WAVE", 4);
  memcpy(hdr + 12, "fmt ", 4);
  write_u32_le(hdr + 16, 16);
  write_u16_le(hdr + 20, 1); // PCM
  write_u16_le(hdr + 22, channels);
  write_u32_le(hdr + 24, sampleRate);
  write_u32_le(hdr + 28, sampleRate * channels * 2);
  write_u16_le(hdr + 32, channels * 2);
  write_u16_le(hdr + 34, 16);
  memcpy(hdr + 36, "data", 4);
  write_u32_le(hdr + 40, dataBytes);
}

static void build_adpcm_wav_header(uint8_t hdr[60], uint32_t sampleRate, uint32_t dataBytes, uint32_t totalSamples) {
  uint32_t avgBps = (uint32_t)(((uint64_t)sampleRate * IMA_BLOCK_ALIGN) / IMA_SAMPLES_PER_BLOCK);
  memcpy(hdr + 0, "RIFF", 4);
  write_u32_le(hdr + 4, 52 + dataBytes);
  memcpy(hdr + 8, "WAVE", 4);
  // fmt chunk (20 bytes body)
  memcpy(hdr + 12, "fmt ", 4);
  write_u32_le(hdr + 16, 20);
  write_u16_le(hdr + 20, 0x0011); // WAVE_FORMAT_IMA_ADPCM
  write_u16_le(hdr + 22, 1);      // mono
  write_u32_le(hdr + 24, sampleRate);
  write_u32_le(hdr + 28, avgBps);
  write_u16_le(hdr + 32, (uint16_t)IMA_BLOCK_ALIGN);       // 256
  write_u16_le(hdr + 34, 4);                               // 4 bits/muestra
  write_u16_le(hdr + 36, 2);                               // cbSize
  write_u16_le(hdr + 38, (uint16_t)IMA_SAMPLES_PER_BLOCK); // 505
  // fact chunk (12 bytes)
  memcpy(hdr + 40, "fact", 4);
  write_u32_le(hdr + 44, 4);
  write_u32_le(hdr + 48, totalSamples);
  // data chunk header (8 bytes)
  memcpy(hdr + 52, "data", 4);
  write_u32_le(hdr + 56, dataBytes);
}

void sd_storage_lock() {
  if (s_sdMutex) xSemaphoreTakeRecursive(s_sdMutex, portMAX_DELAY);
}

void sd_storage_unlock() {
  if (s_sdMutex) xSemaphoreGiveRecursive(s_sdMutex);
}

// Sonda SPI ultra-rapida (< 2.5 ms sin tarjeta) para detectar insercion fisica via CMD0
static bool sd_fast_probe_cmd0() {
  gpio_pullup_en((gpio_num_t)PIN_SD_MISO);
  s_spiSd.beginTransaction(SPISettings(400000, MSBFIRST, SPI_MODE0));
  digitalWrite(PIN_SD_CS, HIGH);
  for (int i = 0; i < 10; ++i) {
    s_spiSd.transfer(0xFF);
  }

  bool found = false;
  for (int attempt = 0; attempt < 2 && !found; ++attempt) {
    digitalWrite(PIN_SD_CS, LOW);
    s_spiSd.transfer(0xFF);
    static const uint8_t cmd0[6] = {0x40, 0x00, 0x00, 0x00, 0x00, 0x95};
    for (int i = 0; i < 6; ++i) s_spiSd.transfer(cmd0[i]);
    for (int i = 0; i < 10; ++i) {
      uint8_t r = s_spiSd.transfer(0xFF);
      if ((r & 0x80u) == 0) {
        if (r == 0x01u) found = true;
        break;
      }
    }
    digitalWrite(PIN_SD_CS, HIGH);
    s_spiSd.transfer(0xFF);
    if (!found && attempt == 0) delay(2);
  }

  s_spiSd.endTransaction();
  return found;
}

// Sonda no destructiva (< 0.1 ms) para verificar que la tarjeta montada sigue presente
static bool sd_fast_check_alive() {
  gpio_pullup_en((gpio_num_t)PIN_SD_MISO);
  s_spiSd.beginTransaction(SPISettings(4000000, MSBFIRST, SPI_MODE0));
  digitalWrite(PIN_SD_CS, LOW);
  s_spiSd.transfer(0xFF);
  // CMD58 (READ_OCR) con CRC7 exacto (0xFD): si la tarjeta sigue montada responde R1=0x00 + 4B OCR
  static const uint8_t cmd58[6] = {0x7A, 0x00, 0x00, 0x00, 0x00, 0xFD};
  for (int i = 0; i < 6; ++i) s_spiSd.transfer(cmd58[i]);

  uint8_t r1 = 0xFF;
  for (int i = 0; i < 8; ++i) {
    r1 = s_spiSd.transfer(0xFF);
    if ((r1 & 0x80u) == 0) break;
  }
  uint8_t ocr[4] = {0, 0, 0, 0};
  if (r1 == 0x00u) {
    for (int i = 0; i < 4; ++i) ocr[i] = s_spiSd.transfer(0xFF);
  }
  digitalWrite(PIN_SD_CS, HIGH);
  s_spiSd.transfer(0xFF);
  s_spiSd.endTransaction();

  return (r1 == 0x00u) && ((ocr[1] != 0) || (ocr[2] != 0));
}

bool sd_storage_init() {
  if (!s_sdMutex) {
    s_sdMutex = xSemaphoreCreateRecursiveMutex();
  }
  if (!s_recIoMutex) {
    s_recIoMutex = xSemaphoreCreateMutex();
  }

  // Reservar buffer circular de grabacion en PSRAM (256 KB)
  if (!s_recRing) {
    s_recRing = (uint8_t*)ps_malloc(SD_REC_RING_BYTES);
    if (s_recRing) {
      s_recRingCap = SD_REC_RING_BYTES;
    } else {
      // Respaldo reducido en SRAM si PSRAM no estuviera habilitada en IDE
      s_recRing = (uint8_t*)malloc(32768);
      s_recRingCap = s_recRing ? 32768 : 0;
    }
  }

  sd_storage_lock();
  pinMode(PIN_SD_CS, OUTPUT);
  digitalWrite(PIN_SD_CS, HIGH);
  s_spiSd.begin(PIN_SD_SCK, PIN_SD_MISO, PIN_SD_MOSI, PIN_SD_CS);
  gpio_pullup_en((gpio_num_t)PIN_SD_MISO);

  bool ok = false;
  if (sd_fast_probe_cmd0()) {
    ok = SD.begin(PIN_SD_CS, s_spiSd, SD_SPI_HZ);
    if (ok && !SD.exists("/rec")) {
      SD.mkdir("/rec");
    }
  }
  s_sdMounted = ok;
  g_tel.sdMounted = ok;
  sd_storage_unlock();
  return ok;
}

void sd_storage_poll_hotplug() {
  if (!s_sdMutex || s_recActive) return;
  if (xSemaphoreTakeRecursive(s_sdMutex, 0) != pdTRUE) return;

  if (s_sdMounted) {
    // Reintentar una vez tras 3 ms ante cualquier glitch transitorio antes de desmontar
    bool alive = sd_fast_check_alive();
    if (!alive) {
      delay(3);
      alive = sd_fast_check_alive();
    }
    if (!alive) {
      SD.end();
      s_sdMounted     = false;
      g_tel.sdMounted = false;
      ui_display_notify_sd_changed();
      Serial.println("[SD] Tarjeta retirada (hot-unplug)");
    }
  } else {
    if (sd_fast_probe_cmd0()) {
      bool ok = SD.begin(PIN_SD_CS, s_spiSd, SD_SPI_HZ);
      if (ok) {
        if (!SD.exists("/rec")) SD.mkdir("/rec");
        s_sdMounted     = true;
        g_tel.sdMounted = true;
        ui_display_notify_sd_changed();
        Serial.println("[SD] Tarjeta detectada y montada en vivo (hot-plug)");
      } else {
        SD.end();
      }
    }
  }

  xSemaphoreGiveRecursive(s_sdMutex);
}

bool sd_storage_is_mounted() {
  return s_sdMounted;
}

static bool classify_ext(const char* name, MediaKind& kindOut) {
  size_t len = strlen(name);
  if (len < 5) return false;
  const char* ext = name + len - 4;
  if (strcasecmp(ext, ".wav") == 0) { kindOut = MEDIA_WAV; return true; }
  if (strcasecmp(ext, ".mp3") == 0) { kindOut = MEDIA_MP3; return true; }
  if (strcasecmp(ext, ".wvl") == 0) { kindOut = MEDIA_WVL; return true; }
  return false;
}

static void scan_dir(const char* dirPath, MediaFileEntry* outList, size_t maxFiles, size_t& count) {
  File dir = SD.open(dirPath);
  if (!dir || !dir.isDirectory()) {
    if (dir) dir.close();
    return;
  }

  File entry = dir.openNextFile();
  while (entry && count < maxFiles) {
    if (!entry.isDirectory()) {
      const char* rawName = entry.name();
      // Extraer basename limpio
      const char* base = strrchr(rawName, '/');
      base = base ? (base + 1) : rawName;
      MediaKind k;
      if (base[0] != '.' && base[0] != '_' && classify_ext(base, k)) {
        MediaFileEntry& dst = outList[count];
        if (strcmp(dirPath, "/") == 0) {
          snprintf(dst.path, sizeof(dst.path), "/%s", base);
        } else {
          snprintf(dst.path, sizeof(dst.path), "%s/%s", dirPath, base);
        }
        strncpy(dst.name, base, sizeof(dst.name) - 1);
        dst.name[sizeof(dst.name) - 1] = '\0';
        dst.kind      = k;
        dst.sizeBytes = (uint32_t)entry.size();
        count++;
      }
    }
    entry.close();
    entry = dir.openNextFile();
  }
  dir.close();
}

size_t sd_storage_scan_files(MediaFileEntry* outList, size_t maxFiles) {
  if (!s_sdMounted || !outList || maxFiles == 0) return 0;
  size_t count = 0;
  sd_storage_lock();
  File root = SD.open("/");
  if (!root || !root.isDirectory()) {
    if (root) root.close();
    // La tarjeta fue extraida antes del siguiente ciclo de hot-plug
    SD.end();
    s_sdMounted     = false;
    g_tel.sdMounted = false;
    sd_storage_unlock();
    return 0;
  }
  root.close();
  scan_dir("/", outList, maxFiles, count);
  scan_dir("/rec", outList, maxFiles, count);
  sd_storage_unlock();
  return count;
}

static size_t ring_used() {
  size_t h = s_ringHead.load(std::memory_order_acquire);
  size_t t = s_ringTail.load(std::memory_order_acquire);
  return (h >= t) ? (h - t) : (s_recRingCap - t + h);
}

static size_t ring_free() {
  if (s_recRingCap == 0) return 0;
  return (s_recRingCap - 1) - ring_used();
}

static bool next_rec_path(RecFormat fmt, char* buf, size_t len) {
  const char* prefix = (fmt == REC_FMT_IMA_ADPCM) ? "/rec/ADP_" : "/rec/REC_";
  for (int idx = 1; idx <= 999; ++idx) {
    snprintf(buf, len, "%s%03d.wav", prefix, idx);
    if (!SD.exists(buf)) return true;
  }
  snprintf(buf, len, "%s999.wav", prefix);
  return true;
}

bool sd_rec_start(RecFormat fmt, uint32_t sampleRate, char* outPath, size_t outPathLen, const char* fixedPath) {
  if (!s_sdMounted || !s_recRing || s_recActive) return false;

  char path[64];
  sd_storage_lock();
  if (fixedPath && fixedPath[0] == '/') {
    strncpy(path, fixedPath, sizeof(path) - 1);
    path[sizeof(path) - 1] = '\0';
    if (SD.exists(path)) SD.remove(path);
  } else {
    next_rec_path(fmt, path, sizeof(path));
  }

  s_recFile = SD.open(path, FILE_WRITE);
  if (!s_recFile) {
    g_tel.sdErrors = g_tel.sdErrors + 1;
    sd_storage_unlock();
    return false;
  }

  if (fmt == REC_FMT_WAV_PCM) {
    uint8_t hdr[44];
    build_pcm_wav_header(hdr, sampleRate, 1, 0);
    s_recFile.write(hdr, sizeof(hdr));
  } else {
    uint8_t hdr[60];
    build_adpcm_wav_header(hdr, sampleRate, 0, 0);
    s_recFile.write(hdr, sizeof(hdr));
  }
  sd_storage_unlock();

  s_ringHead.store(0, std::memory_order_relaxed);
  s_ringTail.store(0, std::memory_order_relaxed);
  s_recFmt          = fmt;
  s_recSampleRate   = sampleRate;
  s_recDataBytes    = 0;
  s_recTotalSamples = 0;
  s_recWriteCount   = 0;
  s_recLatencySumUs = 0.0;
  s_recLatencyMaxMs = 0.0f;
  s_recStartMs      = millis();
  s_recClosing      = false;
  g_tel.sdLatencyAvgMs = 0.0f;
  g_tel.sdLatencyMaxMs = 0.0f;
  s_recActive       = true;

  if (outPath && outPathLen > 0) {
    strncpy(outPath, path, outPathLen - 1);
    outPath[outPathLen - 1] = '\0';
  }
  return true;
}

size_t sd_rec_push_bytes(const uint8_t* data, size_t len, uint32_t samplesAdded) {
  if (!s_recActive || s_recClosing || !data || len == 0 || !s_recRing) return 0;
  if (ring_free() < len) {
    g_tel.rxOverruns = g_tel.rxOverruns + 1;
    return 0;
  }

  size_t h = s_ringHead.load(std::memory_order_relaxed);
  size_t first = s_recRingCap - h;
  if (first >= len) {
    memcpy(s_recRing + h, data, len);
    h = (h + len) % s_recRingCap;
  } else {
    memcpy(s_recRing + h, data, first);
    memcpy(s_recRing, data + first, len - first);
    h = len - first;
  }
  s_ringHead.store(h, std::memory_order_release);
  s_recTotalSamples = s_recTotalSamples + samplesAdded;
  return len;
}

static size_t pop_ring(uint8_t* dst, size_t maxBytes) {
  size_t avail = ring_used();
  if (avail == 0) return 0;
  size_t toRead = (avail < maxBytes) ? avail : maxBytes;
  size_t t = s_ringTail.load(std::memory_order_relaxed);
  size_t first = s_recRingCap - t;
  if (first >= toRead) {
    memcpy(dst, s_recRing + t, toRead);
    t = (t + toRead) % s_recRingCap;
  } else {
    memcpy(dst, s_recRing + t, first);
    memcpy(dst + first, s_recRing, toRead - first);
    t = toRead - first;
  }
  s_ringTail.store(t, std::memory_order_release);
  return toRead;
}

static void write_chunk_measured(const uint8_t* buf, size_t len) {
  if (len == 0) return;
  int64_t t0 = esp_timer_get_time();
  sd_storage_lock();
  size_t w = s_recFile.write(buf, len);
  sd_storage_unlock();
  int64_t dtUs = esp_timer_get_time() - t0;

  if (w != len) {
    g_tel.sdErrors = g_tel.sdErrors + 1;
  }
  s_recDataBytes = s_recDataBytes + (uint32_t)w;
  s_recWriteCount++;
  s_recLatencySumUs += (double)dtUs;
  float dtMs = (float)dtUs * 0.001f;
  if (dtMs > s_recLatencyMaxMs) s_recLatencyMaxMs = dtMs;
  g_tel.sdLatencyAvgMs = (float)(s_recLatencySumUs / (double)s_recWriteCount) * 0.001f;
  g_tel.sdLatencyMaxMs = s_recLatencyMaxMs;
}

void sd_rec_service_io() {
  if (!s_recActive || s_recClosing || !s_recIoMutex) return;
  if (xSemaphoreTake(s_recIoMutex, 0) != pdTRUE) return;
  if (s_recActive && !s_recClosing) {
    // Escribir en bloques multiplos exactos de 512 bytes (Prob. 10a)
    size_t avail = ring_used();
    if (avail >= 512) {
      size_t chunk = (avail > sizeof(s_sdChunkBuf)) ? sizeof(s_sdChunkBuf) : (avail & ~((size_t)511));
      if (chunk >= 512) {
        size_t got = pop_ring(s_sdChunkBuf, chunk);
        write_chunk_measured(s_sdChunkBuf, got);
      }
    }
  }
  xSemaphoreGive(s_recIoMutex);
}

bool sd_rec_stop(uint32_t* outTotalBytes, uint32_t* outDurationMs) {
  if (!s_recActive) return false;
  s_recClosing = true;

  // Serializar contra task_sd_io (sd_rec_service_io) con mutex dedicado
  if (s_recIoMutex) xSemaphoreTake(s_recIoMutex, portMAX_DELAY);

  // Vaciar bytes remanentes del buffer circular
  while (ring_used() > 0) {
    size_t got = pop_ring(s_sdChunkBuf, sizeof(s_sdChunkBuf));
    write_chunk_measured(s_sdChunkBuf, got);
  }

  // Actualizar cabecera RIFF/WAV al inicio del archivo
  sd_storage_lock();
  s_recFile.seek(0);
  if (s_recFmt == REC_FMT_WAV_PCM) {
    uint8_t hdr[44];
    build_pcm_wav_header(hdr, s_recSampleRate, 1, s_recDataBytes);
    s_recFile.write(hdr, sizeof(hdr));
  } else {
    uint8_t hdr[60];
    build_adpcm_wav_header(hdr, s_recSampleRate, s_recDataBytes, s_recTotalSamples);
    s_recFile.write(hdr, sizeof(hdr));
  }
  s_recFile.flush();
  s_recFile.close();
  sd_storage_unlock();

  uint32_t durMs = millis() - s_recStartMs;
  uint32_t totBytes = s_recDataBytes + ((s_recFmt == REC_FMT_WAV_PCM) ? 44u : 60u);
  s_recActive  = false;
  s_recClosing = false;

  if (s_recIoMutex) xSemaphoreGive(s_recIoMutex);

  if (outTotalBytes) *outTotalBytes = totBytes;
  if (outDurationMs) *outDurationMs = durMs;
  return true;
}

bool sd_rec_is_active() { return s_recActive; }

uint32_t sd_rec_elapsed_ms() {
  return s_recActive ? (millis() - s_recStartMs) : 0;
}

float sd_rec_ring_fill_pct() {
  if (s_recRingCap == 0) return 0.0f;
  return 100.0f * (float)ring_used() / (float)s_recRingCap;
}

SdLatencyStats sd_rec_get_latency_stats() {
  SdLatencyStats st;
  st.writeCount = s_recWriteCount;
  st.avgMs      = (s_recWriteCount > 0) ? (float)(s_recLatencySumUs / (double)s_recWriteCount) * 0.001f : 0.0f;
  st.maxMs      = s_recLatencyMaxMs;
  st.overruns   = g_tel.rxOverruns;
  return st;
}

bool sd_storage_save_mono_wav(const char* path, const int16_t* mono, size_t frames, uint32_t sampleRate) {
  if (!s_sdMounted || !path || !mono || frames == 0) return false;
  sd_storage_lock();
  if (SD.exists(path)) SD.remove(path);
  File f = SD.open(path, FILE_WRITE);
  if (!f) {
    g_tel.sdErrors = g_tel.sdErrors + 1;
    sd_storage_unlock();
    return false;
  }
  uint32_t dataBytes = (uint32_t)(frames * sizeof(int16_t));
  uint8_t hdr[44];
  build_pcm_wav_header(hdr, sampleRate, 1, dataBytes);
  f.write(hdr, sizeof(hdr));
  const uint8_t* ptr = (const uint8_t*)mono;
  size_t rem = dataBytes;
  while (rem > 0) {
    size_t step = (rem > 4096) ? 4096 : rem;
    f.write(ptr, step);
    ptr += step;
    rem -= step;
  }
  f.close();
  sd_storage_unlock();
  return true;
}

bool sd_storage_save_stereo_wav(const char* path, const int16_t* interleavedLR, size_t frames, uint32_t sampleRate) {
  if (!s_sdMounted || !path || !interleavedLR || frames == 0) return false;
  sd_storage_lock();
  if (SD.exists(path)) SD.remove(path);
  File f = SD.open(path, FILE_WRITE);
  if (!f) {
    g_tel.sdErrors = g_tel.sdErrors + 1;
    sd_storage_unlock();
    return false;
  }
  uint32_t dataBytes = (uint32_t)(frames * 2 * sizeof(int16_t));
  uint8_t hdr[44];
  build_pcm_wav_header(hdr, sampleRate, 2, dataBytes);
  f.write(hdr, sizeof(hdr));
  const uint8_t* ptr = (const uint8_t*)interleavedLR;
  size_t rem = dataBytes;
  while (rem > 0) {
    size_t step = (rem > 4096) ? 4096 : rem;
    f.write(ptr, step);
    ptr += step;
    rem -= step;
  }
  f.close();
  sd_storage_unlock();
  return true;
}

// =============================================================================
// Grabadora 6 s en PSRAM (Problema 10e + Comparacion A/B Wavelet Prob. 13d)
// =============================================================================

bool ram_rec_init() {
  if (!s_ramRawBuf)  s_ramRawBuf  = (int16_t*)ps_malloc(kMaxRamSamples * sizeof(int16_t));
  if (!s_ramProcBuf) s_ramProcBuf = (int16_t*)ps_malloc(kMaxRamSamples * sizeof(int16_t));
  bool ok = (s_ramRawBuf != nullptr && s_ramProcBuf != nullptr);
  g_tel.psramReady = ok;
  return ok;
}

bool ram_rec_start(uint32_t sampleRate) {
  if (!s_ramRawBuf) return false;
  size_t target = (size_t)sampleRate * RAM_REC_SECONDS;
  if (target > kMaxRamSamples) target = kMaxRamSamples;
  s_ramRate      = sampleRate;
  s_ramTarget    = target;
  s_ramPos       = 0;
  s_ramHasAudio  = false;
  s_ramHasProc   = false;
  s_ramRecording = true;
  return true;
}

bool ram_rec_push_samples(const float* mono, size_t count) {
  if (!s_ramRecording || !s_ramRawBuf || !mono) return false;
  size_t pos = s_ramPos;
  size_t tgt = s_ramTarget;
  for (size_t i = 0; i < count && pos < tgt; ++i) {
    float x = mono[i];
    if (x >  1.0f) x =  1.0f;
    if (x < -1.0f) x = -1.0f;
    s_ramRawBuf[pos++] = (int16_t)(x * 32767.0f);
  }
  s_ramPos = pos;
  if (pos >= tgt) {
    s_ramRecording = false;
    s_ramHasAudio  = true;
    return false;
  }
  return true;
}

void ram_rec_stop() {
  s_ramRecording = false;
  if (s_ramPos >= 1024) {
    s_ramHasAudio = true;
  }
}

bool ram_rec_is_recording() { return s_ramRecording; }
bool ram_rec_has_audio()    { return s_ramHasAudio && (s_ramPos > 0); }

float ram_rec_progress() {
  if (s_ramTarget == 0) return 0.0f;
  return (float)s_ramPos / (float)s_ramTarget;
}

const int16_t* ram_rec_get_raw(size_t* outCount, uint32_t* outRate) {
  if (outCount) *outCount = s_ramPos;
  if (outRate)  *outRate  = s_ramRate;
  return s_ramRawBuf;
}

int16_t* ram_rec_get_proc_buf() { return s_ramProcBuf; }
void     ram_rec_set_proc_valid(bool valid) { s_ramHasProc = valid; }
bool     ram_rec_has_proc() { return s_ramHasProc && s_ramHasAudio; }
