// =============================================================================
// MT417 - Laboratorio 3-4: Procesamiento Digital de Senales (2026-II)
// Firmware Completo Parte II + Investigacion Wavelets (Problemas 7 a 13)
// Placa: ESP32-S3-DevKitC-1 N16R8 (16 MB Flash, 8 MB OPI PSRAM)
//
// Arquitectura Dual-Core FreeRTOS (Codigo 2 de la guia):
//   Core 0: task_i2s_rx (prio 4), task_sd_io (prio 3), task_ui (prio 2), task_cli (prio 1)
//   Core 1: task_dsp (prio 5) — decodificadores, filtros esp-dsp, EQ 3B, ADPCM, DWT
// =============================================================================

#include <Arduino.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/stream_buffer.h>
#include <freertos/task.h>
#include <math.h>
#include <string.h>

#include "app_state.h"
#include "audio_i2s.h"
#include "audio_mic.h"
#include "audio_player.h"
#include "audio_synth.h"
#include "dsp_eq.h"
#include "dsp_filters.h"
#include "dsp_wavelet.h"
#include "ima_adpcm.h"
#include "pinout_config.h"
#include "sd_storage.h"
#include "serial_cli.h"
#include "ui_display.h"
#include "ui_pots.h"

// Estado global compartido
volatile AppMode g_appMode = MODE_MENU;
AppConfig        g_cfg;
AppTelemetry     g_tel;

// Handles de tareas FreeRTOS para telemetria de pila (Prob. 12c)
static TaskHandle_t s_hTaskDsp = nullptr;
static TaskHandle_t s_hTaskRx  = nullptr;
static TaskHandle_t s_hTaskSd  = nullptr;
static TaskHandle_t s_hTaskUi  = nullptr;
static TaskHandle_t s_hTaskCli = nullptr;

// Flujo inter-nucleo: Core 0 (INMP441 RX) -> Core 1 (DSP / ADPCM / Monitor)
static StreamBufferHandle_t s_micStreamBuf = nullptr;
static bool                 s_i2sTxOk      = false;
static bool                 s_i2sRxOk      = false;

// Pausa segura y anidada de Core 1 y task_i2s_rx para lotes o cambio de reloj
static SemaphoreHandle_t s_holdMutex  = nullptr;
static int               s_holdDepth  = 0;
static volatile bool     s_dspHoldReq = false;
static volatile bool     s_dspHeld    = false;
static volatile bool     s_rxHeld     = true;
static uint8_t           s_preMonitorVol = DEFAULT_VOLUME_PCT;

// Estado de reproduccion RAM (6 s PSRAM, Prob. 10e)
static volatile size_t s_ramPlayPos = 0;

// Estado de captura full-duplex THD (Prob. 11e)
static volatile bool   s_thdCapturing = false;
static volatile bool   s_thdRxBusy    = false;
static int16_t*        s_thdBuf       = nullptr;
static volatile size_t s_thdPos       = 0;
static volatile size_t s_thdTarget    = 0;

// Acumulador de bloques IMA ADPCM en Core 1 (505 muestras -> 256 bytes)
static ImaAdpcmState s_adpcmEncState;
static int16_t       s_adpcmSampleBuf[IMA_SAMPLES_PER_BLOCK];
static size_t        s_adpcmSamplePos = 0;
static uint8_t       s_adpcmBlockOut[IMA_BLOCK_ALIGN];

// Buffers DSP en SRAM interna rapida (exclusivos de Core 1)
static float s_dspIn[AUDIO_MAX_BLOCK_FRAMES];
static float s_dspWork[AUDIO_MAX_BLOCK_FRAMES];
static int16_t s_recPcmTmp[AUDIO_MAX_BLOCK_FRAMES];

// =============================================================================
// Sincronizacion segura y anidada de Core 1 + task_i2s_rx
// =============================================================================
void app_dsp_hold_begin() {
  if (!s_hTaskDsp || xTaskGetCurrentTaskHandle() == s_hTaskDsp) return;
  if (s_holdMutex) xSemaphoreTakeRecursive(s_holdMutex, portMAX_DELAY);
  s_holdDepth++;
  if (s_holdDepth == 1) {
    s_dspHoldReq = true;
    uint32_t t0 = millis();
    while ((!s_dspHeld || !s_rxHeld) && (millis() - t0) < 600) {
      vTaskDelay(pdMS_TO_TICKS(2));
    }
  }
}

void app_dsp_hold_end() {
  if (!s_hTaskDsp || xTaskGetCurrentTaskHandle() == s_hTaskDsp) return;
  if (s_holdDepth > 0) {
    s_holdDepth--;
    if (s_holdDepth == 0) {
      s_dspHoldReq = false;
    }
  }
  if (s_holdMutex) xSemaphoreGiveRecursive(s_holdMutex);
}

bool app_apply_sample_rate(uint32_t newFs, bool reconfigMic) {
  if (newFs < 8000 || newFs > 48000) return false;
  bool needTx = (newFs != audio_i2s_get_sample_rate());
  bool needRx = (reconfigMic && s_i2sRxOk && newFs != audio_mic_get_sample_rate());
  if (!needTx && !needRx && newFs == g_tel.activeFs) {
    return true;
  }

  bool hold = (s_hTaskDsp != nullptr && xTaskGetCurrentTaskHandle() != s_hTaskDsp);
  if (hold) app_dsp_hold_begin();

  bool okTx = needTx ? audio_i2s_set_sample_rate(newFs) : true;
  bool okRx = needRx ? audio_mic_set_sample_rate(newFs) : true;
  dsp_filters_set_rate(newFs);
  dsp_eq_set_rate(newFs);
  dsp_eq_reset_state();
  g_tel.activeFs = newFs;

  if (hold) app_dsp_hold_end();
  return okTx && okRx;
}

void app_enter_mode(AppMode newMode) {
  AppMode prevMode = g_appMode;
  if (newMode == prevMode) return;

  // Cerrar recursos activos del modo anterior limpiamente
  if (sd_rec_is_active()) {
    uint32_t b = 0, ms = 0;
    app_stop_sd_record(&b, &ms);
  }
  if (ram_rec_is_recording()) {
    ram_rec_stop();
  }
  g_tel.ramPlaying = false;

  if (newMode != MODE_PLAYER_SD && newMode != MODE_WAVELET) {
    audio_player_close();
  }
  if (newMode != MODE_TEST_TONE && newMode != MODE_WAVELET) {
    audio_synth_stop();
  }

  // Solo pausar Core 1 si hace falta reiniciar flujo RX o cambiar tasa de muestreo
  bool needsStreamReset = (newMode == MODE_MONITOR || newMode == MODE_RECORD_SD || newMode == MODE_RECORD_RAM);
  bool needsRateChange  = (newMode == MODE_MONITOR || newMode == MODE_RECORD_SD || newMode == MODE_RECORD_RAM ||
                           newMode == MODE_WAVELET || newMode == MODE_TEST_TONE) &&
                          (g_tel.activeFs != g_cfg.recSampleRate);

  if (needsStreamReset || needsRateChange) {
    app_dsp_hold_begin();
    if (needsStreamReset && s_micStreamBuf) xStreamBufferReset(s_micStreamBuf);
  }

  dsp_filters_reset_state();
  dsp_eq_reset_state();
  audio_i2s_arm_fade_in();

  if (prevMode == MODE_MONITOR && newMode != MODE_MONITOR) {
    audio_i2s_set_volume(s_preMonitorVol);
  }

  if (newMode == MODE_MONITOR) {
    if (prevMode != MODE_MONITOR) s_preMonitorVol = audio_i2s_get_volume();
    audio_i2s_set_volume(g_cfg.monitorGainPct);
    app_apply_sample_rate(g_cfg.recSampleRate, true);
  } else if (newMode == MODE_RECORD_SD || newMode == MODE_RECORD_RAM) {
    app_apply_sample_rate(g_cfg.recSampleRate, true);
  } else if (newMode == MODE_WAVELET) {
    dsp_wavelet_reset_spectrum();
    if (!audio_player_is_playing()) {
      app_apply_sample_rate(g_cfg.recSampleRate, false);
      audio_synth_play_track(3); // Himno Alegria
    }
  } else if (newMode == MODE_TEST_TONE) {
    app_apply_sample_rate(g_cfg.recSampleRate, false);
  }

  g_appMode = newMode;
  if (needsStreamReset || needsRateChange) {
    app_dsp_hold_end();
  }
}

bool app_start_sd_record(char* outPath, size_t outPathLen, const char* fixedPath) {
  if (!sd_storage_is_mounted()) return false;
  app_dsp_hold_begin();
  if (s_micStreamBuf) xStreamBufferReset(s_micStreamBuf);
  ima_adpcm_init(&s_adpcmEncState);
  s_adpcmSamplePos = 0;
  bool ok = sd_rec_start(g_cfg.recFormat, g_cfg.recSampleRate, outPath, outPathLen, fixedPath);
  app_dsp_hold_end();
  return ok;
}

bool app_stop_sd_record(uint32_t* outBytes, uint32_t* outMs) {
  if (!sd_rec_is_active()) return false;
  // Mantener Core 1 pausado durante el bloque final ADPCM y el cierre/cabecera WAV
  app_dsp_hold_begin();
  if (g_cfg.recFormat == REC_FMT_IMA_ADPCM && s_adpcmSamplePos > 0) {
    size_t blkBytes = ima_adpcm_encode_block(s_adpcmSampleBuf, s_adpcmSamplePos,
                                             s_adpcmBlockOut, &s_adpcmEncState);
    if (blkBytes > 0) {
      sd_rec_push_bytes(s_adpcmBlockOut, blkBytes, (uint32_t)s_adpcmSamplePos);
    }
    s_adpcmSamplePos = 0;
  }
  bool ok = sd_rec_stop(outBytes, outMs);
  app_dsp_hold_end();

  ui_display_notify_sd_changed();
  return ok;
}

bool app_start_ram_record() {
  if (!g_tel.psramReady) return false;
  g_tel.ramPlaying = false;
  app_dsp_hold_begin();
  if (s_micStreamBuf) xStreamBufferReset(s_micStreamBuf);
  app_apply_sample_rate(g_cfg.recSampleRate, true);
  bool ok = ram_rec_start(g_cfg.recSampleRate);
  app_dsp_hold_end();
  return ok;
}

void app_stop_ram_record() {
  ram_rec_stop();
}

bool app_play_ram(bool denoised) {
  if (!ram_rec_has_audio()) return false;
  if (denoised && !ram_rec_has_proc()) return false;
  size_t cnt = 0;
  uint32_t sr = DEFAULT_REC_SAMPLE_RATE;
  ram_rec_get_raw(&cnt, &sr);
  if (cnt == 0) return false;

  app_dsp_hold_begin();
  app_apply_sample_rate(sr, false);
  s_ramPlayPos = 0;
  g_tel.ramPlayDenoised = denoised;
  g_tel.ramPlayProgress = 0.0f;
  g_tel.ramPlaying      = true;
  audio_i2s_arm_fade_in();
  app_dsp_hold_end();
  return true;
}

void app_stop_ram_play() {
  g_tel.ramPlaying = false;
}

bool app_run_wavelet_denoise_ram() {
  if (!ram_rec_has_audio()) return false;
  size_t cnt = 0;
  uint32_t sr = DEFAULT_REC_SAMPLE_RATE;
  const int16_t* raw = ram_rec_get_raw(&cnt, &sr);
  int16_t* dst = ram_rec_get_proc_buf();
  if (!raw || !dst || cnt < WVL_FRAME_LEN) return false;

  app_dsp_hold_begin();
  float sigma = 0.0f, lambda = 0.0f;
  bool ok = dsp_wavelet_denoise_buffer(raw, dst, cnt, g_cfg.waveletType, &sigma, &lambda);
  ram_rec_set_proc_valid(ok);
  if (ok && sd_storage_is_mounted()) {
    sd_storage_save_mono_wav("/rec/DENOISE.wav", dst, cnt, sr);
    ui_display_notify_sd_changed();
  }
  app_dsp_hold_end();
  return ok;
}

bool app_run_wavelet_compress_ram(float quantStep, char* outPath, size_t outPathLen) {
  if (!ram_rec_has_audio() || !sd_storage_is_mounted()) return false;
  size_t cnt = 0;
  uint32_t sr = DEFAULT_REC_SAMPLE_RATE;
  const int16_t* raw = ram_rec_get_raw(&cnt, &sr);
  if (!raw || cnt == 0) return false;

  const char* path = "/rec/WVL_001.wvl";
  app_dsp_hold_begin();
  WvlCompStats stats;
  sd_storage_lock();
  bool ok = dsp_wavelet_compress_to_file(raw, cnt, sr, g_cfg.waveletType, quantStep, path, &stats);
  sd_storage_unlock();
  app_dsp_hold_end();

  if (ok) {
    ui_display_notify_sd_changed();
    if (outPath && outPathLen > 0) {
      strncpy(outPath, path, outPathLen - 1);
      outPath[outPathLen - 1] = '\0';
    }
  }
  return ok;
}

// =============================================================================
// Barrido Digital Interno [x, y] (Prob. 8e y 9d) -> /rec/SWEEP_XY.wav
// =============================================================================
bool app_run_digital_sweep(bool withEq, bool withFilter, char* outPath, size_t outPathLen) {
  if (!sd_storage_is_mounted()) return false;
  const uint32_t fs = g_cfg.recSampleRate;
  const float durSec = 4.0f;
  const size_t totalFrames = (size_t)(durSec * (float)fs);

  int16_t* stereoXY = (int16_t*)ps_malloc(totalFrames * 2 * sizeof(int16_t));
  if (!stereoXY) return false;

  app_dsp_hold_begin();
  dsp_filters_set_rate(fs);
  dsp_filters_reset_state();
  dsp_eq_set_rate(fs);
  dsp_eq_reset_state();

  float fEnd = (fs <= 16000) ? 7500.0f : (0.45f * (float)fs);
  audio_synth_start_finite_sweep(40.0f, fEnd, durSec, fs);

  size_t done = 0;
  bool finished = false;
  while (done < totalFrames && !finished) {
    size_t n = totalFrames - done;
    if (n > AUDIO_BLOCK_FRAMES) n = AUDIO_BLOCK_FRAMES;
    audio_synth_render_finite_sweep(s_dspIn, n, fs, &finished);
    memcpy(s_dspWork, s_dspIn, n * sizeof(float));

    if (withFilter) {
      dsp_filters_process(s_dspWork, s_dspWork, n);
    }
    if (withEq) {
      dsp_eq_process(s_dspWork, n, true, g_cfg.preAtten6dB);
    }

    for (size_t i = 0; i < n; ++i) {
      float xi = s_dspIn[i];
      float yi = s_dspWork[i];
      if (xi > 1.0f) xi = 1.0f; else if (xi < -1.0f) xi = -1.0f;
      if (yi > 1.0f) yi = 1.0f; else if (yi < -1.0f) yi = -1.0f;
      stereoXY[2 * (done + i)]     = (int16_t)(xi * 32767.0f);
      stereoXY[2 * (done + i) + 1] = (int16_t)(yi * 32767.0f);
    }
    done += n;
  }
  app_dsp_hold_end();

  const char* path = "/rec/SWEEP_XY.wav";
  bool ok = sd_storage_save_stereo_wav(path, stereoXY, done, fs);
  free(stereoXY);

  if (ok) {
    ui_display_notify_sd_changed();
    if (outPath && outPathLen > 0) {
      strncpy(outPath, path, outPathLen - 1);
      outPath[outPathLen - 1] = '\0';
    }
  }
  return ok;
}

// =============================================================================
// Captura Full-Duplex THD 1 kHz (Prob. 11e: 16-bit vs 8-bit sim en S3)
// =============================================================================
bool app_run_thd_capture(bool quant8Bit, char* outPath, size_t outPathLen) {
  if (!sd_storage_is_mounted() || !s_i2sRxOk) return false;
  const uint32_t fs = g_cfg.recSampleRate;
  const size_t totalFrames = fs * 3; // 3 segundos
  int16_t* localBuf = (int16_t*)ps_malloc(totalFrames * sizeof(int16_t));
  if (!localBuf) return false;

  bool prevQ8 = audio_i2s_get_quant8_sim();
  uint8_t prevVol = audio_i2s_get_volume();
  audio_i2s_set_volume(DEFAULT_VOLUME_PCT);
  audio_i2s_set_quant8_sim(quant8Bit);
  audio_synth_set_tone_freq(1000.0f);
  app_enter_mode(MODE_TEST_TONE);
  app_apply_sample_rate(fs, true);
  audio_synth_play_track(0);

  vTaskDelay(pdMS_TO_TICKS(250)); // Estabilizar tono y acustica

  s_thdBuf       = localBuf;
  s_thdPos       = 0;
  s_thdTarget    = totalFrames;
  s_thdCapturing = true;

  uint32_t t0 = millis();
  while (s_thdCapturing && (millis() - t0) < 4500) {
    vTaskDelay(pdMS_TO_TICKS(25));
  }
  s_thdCapturing = false;
  // Esperar a que task_i2s_rx salga de cualquier escritura pendiente antes de liberar
  uint32_t tWait = millis();
  while (s_thdRxBusy && (millis() - tWait) < 200) {
    vTaskDelay(pdMS_TO_TICKS(5));
  }
  s_thdBuf = nullptr;

  audio_synth_stop();
  audio_i2s_set_quant8_sim(prevQ8);
  audio_i2s_set_volume(prevVol);

  const char* path = quant8Bit ? "/rec/THD_8B.wav" : "/rec/THD_16B.wav";
  bool ok = sd_storage_save_mono_wav(path, localBuf, s_thdPos, fs);
  free(localBuf);

  if (ok) {
    ui_display_notify_sd_changed();
    if (outPath && outPathLen > 0) {
      strncpy(outPath, path, outPathLen - 1);
      outPath[outPathLen - 1] = '\0';
    }
  }
  return ok;
}

void app_print_system_status() {
  uint32_t mv[3] = {0, 0, 0};
  ui_pots_get_raw_mv(mv);
  Serial.println("\n=== ESTADO DEL SISTEMA MT417 (Prob. 12c) ===");
  Serial.printf("Modo: %u | Fs activa: %u Hz | SD: %s | PSRAM: %s\n",
                (unsigned)g_appMode, (unsigned)g_tel.activeFs,
                g_tel.sdMounted ? "OK" : "NO", g_tel.psramReady ? "OK" : "NO");
  Serial.printf("SRAM libre: %u B (min: %u B) | PSRAM libre: %u B\n",
                ESP.getFreeHeap(), ESP.getMinFreeHeap(), ESP.getFreePsram());
  Serial.printf("CPU Core1 DSP: %.1f%% | Dec: %lu us | DSP: %lu us | Mon Lat: %.1f ms\n",
                g_tel.cpuDspPct, (unsigned long)g_tel.lastDecodeUs,
                (unsigned long)g_tel.lastDspUs, g_tel.monitorLatencyMs);
  Serial.printf("Underruns I2S: %lu | RX Overruns: %lu | SD Errors: %lu | SD Lat avg/max: %.2f/%.2f ms\n",
                (unsigned long)g_tel.i2sUnderruns, (unsigned long)g_tel.rxOverruns,
                (unsigned long)g_tel.sdErrors, g_tel.sdLatencyAvgMs, g_tel.sdLatencyMaxMs);
  Serial.printf("Pots ADC1 mV -> S1(G6 Bass):%lu | S2(G5 Mid):%lu | S3(G4 Treb):%lu\n",
                (unsigned long)mv[0], (unsigned long)mv[1], (unsigned long)mv[2]);
  Serial.printf("EQ dB -> B:%+.2f M:%+.2f T:%+.2f | Filtro: %s\n",
                g_tel.eqGainDb[0], g_tel.eqGainDb[1], g_tel.eqGainDb[2],
                dsp_filter_name(g_cfg.filterType));
  // En ESP-IDF FreeRTOS StackType_t = 1 byte, uxTaskGetStackHighWaterMark ya retorna bytes
  Serial.printf("Stack HWM (bytes libres) -> dsp:%u rx:%u sd:%u ui:%u cli:%u\n",
                s_hTaskDsp ? (unsigned)uxTaskGetStackHighWaterMark(s_hTaskDsp) : 0,
                s_hTaskRx  ? (unsigned)uxTaskGetStackHighWaterMark(s_hTaskRx)  : 0,
                s_hTaskSd  ? (unsigned)uxTaskGetStackHighWaterMark(s_hTaskSd)  : 0,
                s_hTaskUi  ? (unsigned)uxTaskGetStackHighWaterMark(s_hTaskUi)  : 0,
                s_hTaskCli ? (unsigned)uxTaskGetStackHighWaterMark(s_hTaskCli) : 0);
  Serial.println("============================================\n");
}

// =============================================================================
// Tareas FreeRTOS (Core 0: E/S, SD, UI, CLI | Core 1: DSP en Tiempo Real)
// =============================================================================

static void task_i2s_rx(void* pvParameters) {
  (void)pvParameters;
  static float rxBlock[AUDIO_BLOCK_FRAMES];

  for (;;) {
    AppMode mode = g_appMode;
    bool streamMic = (mode == MODE_MONITOR) ||
                     (mode == MODE_RECORD_SD && sd_rec_is_active()) ||
                     (mode == MODE_RECORD_RAM && ram_rec_is_recording());
    // Mantener lectura I2S0 viva tambien en reposo dentro de Grabar SD/RAM para vumetro en vivo
    bool needMic = s_i2sRxOk && (streamMic ||
                                 mode == MODE_RECORD_SD ||
                                 mode == MODE_RECORD_RAM ||
                                 s_thdCapturing);

    if (!needMic || s_dspHoldReq) {
      s_rxHeld = true;
      vTaskDelay(pdMS_TO_TICKS(10));
      continue;
    }
    s_rxHeld = false;

    size_t got = audio_mic_read_block(rxBlock, AUDIO_BLOCK_FRAMES, 80);
    if (got == 0) {
      // Evitar giro ocupado a prioridad 4 si I2S0 retorna error transitorio
      vTaskDelay(pdMS_TO_TICKS(5));
      continue;
    }

    if (s_thdCapturing) {
      s_thdRxBusy = true;
      int16_t* buf = s_thdBuf;
      if (buf) {
        size_t pos = s_thdPos;
        for (size_t i = 0; i < got && pos < s_thdTarget; ++i) {
          buf[pos++] = (int16_t)(rxBlock[i] * 32767.0f);
        }
        s_thdPos = pos;
        if (pos >= s_thdTarget) {
          s_thdCapturing = false;
        }
      }
      s_thdRxBusy = false;
      continue;
    }

    if (!streamMic) {
      // Solo monitoreo visual de g_tel.micPeakDbfs; no llenar buffer inter-nucleo
      continue;
    }

    size_t bytes = got * sizeof(float);
    size_t sent = xStreamBufferSend(s_micStreamBuf, rxBlock, bytes, pdMS_TO_TICKS(10));
    if (sent < bytes) {
      g_tel.rxOverruns = g_tel.rxOverruns + 1;
    }
  }
}

static void task_sd_io(void* pvParameters) {
  (void)pvParameters;
  uint32_t lastHotplugMs = 0;
  for (;;) {
    if (sd_rec_is_active()) {
      sd_rec_service_io();
      vTaskDelay(pdMS_TO_TICKS(2));
    } else if (audio_player_is_playing()) {
      audio_player_service_sd_read();
      vTaskDelay(pdMS_TO_TICKS(3));
    } else {
      uint32_t now = millis();
      if ((now - lastHotplugMs) >= 1000) {
        lastHotplugMs = now;
        sd_storage_poll_hotplug();
      }
      vTaskDelay(pdMS_TO_TICKS(25));
    }
  }
}

static void task_ui(void* pvParameters) {
  (void)pvParameters;
  ui_display_init();
  Serial.println("[Core 0] task_ui iniciada (Sprite PSRAM ST7789 + Encoder + Pots ADC1)");

  for (;;) {
    ui_display_update();
    vTaskDelay(pdMS_TO_TICKS(10));
  }
}

static void task_cli(void* pvParameters) {
  (void)pvParameters;
  serial_cli_init();
  for (;;) {
    serial_cli_poll();
    vTaskDelay(pdMS_TO_TICKS(20));
  }
}

static void task_dsp(void* pvParameters) {
  (void)pvParameters;
  Serial.println("[Core 1] task_dsp iniciada (Prioridad 5: DSP, EQ, ADPCM, Helix, Wavelet)");
  uint64_t winBusyUs  = 0;
  uint64_t winSamples = 0;

  for (;;) {
    if (s_dspHoldReq) {
      s_dspHeld  = true;
      winBusyUs  = 0;
      winSamples = 0;
      vTaskDelay(pdMS_TO_TICKS(5));
      continue;
    }
    s_dspHeld = false;

    if (!s_i2sTxOk) {
      vTaskDelay(pdMS_TO_TICKS(50));
      continue;
    }

    AppMode mode = g_appMode;
    uint32_t fs = g_tel.activeFs;
    if (fs < 8000) fs = DEFAULT_REC_SAMPLE_RATE;
    int64_t tStart = esp_timer_get_time();

    if (mode == MODE_RECORD_SD && sd_rec_is_active()) {
      size_t bytes = xStreamBufferReceive(s_micStreamBuf, s_dspIn,
                                          AUDIO_BLOCK_FRAMES * sizeof(float), pdMS_TO_TICKS(30));
      size_t n = bytes / sizeof(float);
      if (n > 0) {
        if (g_cfg.recFxEnabled) {
          dsp_filters_process(s_dspIn, s_dspWork, n);
          dsp_eq_process(s_dspWork, n, g_cfg.eqEnabled, g_cfg.preAtten6dB);
        } else {
          memcpy(s_dspWork, s_dspIn, n * sizeof(float));
        }

        if (g_cfg.recFormat == REC_FMT_WAV_PCM) {
          for (size_t i = 0; i < n; ++i) {
            float v = s_dspWork[i];
            if (v > 1.0f) v = 1.0f; else if (v < -1.0f) v = -1.0f;
            s_recPcmTmp[i] = (int16_t)(v * 32767.0f);
          }
          sd_rec_push_bytes((const uint8_t*)s_recPcmTmp, n * sizeof(int16_t), (uint32_t)n);
        } else {
          // Codificacion IMA ADPCM en Core 1 (505 muestras -> 256 B)
          for (size_t i = 0; i < n; ++i) {
            float v = s_dspWork[i];
            if (v > 1.0f) v = 1.0f; else if (v < -1.0f) v = -1.0f;
            s_adpcmSampleBuf[s_adpcmSamplePos++] = (int16_t)(v * 32767.0f);
            if (s_adpcmSamplePos >= IMA_SAMPLES_PER_BLOCK) {
              size_t blkB = ima_adpcm_encode_block(s_adpcmSampleBuf, IMA_SAMPLES_PER_BLOCK,
                                                   s_adpcmBlockOut, &s_adpcmEncState);
              sd_rec_push_bytes(s_adpcmBlockOut, blkB, IMA_SAMPLES_PER_BLOCK);
              s_adpcmSamplePos = 0;
            }
          }
        }
        int64_t dspUs = esp_timer_get_time() - tStart;
        g_tel.lastDspUs = (uint32_t)dspUs;
        float periodUs = (1000000.0f * (float)n) / (float)fs;
        g_tel.cpuDspPct = 0.85f * g_tel.cpuDspPct + 0.15f * (100.0f * (float)dspUs / periodUs);
      } else {
        vTaskDelay(pdMS_TO_TICKS(5));
      }
      continue;
    }

    if (mode == MODE_RECORD_RAM) {
      if (ram_rec_is_recording()) {
        size_t bytes = xStreamBufferReceive(s_micStreamBuf, s_dspIn,
                                            AUDIO_BLOCK_FRAMES * sizeof(float), pdMS_TO_TICKS(30));
        size_t n = bytes / sizeof(float);
        if (n > 0) {
          ram_rec_push_samples(s_dspIn, n);
        }
        continue;
      }
      if (g_tel.ramPlaying) {
        size_t total = 0;
        uint32_t ramFs = fs;
        const int16_t* src = g_tel.ramPlayDenoised ? ram_rec_get_proc_buf()
                                                   : ram_rec_get_raw(&total, &ramFs);
        ram_rec_get_raw(&total, &ramFs);
        size_t pos = s_ramPlayPos;
        if (!src || pos >= total) {
          g_tel.ramPlaying = false;
          audio_i2s_write_silence(AUDIO_BLOCK_FRAMES);
          continue;
        }
        size_t n = total - pos;
        if (n > AUDIO_BLOCK_FRAMES) n = AUDIO_BLOCK_FRAMES;
        for (size_t i = 0; i < n; ++i) {
          // Preamp suave +8 dB (2.5x) para grabaciones de voz con INMP441
          s_dspIn[i] = ((float)src[pos + i] / 32768.0f) * 2.5f;
        }
        s_ramPlayPos = pos + n;
        g_tel.ramPlayProgress = (float)s_ramPlayPos / (float)total;

        dsp_filters_process(s_dspIn, s_dspWork, n);
        dsp_eq_process(s_dspWork, n, g_cfg.eqEnabled, g_cfg.preAtten6dB);
        int64_t dspUs = esp_timer_get_time() - tStart;
        g_tel.lastDspUs = (uint32_t)dspUs;
        audio_i2s_write_mono(s_dspWork, n);
        continue;
      }
      audio_i2s_write_silence(AUDIO_BLOCK_FRAMES);
      continue;
    }

    if (mode == MODE_MONITOR) {
      size_t bytes = xStreamBufferReceive(s_micStreamBuf, s_dspIn,
                                          AUDIO_BLOCK_FRAMES * sizeof(float), pdMS_TO_TICKS(30));
      size_t n = bytes / sizeof(float);
      if (n == 0) {
        audio_i2s_write_silence(AUDIO_BLOCK_FRAMES);
        continue;
      }

      // Compuerta de ruido -48 dBFS anti-acople (Prob. 12b) + preamp digital +12 dB (INMP441)
      float sumSq = 0.0f;
      for (size_t i = 0; i < n; ++i) sumSq += s_dspIn[i] * s_dspIn[i];
      float rms = sqrtf(sumSq / (float)n);
      float micPreamp = (g_cfg.monitorNoiseGate && rms < 0.0030f) ? 0.10f : 4.0f;
      for (size_t i = 0; i < n; ++i) s_dspIn[i] *= micPreamp;

      dsp_filters_process(s_dspIn, s_dspWork, n);
      dsp_eq_process(s_dspWork, n, g_cfg.eqEnabled, g_cfg.preAtten6dB);

      int64_t dspUs = esp_timer_get_time() - tStart;
      g_tel.lastDspUs = (uint32_t)dspUs;
      float periodMs = (1000.0f * (float)n) / (float)fs;
      // Latencia total estimada: 1 bloque DMA RX + procesamiento DSP + 2 bloques DMA TX
      g_tel.monitorLatencyMs = periodMs + ((float)dspUs * 0.001f) + (2.0f * periodMs);
      g_tel.cpuDspPct = 0.85f * g_tel.cpuDspPct + 0.15f * (100.0f * (float)dspUs / (periodMs * 1000.0f));

      audio_i2s_write_mono(s_dspWork, n);
      continue;
    }

    if (mode == MODE_PLAYER_SD || (mode == MODE_WAVELET && g_cfg.waveletSubMode == WVL_SUB_SPECTRUM)) {
      size_t n = 0;
      if (audio_player_is_playing() && !audio_player_is_paused()) {
        n = audio_player_decode_block(s_dspIn, AUDIO_BLOCK_FRAMES);
      } else if (mode == MODE_WAVELET && audio_synth_is_playing()) {
        if (audio_synth_render_block(s_dspIn, AUDIO_BLOCK_FRAMES, fs)) {
          n = AUDIO_BLOCK_FRAMES;
        }
      }

      if (n > 0) {
        int64_t tDsp0 = esp_timer_get_time();
        dsp_filters_process(s_dspIn, s_dspWork, n);
        dsp_eq_process(s_dspWork, n, g_cfg.eqEnabled, g_cfg.preAtten6dB);
        if (mode == MODE_WAVELET) {
          dsp_wavelet_feed_spectrum(s_dspWork, n, g_cfg.waveletType);
        }
        uint32_t decUsThisBlock = audio_player_take_decode_us();
        int64_t dspUs = esp_timer_get_time() - tDsp0;
        g_tel.lastDspUs = (uint32_t)dspUs;
        // Normalizar tiempo real de decodificacion (p. ej. MP3 cada 1152 muestras) sobre ventana de ~500 ms
        winBusyUs  += (uint64_t)dspUs + (uint64_t)decUsThisBlock;
        winSamples += (uint64_t)n;
        uint32_t activeFs = (g_tel.activeFs >= 8000u) ? g_tel.activeFs : fs;
        if (winSamples >= (activeFs / 2u)) {
          float winPeriodUs = (1000000.0f * (float)winSamples) / (float)activeFs;
          float instantPct  = 100.0f * (float)winBusyUs / winPeriodUs;
          g_tel.cpuDspPct   = (g_tel.cpuDspPct > 0.1f)
                                ? (0.35f * g_tel.cpuDspPct + 0.65f * instantPct)
                                : instantPct;
          winBusyUs  = 0;
          winSamples = 0;
        }
        audio_i2s_write_mono(s_dspWork, n);
      } else {
        (void)audio_player_take_decode_us();
        winBusyUs  = 0;
        winSamples = 0;
        g_tel.cpuDspPct *= 0.8f;
        audio_i2s_write_silence(AUDIO_BLOCK_FRAMES);
      }
      continue;
    }

    if (mode == MODE_TEST_TONE) {
      if (audio_synth_render_block(s_dspIn, AUDIO_BLOCK_FRAMES, fs)) {
        dsp_filters_process(s_dspIn, s_dspWork, AUDIO_BLOCK_FRAMES);
        dsp_eq_process(s_dspWork, AUDIO_BLOCK_FRAMES, g_cfg.eqEnabled, g_cfg.preAtten6dB);
        int64_t dspUs = esp_timer_get_time() - tStart;
        g_tel.lastDspUs = (uint32_t)dspUs;
        float periodUs = (1000000.0f * (float)AUDIO_BLOCK_FRAMES) / (float)fs;
        g_tel.cpuDspPct = 0.85f * g_tel.cpuDspPct + 0.15f * (100.0f * (float)dspUs / periodUs);
        audio_i2s_write_mono(s_dspWork, AUDIO_BLOCK_FRAMES);
      } else {
        audio_i2s_write_silence(AUDIO_BLOCK_FRAMES);
      }
      continue;
    }

    // MODE_MENU, MODE_CONFIG_DSP, o submodos offline de Wavelet: silencio limpio
    winBusyUs  = 0;
    winSamples = 0;
    g_tel.cpuDspPct *= 0.8f;
    audio_i2s_write_silence(AUDIO_BLOCK_FRAMES);
  }
}

void setup() {
  Serial.begin(115200);
  delay(400);
  Serial.println("\n=======================================================");
  Serial.println(" MT417 Lab 3-4 — Firmware Completo ESP32-S3 (Prob. 7-13)");
  Serial.println("=======================================================");
  Serial.printf("SRAM libre: %u B | PSRAM libre: %u B | CPU: %u MHz\n",
                ESP.getFreeHeap(), ESP.getFreePsram(), ESP.getCpuFreqMHz());

  g_tel.activeFs = DEFAULT_REC_SAMPLE_RATE;

  s_holdMutex    = xSemaphoreCreateRecursiveMutex();
  s_micStreamBuf = xStreamBufferCreate(16384, AUDIO_BLOCK_FRAMES * sizeof(float));
  audio_synth_init();
  dsp_filters_init(DEFAULT_REC_SAMPLE_RATE);
  dsp_eq_init(DEFAULT_REC_SAMPLE_RATE);
  dsp_wavelet_reset_spectrum();
  ima_adpcm_init(&s_adpcmEncState);

  if (ram_rec_init()) {
    Serial.println("[OK] Buffers 6s PSRAM inicializados (Original + Wavelet Denoise)");
  } else {
    Serial.println("[WARN] PSRAM no detectada (habilite OPI PSRAM en Tools!)");
  }

  if (sd_storage_init()) {
    Serial.println("[OK] MicroSD SPI3 montada (SCK=14 MISO=13 MOSI=21 CS=47)");
  } else {
    Serial.println("[WARN] MicroSD no montada (modos RAM, Monitor, Tonos y Wavelet activos)");
  }

  if (audio_player_init()) {
    Serial.println("[OK] Reproductor multi-formato listo (libhelix-mp3 + WAV + ADPCM + WVL)");
  }

  s_i2sTxOk = audio_i2s_init(DEFAULT_REC_SAMPLE_RATE);
  Serial.printf("[%s] I2S1 TX MAX98357A (%u Hz)\n", s_i2sTxOk ? "OK" : "ERROR", DEFAULT_REC_SAMPLE_RATE);

  s_i2sRxOk = audio_mic_init(DEFAULT_REC_SAMPLE_RATE);
  Serial.printf("[%s] I2S0 RX INMP441 (%u Hz, HPF DC 20 Hz)\n", s_i2sRxOk ? "OK" : "ERROR", DEFAULT_REC_SAMPLE_RATE);

  // Arquitectura dual-core FreeRTOS (Codigo 2 de la guia)
  xTaskCreatePinnedToCore(task_dsp,    "task_dsp",    8192, nullptr, 5, &s_hTaskDsp, 1);
  xTaskCreatePinnedToCore(task_i2s_rx, "task_i2s_rx", 4096, nullptr, 4, &s_hTaskRx,  0);
  xTaskCreatePinnedToCore(task_sd_io,  "task_sd_io",  8192, nullptr, 3, &s_hTaskSd,  0);
  xTaskCreatePinnedToCore(task_ui,     "task_ui",     6144, nullptr, 2, &s_hTaskUi,  0);
  xTaskCreatePinnedToCore(task_cli,    "task_cli",    6144, nullptr, 1, &s_hTaskCli, 0);
}

void loop() {
  vTaskDelay(pdMS_TO_TICKS(1000));
}
