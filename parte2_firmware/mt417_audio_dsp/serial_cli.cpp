#include "serial_cli.h"
#include "app_state.h"
#include "audio_i2s.h"
#include "audio_player.h"
#include "audio_synth.h"
#include "dsp_eq.h"
#include "dsp_filters.h"
#include "dsp_wavelet.h"
#include "ima_adpcm.h"
#include "sd_storage.h"
#include "ui_display.h"
#include "ui_pots.h"

#include <SD.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static char     s_lineBuf[128];
static size_t   s_linePos = 0;

// Estado del secuenciador automatizado de resistencia multimodo (Prob. 12d)
static bool     s_stressActive     = false;
static uint32_t s_stressStartMs    = 0;
static uint32_t s_stressEndMs      = 0;
static uint32_t s_stressNextLogMs  = 0;
static uint32_t s_stressNextStepMs = 0;
static uint8_t  s_stressPhase      = 0;

static void print_help() {
  Serial.println("\n=== COMANDOS SERIE MT417 LAB 3-4 (Prob. 7 a 13) ===");
  Serial.println("  help                    : Muestra esta ayuda");
  Serial.println("  status                  : Memoria SRAM/PSRAM, pilas FreeRTOS, CPU, underruns, ADC mV");
  Serial.println("  bench_filters           : Ciclos FIR N=64 y Biquad opt vs ansi (Prob. 8e)");
  Serial.println("  bench_adpcm             : Ciclos y SNR IMA ADPCM 256B/505m (Prob. 10c/d)");
  Serial.println("  bench_wavelet           : PR MSE y ciclos Lifting vs Conv Haar/db2 (Prob. 13b)");
  Serial.println("  rec_silence [seg]       : Graba silencio WAV en /rec/SILENCE.wav (Prob. 7d, def 10s)");
  Serial.println("  sd_latency [seg]        : Mide latencia escritura SD 512B (Prob. 10a, def 60s)");
  Serial.println("  sweep [eq|flt|both]     : Barrido digital loopback -> /rec/SWEEP_XY.wav (Prob. 8e/9d)");
  Serial.println("  thd_capture [8bit]      : Tono 1kHz TX + captura INMP441 RX -> /rec/THD_*.wav (Prob. 11e)");
  Serial.println("  tone <hz> [8bit]        : Reproduce tono puro continuo a <hz> Hz (Prob. 7c/11e)");
  Serial.println("  eq <b_db> <m_db> <t_db> : Fija ganancias EQ por serie (eq auto vuelve a potenciometros)");
  Serial.println("  filter <0..5>           : 0=Bypass 1=FIR64 2=Butter 3=Cheby 4=BP 5=Notch60");
  Serial.println("  fs <16000|22050|44100>  : Cambia frecuencia de muestreo activa");
  Serial.println("  play <ruta_sd>          : Reproduce archivo .mp3/.wav/.wvl de la SD");
  Serial.println("  ram_rec / ram_play      : Graba 6s en PSRAM / Reproduce con EQ (Prob. 10e)");
  Serial.println("  wvl_denoise             : Aplica Donoho-Johnstone OLA a grabacion PSRAM (Prob. 13d)");
  Serial.println("  wvl_comp [q]            : Comprime grabacion PSRAM a /rec/WVL_001.wvl (Prob. 13e, def q=0.015)");
  Serial.println("  stress [min]            : Prueba resistencia multimodo automatizada CSV (Prob. 12d, def 30)");
  Serial.println("  stop                    : Detiene reproduccion/grabacion/stress y vuelve al menu");
  Serial.println("===================================================\n");
}

static void run_timed_sd_rec(uint32_t seconds, const char* path, RecFormat fmt) {
  if (!sd_storage_is_mounted()) {
    Serial.println("[ERROR] MicroSD no montada.");
    return;
  }
  g_cfg.recFormat = fmt;
  app_enter_mode(MODE_RECORD_SD);
  char actual[64] = "";
  if (!app_start_sd_record(actual, sizeof(actual), path)) {
    Serial.println("[ERROR] No se pudo abrir archivo en SD.");
    return;
  }
  Serial.printf("[REC] Grabando %lu s en %s (%u Hz)...\n",
                (unsigned long)seconds, actual, (unsigned)g_cfg.recSampleRate);
  uint32_t tEnd = millis() + seconds * 1000UL;
  while (millis() < tEnd && sd_rec_is_active()) {
    vTaskDelay(pdMS_TO_TICKS(200));
  }
  uint32_t bytes = 0, ms = 0;
  app_stop_sd_record(&bytes, &ms);
  SdLatencyStats st = sd_rec_get_latency_stats();
  Serial.printf("[REC] Finalizado: %s | %lu B | %lu ms\n", actual, (unsigned long)bytes, (unsigned long)ms);
  Serial.printf("  SD writes=%lu | avg=%.2f ms | max=%.2f ms | overruns=%lu\n",
                (unsigned long)st.writeCount, st.avgMs, st.maxMs, (unsigned long)st.overruns);
}

static void start_stress_test(uint32_t minutes) {
  if (minutes < 1) minutes = 1;
  s_stressActive     = true;
  s_stressStartMs    = millis();
  s_stressEndMs      = s_stressStartMs + minutes * 60000UL;
  s_stressNextLogMs  = s_stressStartMs;
  s_stressNextStepMs = s_stressStartMs;
  s_stressPhase      = 0;
  audio_i2s_reset_underruns();
  g_tel.rxOverruns = 0;
  g_tel.sdErrors   = 0;
  Serial.printf("=== INICIANDO PRUEBA DE RESISTENCIA MULTIMODO (%lu min, Prob. 12d) ===\n",
                (unsigned long)minutes);
  Serial.println("elapsed_s,phase,mode,free_sram,min_sram,free_psram,cpu_dsp_pct,underruns,rx_overruns,sd_err,sd_max_ms");
}

static void stop_stress_test() {
  if (!s_stressActive) return;
  s_stressActive = false;
  app_enter_mode(MODE_MENU);
  if (sd_storage_is_mounted()) {
    sd_storage_lock();
    if (SD.exists("/rec/_stress.wav")) SD.remove("/rec/_stress.wav");
    sd_storage_unlock();
  }
  Serial.println("=== PRUEBA DE RESISTENCIA FINALIZADA ===");
  app_print_system_status();
}

static void step_stress_test() {
  if (!s_stressActive) return;
  uint32_t now = millis();
  if ((int32_t)(now - s_stressEndMs) >= 0) {
    stop_stress_test();
    return;
  }

  // Alternar modo cada 120 segundos (o 20 s si el ensayo total es <= 3 min)
  uint32_t stepPeriodMs = ((s_stressEndMs - s_stressStartMs) <= 180000UL) ? 20000UL : 120000UL;
  if ((int32_t)(now - s_stressNextStepMs) >= 0) {
    s_stressNextStepMs = now + stepPeriodMs;
    uint8_t ph = s_stressPhase % 5;
    s_stressPhase++;

    if (ph == 0) {
      app_enter_mode(MODE_MONITOR);
    } else if (ph == 1) {
      app_enter_mode(MODE_TEST_TONE);
      audio_synth_play_track(3); // Himno Alegria
    } else if (ph == 2) {
      g_cfg.waveletSubMode = WVL_SUB_SPECTRUM;
      app_enter_mode(MODE_WAVELET);
    } else if (ph == 3) {
      app_enter_mode(MODE_RECORD_RAM);
      app_start_ram_record();
    } else {
      if (sd_storage_is_mounted()) {
        g_cfg.recFormat = REC_FMT_IMA_ADPCM;
        app_enter_mode(MODE_RECORD_SD);
        char p[64];
        app_start_sd_record(p, sizeof(p), "/rec/_stress.wav");
      } else {
        app_enter_mode(MODE_MONITOR);
      }
    }
  }

  // Log CSV cada 30 segundos (o cada 5 s en ensayos cortos)
  uint32_t logPeriodMs = ((s_stressEndMs - s_stressStartMs) <= 180000UL) ? 5000UL : 30000UL;
  if ((int32_t)(now - s_stressNextLogMs) >= 0) {
    s_stressNextLogMs = now + logPeriodMs;
    uint32_t elSec = (now - s_stressStartMs) / 1000UL;
    Serial.printf("%lu,%u,%u,%u,%u,%u,%.1f,%lu,%lu,%lu,%.2f\n",
                  (unsigned long)elSec, (unsigned)s_stressPhase, (unsigned)g_appMode,
                  ESP.getFreeHeap(), ESP.getMinFreeHeap(), ESP.getFreePsram(),
                  g_tel.cpuDspPct, (unsigned long)g_tel.i2sUnderruns,
                  (unsigned long)g_tel.rxOverruns, (unsigned long)g_tel.sdErrors,
                  g_tel.sdLatencyMaxMs);
  }
}

static void handle_command(char* line) {
  // Recortar espacios iniciales/finales
  while (*line == ' ' || *line == '\t') line++;
  size_t len = strlen(line);
  while (len > 0 && (line[len - 1] == '\r' || line[len - 1] == '\n' || line[len - 1] == ' ')) {
    line[--len] = '\0';
  }
  if (len == 0) return;

  if (strcmp(line, "help") == 0) {
    print_help();
  } else if (strcmp(line, "status") == 0) {
    app_print_system_status();
  } else if (strcmp(line, "bench_filters") == 0) {
    dsp_filters_benchmark();
  } else if (strcmp(line, "bench_adpcm") == 0) {
    ima_adpcm_run_benchmark();
  } else if (strcmp(line, "bench_wavelet") == 0) {
    dsp_wavelet_run_benchmark();
  } else if (strncmp(line, "rec_silence", 11) == 0) {
    uint32_t sec = 10;
    if (line[11] == ' ') sec = (uint32_t)atoi(line + 12);
    if (sec < 1 || sec > 120) sec = 10;
    bool prevFx = g_cfg.recFxEnabled;
    g_cfg.recFxEnabled = false;
    run_timed_sd_rec(sec, "/rec/SILENCE.wav", REC_FMT_WAV_PCM);
    g_cfg.recFxEnabled = prevFx;
  } else if (strncmp(line, "sd_latency", 10) == 0) {
    uint32_t sec = 60;
    if (line[10] == ' ') sec = (uint32_t)atoi(line + 11);
    if (sec < 2 || sec > 180) sec = 60;
    run_timed_sd_rec(sec, "/rec/SD_LAT.wav", REC_FMT_WAV_PCM);
  } else if (strncmp(line, "sweep", 5) == 0) {
    bool withEq = true, withFlt = true;
    if (strstr(line, "flt")) { withEq = false; withFlt = true; }
    else if (strstr(line, "eq")) { withEq = true; withFlt = false; }
    char path[64] = "";
    if (app_run_digital_sweep(withEq, withFlt, path, sizeof(path))) {
      Serial.printf("[SWEEP] Guardado WAV estereo [x,y] en %s\n", path);
    } else {
      Serial.println("[ERROR] Fallo sweep (requiere MicroSD y PSRAM).");
    }
  } else if (strncmp(line, "thd_capture", 11) == 0) {
    bool q8 = (strstr(line, "8bit") != nullptr);
    char path[64] = "";
    if (app_run_thd_capture(q8, path, sizeof(path))) {
      Serial.printf("[THD] Captura 1 kHz (%s) guardada en %s\n", q8 ? "8-bit sim" : "16-bit", path);
    } else {
      Serial.println("[ERROR] Fallo thd_capture (requiere MicroSD y PSRAM).");
    }
  } else if (strncmp(line, "tone ", 5) == 0) {
    float hz = (float)atof(line + 5);
    bool q8 = (strstr(line, "8bit") != nullptr);
    g_cfg.quant8BitSim = q8;
    audio_i2s_set_quant8_sim(q8);
    audio_synth_set_tone_freq(hz);
    app_enter_mode(MODE_TEST_TONE);
    audio_synth_play_track(0);
    Serial.printf("[TONE] Reproduciendo %.1f Hz (%s)\n", audio_synth_get_tone_freq(), q8 ? "8-bit sim" : "16-bit");
  } else if (strncmp(line, "eq ", 3) == 0) {
    if (strstr(line + 3, "auto")) {
      g_cfg.eqOverrideSerial = false;
      float b = 0, m = 0, t = 0;
      ui_pots_get_db(&b, &m, &t);
      dsp_eq_update_gains(b, m, t);
      Serial.printf("[EQ] Control devuelto a potenciometros (B=%+.1f M=%+.1f T=%+.1f dB).\n", b, m, t);
    } else {
      float b = 0, m = 0, t = 0;
      if (sscanf(line + 3, "%f %f %f", &b, &m, &t) == 3) {
        g_cfg.eqOverrideSerial = true;
        g_cfg.eqEnabled = true;
        dsp_eq_update_gains(b, m, t);
        Serial.printf("[EQ] Fijado por serie: B=%+.1f M=%+.1f T=%+.1f dB\n", b, m, t);
      }
    }
  } else if (strncmp(line, "filter ", 7) == 0) {
    int f = atoi(line + 7);
    if (f >= 0 && f < (int)FLT_COUNT) {
      g_cfg.filterType = (DspFilterType)f;
      dsp_filters_set_type(g_cfg.filterType);
      Serial.printf("[FLT] Filtro activo -> %d (%s)\n", f, dsp_filter_name(g_cfg.filterType));
    }
  } else if (strncmp(line, "fs ", 3) == 0) {
    if (sd_rec_is_active() || ram_rec_is_recording()) {
      Serial.println("[FS] Detenga la grabacion activa antes de cambiar Fs.");
    } else {
      uint32_t nfs = (uint32_t)atol(line + 3);
      if (nfs == 16000 || nfs == 22050 || nfs == 44100) {
        g_cfg.recSampleRate = nfs;
        app_apply_sample_rate(nfs);
        Serial.printf("[FS] Frecuencia cambiada a %u Hz (HS=%.0f Hz)\n",
                      (unsigned)nfs, dsp_eq_get_high_shelf_freq());
      } else {
        Serial.println("[FS] Valores soportados: 16000, 22050, 44100");
      }
    }
  } else if (strncmp(line, "play ", 5) == 0) {
    app_enter_mode(MODE_PLAYER_SD);
    if (audio_player_open(line + 5)) {
      Serial.printf("[PLAY] Reproduciendo %s\n", line + 5);
    } else {
      Serial.printf("[ERROR] No se pudo reproducir %s\n", line + 5);
    }
  } else if (strcmp(line, "ram_rec") == 0) {
    app_enter_mode(MODE_RECORD_RAM);
    app_start_ram_record();
    Serial.println("[RAM] Grabando 6 s en PSRAM...");
  } else if (strcmp(line, "ram_play") == 0) {
    app_enter_mode(MODE_RECORD_RAM);
    if (app_play_ram(false)) Serial.println("[RAM] Reproduciendo grabacion PSRAM con EQ...");
    else Serial.println("[ERROR] No hay audio grabado en PSRAM.");
  } else if (strcmp(line, "wvl_denoise") == 0) {
    if (app_run_wavelet_denoise_ram()) {
      Serial.printf("[WVL] Denoise OK: sigma=%.5f, lambda=%.5f (guardado en /rec/DENOISE.wav si hay SD)\n",
                    g_tel.wvlLastSigma, g_tel.wvlLastLambda);
    } else {
      Serial.println("[ERROR] Grabe primero audio en PSRAM (ram_rec).");
    }
  } else if (strncmp(line, "wvl_comp", 8) == 0) {
    float q = 0.015f;
    if (line[8] == ' ') q = (float)atof(line + 9);
    if (q < 0.001f || q > 0.25f) q = 0.015f;
    char path[64] = "";
    if (app_run_wavelet_compress_ram(q, path, sizeof(path))) {
      Serial.printf("[WVL] Comprimido -> %s | q=%.4f | ratio=%.2f:1 | %.1f kbps | SNR=%.2f dB\n",
                    path, q, g_tel.wvlLastRatio, g_tel.wvlLastKbps, g_tel.wvlLastSnrDb);
    } else {
      Serial.println("[ERROR] Requiere grabacion PSRAM + MicroSD montada.");
    }
  } else if (strncmp(line, "stress", 6) == 0) {
    uint32_t mins = 30;
    if (line[6] == ' ') mins = (uint32_t)atoi(line + 7);
    start_stress_test(mins);
  } else if (strcmp(line, "stop") == 0) {
    stop_stress_test();
    app_enter_mode(MODE_MENU);
    Serial.println("[OK] Detenido.");
  } else {
    Serial.printf("[CLI] Comando desconocido: '%s' (escriba 'help')\n", line);
  }
}

void serial_cli_init() {
  s_linePos = 0;
  Serial.println("[CLI] Consola serie lista. Escriba 'help' para ver comandos.");
}

void serial_cli_poll() {
  while (Serial.available() > 0) {
    char c = (char)Serial.read();
    if (c == '\n' || c == '\r') {
      if (s_linePos > 0) {
        s_lineBuf[s_linePos] = '\0';
        handle_command(s_lineBuf);
        s_linePos = 0;
      }
    } else if (s_linePos + 1 < sizeof(s_lineBuf)) {
      s_lineBuf[s_linePos++] = c;
    }
  }
  step_stress_test();
}

bool serial_cli_stress_active() {
  return s_stressActive;
}
