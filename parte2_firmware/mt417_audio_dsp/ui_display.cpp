#include "ui_display.h"
#include "app_state.h"
#include "audio_i2s.h"
#include "audio_mic.h"
#include "audio_player.h"
#include "audio_synth.h"
#include "dsp_eq.h"
#include "dsp_filters.h"
#include "dsp_wavelet.h"
#include "pinout_config.h"
#include "psram_canvas.h"
#include "sd_storage.h"
#include "ui_pots.h"

#include <Adafruit_GFX.h>
#include <Adafruit_ST7789.h>
#include <ESP32Encoder.h>
#include <SPI.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

// =============================================================================
// Paleta Moderna Oscura (RGB565)
// =============================================================================
static constexpr uint16_t C_BG       = 0x0842; // Azul noche muy oscuro
static constexpr uint16_t C_PANEL    = 0x10A4; // Tarjeta gris azulado
static constexpr uint16_t C_PANEL2   = 0x18E6; // Tarjeta elevada
static constexpr uint16_t C_HEADER   = 0x0884; // Barra superior
static constexpr uint16_t C_SEL      = 0x1B36; // Fila seleccionada
static constexpr uint16_t C_ACCENT   = 0x07FF; // Cian neon
static constexpr uint16_t C_GREEN    = 0x2EE9; // Verde activo
static constexpr uint16_t C_AMBER    = 0xFD60; // Ambar pausa/aviso
static constexpr uint16_t C_RED      = 0xF8C6; // Rojo REC/pico
static constexpr uint16_t C_PURPLE   = 0xB39F; // Violeta Wavelet
static constexpr uint16_t C_TEXT     = 0xFFFF; // Blanco puro
static constexpr uint16_t C_MUTED    = 0x9CF3; // Gris claro
static constexpr uint16_t C_BORDER   = 0x29A7; // Borde sutil

// Bus SPI2 (FSPI) dedicado a la pantalla ST7789
static SPIClass        s_spiDisplay(FSPI);
static Adafruit_ST7789 s_tft(&s_spiDisplay, PIN_TFT_CS, PIN_TFT_DC, PIN_TFT_RST);
static PsramCanvas16   s_canvas(TFT_WIDTH, TFT_HEIGHT);
static ESP32Encoder    s_encoder;

// Estado de navegacion y cursores por pantalla
static bool     s_volOverlay    = false;
static int8_t   s_menuCursor    = 0;
static int8_t   s_playerCursor  = 0;
static int8_t   s_ramCursor     = 0;
static int8_t   s_toneCursor    = 0;
static int8_t   s_toneFreqIdx   = 3; // 1000 Hz
static int8_t   s_cfgCursor     = 0;
static int64_t  s_lastEncStep   = 0;

// Lista de archivos de MicroSD
static MediaFileEntry s_files[MAX_MEDIA_FILES];
static size_t         s_fileCount   = 0;
static volatile bool  s_sdRescanReq = true;
static char           s_lastRecName[40] = "Ninguna";

// Animaciones suaves (peak-hold VU, Mic y barras Wavelet)
static float    s_vuPeakHold     = 0.0f;
static float    s_micPeakHold    = 0.0f;
static float    s_wvlPeakHold[6] = {-80, -80, -80, -80, -80, -80};
static uint32_t s_lastFrameMs    = 0;
static AppMode  s_prevRenderMode = MODE_MENU;

// Toast flotante
static char     s_toastText[40]  = "";
static uint32_t s_toastUntilMs   = 0;

// Maquina de estados del pulsador SW del encoder
static bool     s_btnPrevRaw     = HIGH;
static bool     s_btnStable      = HIGH;
static uint32_t s_btnDebounceMs  = 0;
static uint32_t s_btnDownMs      = 0;
static bool     s_longHandled    = false;

static const float kTonePresets[] = {100.0f, 250.0f, 500.0f, 1000.0f, 2000.0f, 4000.0f, 8000.0f};
static constexpr int kNumTonePresets = sizeof(kTonePresets) / sizeof(kTonePresets[0]);

static const char* kMenuItems[7] = {
  "1. Reproducir SD",
  "2. Grabar en SD",
  "3. Grabar 6s PSRAM",
  "4. Monitorear Vivo",
  "5. Modo Wavelet",
  "6. Tonos y Pruebas",
  "7. Config DSP / Fs"
};

static const char* kMenuSub[7] = {
  "MP3 Helix / WAV / ADPCM / WVL",
  "WAV PCM 16b o IMA ADPCM 4:1",
  "PSRAM + EQ + Denoise DWT",
  "Mic INMP441 -> DSP -> Altavoz",
  "6 Octavas + Denoise + Comp",
  "100Hz-8kHz, Chirp, Ruido",
  "Filtros esp-dsp, Fs, Headroom"
};

void ui_display_toast(const char* msg, uint32_t durationMs) {
  if (!msg) return;
  strncpy(s_toastText, msg, sizeof(s_toastText) - 1);
  s_toastText[sizeof(s_toastText) - 1] = '\0';
  s_toastUntilMs = millis() + durationMs;
}

void ui_display_notify_sd_changed() {
  s_sdRescanReq = true;
}

static void refresh_sd_list_if_needed() {
  if (!s_sdRescanReq) return;
  s_sdRescanReq = false;
  if (sd_storage_is_mounted()) {
    s_fileCount = sd_storage_scan_files(s_files, MAX_MEDIA_FILES);
    if (s_playerCursor >= (int8_t)s_fileCount) s_playerCursor = 0;
  } else {
    s_fileCount = 0;
    s_playerCursor = 0;
  }
}

static void draw_header(Adafruit_GFX& g, const char* title) {
  g.fillRect(0, 0, TFT_WIDTH, 26, C_HEADER);
  g.drawFastHLine(0, 26, TFT_WIDTH, C_BORDER);

  g.setTextSize(1);
  g.setTextColor(C_ACCENT);
  g.setCursor(6, 5);
  g.print(title);

  // Tasa activa + badge SD
  g.setTextColor(C_MUTED);
  g.setCursor(6, 15);
  g.printf("%.1fkHz %s", (float)g_tel.activeFs / 1000.0f,
           g_cfg.eqEnabled ? "EQ:ON" : "EQ:OFF");

  // Badge SD
  bool sdOk = g_tel.sdMounted;
  g.fillRoundRect(126, 5, 34, 16, 3, sdOk ? 0x0B24 : 0x4042);
  g.setTextColor(sdOk ? C_GREEN : C_RED);
  g.setCursor(132, 9);
  g.print(sdOk ? "SD" : "NO");

  // Pastilla de volumen
  uint8_t vol = audio_i2s_get_volume();
  uint16_t vBg = s_volOverlay ? 0x036B : C_PANEL2;
  uint16_t vBd = s_volOverlay ? C_ACCENT : C_BORDER;
  g.fillRoundRect(164, 4, 72, 18, 4, vBg);
  g.drawRoundRect(164, 4, 72, 18, 4, vBd);
  g.setTextColor(s_volOverlay ? C_ACCENT : C_TEXT);
  g.setCursor(170, 9);
  g.printf("VOL%3u%%", vol);
}

static void draw_vu_bar(Adafruit_GFX& g, int16_t x, int16_t y, int16_t w, int16_t h, float level, float& peakHold) {
  if (level < 0.0f) level = 0.0f;
  if (level > 1.0f) level = 1.0f;
  if (level > peakHold) peakHold = level;
  else peakHold *= 0.94f;

  g.fillRoundRect(x, y, w, h, 2, C_PANEL);
  constexpr int kSegs = 22;
  int segW = (w - 4 - (kSegs - 1) * 2) / kSegs;
  if (segW < 2) segW = 2;
  int lit = (int)roundf(level * kSegs);
  int ph  = (int)roundf(peakHold * (kSegs - 1));

  for (int i = 0; i < kSegs; ++i) {
    int sx = x + 2 + i * (segW + 2);
    uint16_t col = 0x18E5;
    if (i < lit) {
      if (i < 13)      col = C_GREEN;
      else if (i < 18) col = C_AMBER;
      else             col = C_RED;
    }
    g.fillRect(sx, y + 2, segW, h - 4, col);
    if (i == ph && peakHold > 0.04f) {
      g.fillRect(sx, y + 1, segW, h - 2, C_TEXT);
    }
  }
}

static void draw_footer(Adafruit_GFX& g, const char* hint) {
  g.fillRect(0, 224, TFT_WIDTH, 16, C_HEADER);
  g.drawFastHLine(0, 223, TFT_WIDTH, C_BORDER);
  g.setTextSize(1);
  g.setTextColor(C_MUTED);
  g.setCursor(5, 228);
  g.print(hint);
}

static void draw_eq_strip(Adafruit_GFX& g, int16_t y) {
  g.fillRect(0, y, TFT_WIDTH, 16, C_PANEL);
  g.drawFastHLine(0, y, TFT_WIDTH, C_BORDER);
  g.setTextSize(1);
  g.setTextColor(g_cfg.eqEnabled ? C_ACCENT : C_MUTED);
  g.setCursor(6, y + 4);
  g.printf("B:%+4.1f M:%+4.1f T:%+4.1f", g_tel.eqGainDb[0], g_tel.eqGainDb[1], g_tel.eqGainDb[2]);
  g.setTextColor(C_AMBER);
  g.setCursor(166, y + 4);
  g.print(dsp_filter_name(g_cfg.filterType));
}

// =============================================================================
// Overlay interactivo con curva de respuesta EQ en tiempo real (al girar S1/S2/S3)
// =============================================================================
static void draw_live_eq_overlay(Adafruit_GFX& g) {
  constexpr int16_t ox = 12, oy = 40, ow = 216, oh = 152;
  g.fillRoundRect(ox, oy, ow, oh, 8, 0x0863);
  g.drawRoundRect(ox, oy, ow, oh, 8, C_ACCENT);

  g.setTextSize(1);
  g.setTextColor(C_ACCENT);
  g.setCursor(ox + 10, oy + 7);
  g.printf("ECUALIZADOR 3B (HS=%.0fkHz)", dsp_eq_get_high_shelf_freq() / 1000.0f);

  // Grafica logaritmica de respuesta |H(f)| en dB (40 Hz .. 0.46*fs)
  constexpr int16_t gx = ox + 14, gy = oy + 24, gw = ow - 28, gh = 78;
  g.fillRect(gx, gy, gw, gh, C_BG);
  g.drawRect(gx, gy, gw, gh, C_BORDER);

  // Linea de referencia 0 dB y +/- 12 dB
  int16_t y0 = gy + gh / 2;
  g.drawFastHLine(gx + 1, y0, gw - 2, 0x31A7);
  g.drawFastHLine(gx + 1, gy + 10, gw - 2, 0x18E5);
  g.drawFastHLine(gx + 1, gy + gh - 10, gw - 2, 0x18E5);

  float fMin = 40.0f;
  float fMax = (float)g_tel.activeFs * 0.46f;
  if (fMax < 6000.0f) fMax = 6000.0f;
  float logRatio = logf(fMax / fMin);

  int16_t prevX = gx + 2, prevY = y0;
  for (int i = 0; i <= 44; ++i) {
    float u = (float)i / 44.0f;
    float f = fMin * expf(logRatio * u);
    float db = g_cfg.eqEnabled ? dsp_eq_eval_mag_db(f) : 0.0f;
    if (db >  15.0f) db =  15.0f;
    if (db < -15.0f) db = -15.0f;
    int16_t px = gx + 2 + (int16_t)(u * (gw - 4));
    int16_t py = y0 - (int16_t)(db * ((gh / 2.0f - 4.0f) / 15.0f));
    if (i > 0) {
      g.drawLine(prevX, prevY, px, py, g_cfg.eqEnabled ? C_GREEN : C_MUTED);
      g.drawLine(prevX, prevY + 1, px, py + 1, g_cfg.eqEnabled ? C_ACCENT : C_MUTED);
    }
    prevX = px;
    prevY = py;
  }

  // Tarjetas numericas S1 Graves, S2 Medios, S3 Agudos
  const char* labels[3] = {"S1 GRAV", "S2 MED", "S3 AGUD"};
  for (int b = 0; b < 3; ++b) {
    int16_t bx = ox + 10 + b * 66;
    int16_t by = oy + 108;
    g.fillRoundRect(bx, by, 62, 34, 4, C_PANEL2);
    g.setTextColor(C_MUTED);
    g.setCursor(bx + 6, by + 5);
    g.print(labels[b]);
    float v = g_tel.eqGainDb[b];
    g.setTextColor((v > 0.2f) ? C_GREEN : ((v < -0.2f) ? C_AMBER : C_TEXT));
    g.setCursor(bx + 6, by + 18);
    g.printf("%+5.1fdB", v);
  }
}

// =============================================================================
// Renderizado de las 7 Pantallas
// =============================================================================
static void render_menu(Adafruit_GFX& g) {
  draw_header(g, "MT417 AUDIO DSP");

  for (int i = 0; i < 7; ++i) {
    int16_t y = 30 + i * 25;
    bool sel = (i == s_menuCursor);
    g.fillRoundRect(5, y, TFT_WIDTH - 10, 23, 4, sel ? C_SEL : C_PANEL);
    if (sel) {
      g.fillRect(5, y + 2, 4, 19, C_ACCENT);
    }
    g.setTextSize(1);
    g.setTextColor(sel ? C_TEXT : C_MUTED);
    g.setCursor(14, y + 4);
    g.print(kMenuItems[i]);
    g.setTextColor(sel ? C_ACCENT : 0x6B6D);
    g.setCursor(14, y + 14);
    g.print(kMenuSub[i]);
  }

  draw_eq_strip(g, 207);
  draw_footer(g, s_volOverlay ? "GIRO: +/- Vol   CLICK: Listo"
                              : "GIRO:Menu CLICK:Entrar MANT:Vol");
}

static void render_player(Adafruit_GFX& g) {
  draw_header(g, "REPRODUCTOR SD");
  refresh_sd_list_if_needed();

  if (!g_tel.sdMounted) {
    g.fillRoundRect(16, 60, 208, 70, 6, C_PANEL);
    g.setTextColor(C_RED);
    g.setCursor(32, 78);
    g.print("MicroSD no detectada!");
    g.setTextColor(C_MUTED);
    g.setCursor(26, 98);
    g.print("Inserte tarjeta FAT32...");
    draw_footer(g, "MANTENER: Volver al menu");
    return;
  }

  if (s_fileCount == 0) {
    g.fillRoundRect(16, 60, 208, 70, 6, C_PANEL);
    g.setTextColor(C_AMBER);
    g.setCursor(28, 80);
    g.print("Sin archivos .mp3/.wav/.wvl");
    g.setTextColor(C_MUTED);
    g.setCursor(30, 100);
    g.print("Copie pistas o grabe en SD");
    draw_footer(g, "MANTENER: Volver al menu");
    return;
  }

  // Lista desplazable (5 filas visibles)
  constexpr int kVis = 5;
  int topIdx = 0;
  if (s_playerCursor >= kVis) topIdx = s_playerCursor - kVis + 1;
  PlayerInfo pi = audio_player_get_info();

  for (int row = 0; row < kVis && (topIdx + row) < (int)s_fileCount; ++row) {
    int idx = topIdx + row;
    int16_t y = 30 + row * 22;
    bool sel = (idx == s_playerCursor);
    bool isNow = pi.playing && (strcmp(s_files[idx].name, pi.filename) == 0);
    g.fillRoundRect(4, y, TFT_WIDTH - 8, 20, 3, sel ? C_SEL : C_PANEL);
    if (sel) g.fillRect(4, y + 2, 3, 16, C_ACCENT);

    uint16_t tagCol = (s_files[idx].kind == MEDIA_MP3) ? C_ACCENT
                    : (s_files[idx].kind == MEDIA_WVL) ? C_PURPLE : C_GREEN;
    const char* tag = (s_files[idx].kind == MEDIA_MP3) ? "MP3"
                    : (s_files[idx].kind == MEDIA_WVL) ? "WVL" : "WAV";
    g.setTextColor(tagCol);
    g.setCursor(10, y + 6);
    g.print(tag);

    g.setTextColor(isNow ? C_GREEN : (sel ? C_TEXT : C_MUTED));
    g.setCursor(36, y + 6);
    char shortName[28];
    strncpy(shortName, s_files[idx].name, 26);
    shortName[26] = '\0';
    g.print(shortName);
  }

  // Deck de reproduccion actual
  g.fillRoundRect(4, 144, TFT_WIDTH - 8, 60, 5, C_PANEL2);
  g.setTextColor(pi.playing ? (pi.paused ? C_AMBER : C_GREEN) : C_MUTED);
  g.setCursor(10, 150);
  if (pi.playing) {
    g.printf("%s %s %ukbps %uHz", pi.paused ? "||" : "> ", pi.formatTag,
             (unsigned)pi.bitrateKbps, (unsigned)pi.sampleRate);
  } else {
    g.print("Click para reproducir pista");
  }

  // Barra de progreso
  float prog = audio_player_get_progress();
  g.fillRect(10, 164, 220, 5, C_BG);
  g.fillRect(10, 164, (int16_t)(prog * 220.0f), 5, C_ACCENT);

  g.setTextColor(C_MUTED);
  g.setCursor(10, 173);
  g.printf("%02lu:%02lu / %02lu:%02lu  Dec:%luus",
           (unsigned long)(pi.elapsedSec / 60), (unsigned long)(pi.elapsedSec % 60),
           (unsigned long)(pi.totalSec / 60),   (unsigned long)(pi.totalSec % 60),
           (unsigned long)g_tel.lastDecodeUs);

  draw_vu_bar(g, 10, 186, 220, 14, audio_i2s_get_peak(), s_vuPeakHold);
  draw_eq_strip(g, 207);
  draw_footer(g, "GIRO:Lista CLICK:Play/Pausa MANT:Menu");
}

static void render_record_sd(Adafruit_GFX& g) {
  draw_header(g, "GRABAR EN SD");
  bool rec = sd_rec_is_active();

  // Tarjeta principal estado REC
  g.fillRoundRect(10, 34, 220, 62, 6, rec ? 0x3821 : C_PANEL);
  g.drawRoundRect(10, 34, 220, 62, 6, rec ? C_RED : C_BORDER);

  if (rec && ((millis() / 350) % 2 == 0)) {
    g.fillCircle(28, 54, 7, C_RED);
  } else {
    g.drawCircle(28, 54, 7, rec ? C_RED : C_MUTED);
  }

  g.setTextSize(2);
  g.setTextColor(rec ? C_TEXT : C_MUTED);
  g.setCursor(44, 47);
  if (rec) {
    uint32_t ms = sd_rec_elapsed_ms();
    g.printf("%02lu:%02lu.%lu", (unsigned long)(ms / 60000),
             (unsigned long)((ms / 1000) % 60), (unsigned long)((ms / 100) % 10));
  } else {
    g.print("LISTO REC");
  }

  g.setTextSize(1);
  g.setTextColor(C_ACCENT);
  g.setCursor(18, 76);
  g.printf("Formato: %s | %u Hz",
           (g_cfg.recFormat == REC_FMT_IMA_ADPCM) ? "IMA ADPCM (4:1)" : "WAV PCM 16-bit",
           (unsigned)g_cfg.recSampleRate);

  // Medidor dBFS del microfono INMP441 (activo en vivo aun en reposo/pausa)
  g.setTextColor(C_MUTED);
  g.setCursor(12, 106);
  g.printf("Mic INMP441: %5.1f dBFS  (FX:%s)", g_tel.micPeakDbfs, g_cfg.recFxEnabled ? "ON" : "OFF");
  float normMic = (g_tel.micPeakDbfs + 66.0f) / 60.0f;
  draw_vu_bar(g, 10, 118, 220, 16, normMic, s_micPeakHold);

  // Estado buffer PSRAM y latencia SD
  g.fillRoundRect(10, 142, 220, 56, 5, C_PANEL);
  if (!g_tel.sdMounted && !rec) {
    g.setTextColor(C_RED);
    g.setCursor(18, 154);
    g.print("MicroSD no detectada!");
    g.setTextColor(C_MUTED);
    g.setCursor(18, 172);
    g.print("Inserte tarjeta FAT32 para grabar");
  } else {
    g.setTextColor(C_TEXT);
    g.setCursor(18, 150);
    g.printf("Ring PSRAM: %4.1f%%  Overruns: %lu", sd_rec_ring_fill_pct(), (unsigned long)g_tel.rxOverruns);
    g.setTextColor(C_MUTED);
    g.setCursor(18, 165);
    g.printf("Lat SD avg/max: %.2f / %.2f ms", g_tel.sdLatencyAvgMs, g_tel.sdLatencyMaxMs);
    g.setCursor(18, 180);
    g.printf("Archivo: %s", s_lastRecName);
  }

  draw_eq_strip(g, 207);
  draw_footer(g, rec ? "CLICK: Detener y guardar  MANT: Menu"
                     : "GIRO:WAV/ADPCM CLICK:Grabar MANT:Menu");
}

static void render_record_ram(Adafruit_GFX& g) {
  draw_header(g, "GRABAR 6s PSRAM");
  const char* opts[4] = {
    "1. Grabar 6s en PSRAM",
    "2. Reproducir Original + EQ",
    "3. Aplicar Denoise Wavelet",
    "4. Reproducir Denoised"
  };

  for (int i = 0; i < 4; ++i) {
    int16_t y = 34 + i * 26;
    bool sel = (i == s_ramCursor);
    bool enabled = (i == 0) || (i <= 2 && ram_rec_has_audio()) || (i == 3 && ram_rec_has_proc());
    g.fillRoundRect(8, y, 224, 23, 4, sel ? C_SEL : C_PANEL);
    if (sel) g.fillRect(8, y + 2, 4, 19, C_ACCENT);
    g.setTextColor(enabled ? (sel ? C_TEXT : C_GREEN) : 0x5AEB);
    g.setCursor(18, y + 7);
    g.print(opts[i]);
  }

  // Barra de progreso de grabacion o reproduccion RAM
  g.fillRoundRect(8, 144, 224, 56, 5, C_PANEL2);
  g.setTextColor(C_ACCENT);
  g.setCursor(14, 150);
  if (ram_rec_is_recording()) {
    g.printf("GRABANDO PSRAM... %u%%", (unsigned)(ram_rec_progress() * 100.0f));
  } else if (g_tel.ramPlaying) {
    g.printf("REPRODUCIENDO %s (%u%%)",
             g_tel.ramPlayDenoised ? "DENOISED" : "ORIGINAL+EQ",
             (unsigned)(g_tel.ramPlayProgress * 100.0f));
  } else {
    size_t cnt = 0; uint32_t sr = 0;
    ram_rec_get_raw(&cnt, &sr);
    g.printf("PSRAM: %u KB (%s)", (unsigned)((cnt * 2) / 1024),
             ram_rec_has_audio() ? "LISTO" : "VACIO");
  }

  float p = ram_rec_is_recording() ? ram_rec_progress() : (g_tel.ramPlaying ? g_tel.ramPlayProgress : 0.0f);
  g.fillRect(14, 165, 212, 6, C_BG);
  g.fillRect(14, 165, (int16_t)(p * 212.0f), 6, ram_rec_is_recording() ? C_RED : C_GREEN);

  float meter = ram_rec_is_recording() ? ((g_tel.micPeakDbfs + 66.0f) / 60.0f)
              : (g_tel.ramPlaying ? audio_i2s_get_peak() : ((g_tel.micPeakDbfs + 66.0f) / 60.0f));
  draw_vu_bar(g, 14, 178, 212, 14, meter, ram_rec_is_recording() || !g_tel.ramPlaying ? s_micPeakHold : s_vuPeakHold);

  draw_eq_strip(g, 207);
  draw_footer(g, "GIRO:Opcion CLICK:Ejecutar MANT:Menu");
}

static void render_monitor(Adafruit_GFX& g) {
  draw_header(g, "MONITOREO EN VIVO");

  g.fillRoundRect(8, 34, 224, 50, 5, C_PANEL);
  g.setTextColor(C_ACCENT);
  g.setCursor(16, 42);
  g.printf("Ganancia Monitor: %3u%%", (unsigned)g_cfg.monitorGainPct);
  g.setTextColor(C_MUTED);
  g.setCursor(16, 56);
  g.printf("Gate Anti-Acople (-48dB): %s", g_cfg.monitorNoiseGate ? "ON" : "OFF");
  g.setCursor(16, 70);
  g.printf("Latencia est: %.1f ms | CPU: %.1f%%", g_tel.monitorLatencyMs, g_tel.cpuDspPct);

  g.setTextColor(C_MUTED);
  g.setCursor(10, 94);
  g.printf("MIC IN: %5.1f dBFS", g_tel.micPeakDbfs);
  float micNorm = (g_tel.micPeakDbfs + 66.0f) / 60.0f;
  draw_vu_bar(g, 10, 106, 220, 16, micNorm, s_micPeakHold);

  g.setTextColor(C_MUTED);
  g.setCursor(10, 130);
  g.print("ALTAVOZ OUT (Post Filtro + EQ + Lim):");
  draw_vu_bar(g, 10, 142, 220, 18, audio_i2s_get_peak(), s_vuPeakHold);

  g.fillRoundRect(10, 168, 220, 32, 4, C_PANEL2);
  g.setTextColor(C_AMBER);
  g.setCursor(16, 174);
  g.print("Consejo: baje ganancia si acopla");
  g.setTextColor(C_MUTED);
  g.setCursor(16, 187);
  g.print("Gire potenciometros S1/S2/S3 en vivo");

  draw_eq_strip(g, 207);
  draw_footer(g, "GIRO:Ganancia CLICK:Gate MANT:Menu");
}

static void render_wavelet(Adafruit_GFX& g) {
  draw_header(g, "MODO WAVELET DWT");

  // Pestanas superiores de submodo (Prob. 13b, 13c, 13d, 13e)
  const char* tabs[4] = {"Espec", "Denois", "Comp", "Bench"};
  for (int t = 0; t < 4; ++t) {
    int16_t tx = 4 + t * 59;
    bool act = ((int)g_cfg.waveletSubMode == t);
    g.fillRoundRect(tx, 30, 56, 18, 4, act ? C_PURPLE : C_PANEL);
    g.setTextColor(act ? C_BG : C_MUTED);
    g.setCursor(tx + 8, 35);
    g.print(tabs[t]);
  }

  g.setTextColor(C_ACCENT);
  g.setCursor(8, 53);
  g.printf("Base: %s | J=5 N=1024 | %.1fkHz",
           (g_cfg.waveletType == WVL_DB2) ? "db2 (Daub-4)" : "Haar",
           (float)g_tel.activeFs / 1000.0f);

  if (g_cfg.waveletSubMode == WVL_SUB_SPECTRUM) {
    // 6 barras de energia por octava en tiempo real (a5, d5, d4, d3, d2, d1)
    constexpr int16_t bx0 = 12, by0 = 66, bw = 28, bgap = 9, bh = 114;
    const char* bandLbl16[6] = {"a5", "d5", "d4", "d3", "d2", "d1"};
    float nyq = (float)g_tel.activeFs * 0.5f;

    for (int b = 0; b < 6; ++b) {
      int16_t x = bx0 + b * (bw + bgap);
      g.fillRect(x, by0, bw, bh, C_PANEL);
      g.drawRect(x, by0, bw, bh, C_BORDER);

      float db = g_tel.octaveDb[b];
      if (db > s_wvlPeakHold[b]) s_wvlPeakHold[b] = db;
      else s_wvlPeakHold[b] -= 0.7f;
      if (s_wvlPeakHold[b] < -80.0f) s_wvlPeakHold[b] = -80.0f;

      float norm = (db + 72.0f) / 72.0f;
      if (norm < 0.0f) norm = 0.0f;
      if (norm > 1.0f) norm = 1.0f;
      int16_t fillH = (int16_t)(norm * (bh - 4));

      uint16_t barCol = (b < 2) ? C_ACCENT : ((b < 4) ? C_GREEN : C_PURPLE);
      if (fillH > 0) {
        g.fillRect(x + 2, by0 + bh - 2 - fillH, bw - 4, fillH, barCol);
      }

      // Marcador peak-hold
      float phNorm = (s_wvlPeakHold[b] + 72.0f) / 72.0f;
      if (phNorm > 0.02f) {
        if (phNorm > 1.0f) phNorm = 1.0f;
        int16_t phy = by0 + bh - 3 - (int16_t)(phNorm * (bh - 5));
        g.fillRect(x + 2, phy, bw - 4, 2, C_TEXT);
      }

      g.setTextColor(C_TEXT);
      g.setCursor(x + 8, by0 + bh + 3);
      g.print(bandLbl16[b]);

      // Frecuencia superior aproximada de cada octava
      float fTop = (b == 0) ? (nyq / 32.0f) : (nyq / (float)(1 << (5 - b)));
      g.setTextColor(C_MUTED);
      g.setCursor(x + 1, by0 + bh + 13);
      if (fTop >= 1000.0f) g.printf("%.1fk", fTop / 1000.0f);
      else                 g.printf("%.0f", fTop);
    }
    draw_footer(g, "GIRO:Tab CLICK:Haar/db2 MANT:Menu");
  } else if (g_cfg.waveletSubMode == WVL_SUB_DENOISE) {
    g.fillRoundRect(10, 72, 220, 122, 6, C_PANEL);
    g.setTextColor(C_TEXT);
    g.setCursor(18, 84);
    g.print("Denoising Donoho-Johnstone");
    g.setTextColor(C_MUTED);
    g.setCursor(18, 100);
    g.print("Umbral universal MAD(d1)/0.6745");
    g.setCursor(18, 114);
    g.print("OLA 50% Hann sobre grabacion RAM");
    g.setTextColor(C_GREEN);
    g.setCursor(18, 136);
    g.printf("Sigma est: %.5f", g_tel.wvlLastSigma);
    g.setCursor(18, 152);
    g.printf("Lambda   : %.5f", g_tel.wvlLastLambda);
    g.setTextColor(C_AMBER);
    g.setCursor(18, 174);
    g.print(ram_rec_has_audio() ? "Click para ejecutar Denoise!" : "Grabe primero 6s en PSRAM");
    draw_footer(g, "GIRO:Tab CLICK:Denoise MANT:Menu");
  } else if (g_cfg.waveletSubMode == WVL_SUB_COMPRESS) {
    g.fillRoundRect(10, 72, 220, 122, 6, C_PANEL);
    g.setTextColor(C_TEXT);
    g.setCursor(18, 84);
    g.print("Compresor Wavelet (.wvl RLE)");
    g.setTextColor(C_MUTED);
    g.setCursor(18, 100);
    g.print("Umbralado + Cuantiz. + RLE ceros");
    g.setTextColor(C_ACCENT);
    g.setCursor(18, 122);
    g.printf("Razon comp : %.2f : 1", g_tel.wvlLastRatio);
    g.setCursor(18, 138);
    g.printf("Tasa medida: %.1f kbit/s", g_tel.wvlLastKbps);
    g.setCursor(18, 154);
    g.printf("SNR recon  : %.2f dB", g_tel.wvlLastSnrDb);
    g.setTextColor(C_AMBER);
    g.setCursor(18, 174);
    g.print(ram_rec_has_audio() ? "Click para comprimir -> /rec/" : "Grabe primero 6s en PSRAM");
    draw_footer(g, "GIRO:Tab CLICK:Comprimir MANT:Menu");
  } else {
    g.fillRoundRect(10, 72, 220, 122, 6, C_PANEL);
    g.setTextColor(C_TEXT);
    g.setCursor(18, 86);
    g.print("Benchmark Haar & db2 (Prob. 13b)");
    g.setTextColor(C_MUTED);
    g.setCursor(18, 106);
    g.print("Compara ciclos Lifting vs Conv");
    g.setCursor(18, 122);
    g.print("y verifica reconstruccion MSE.");
    g.setTextColor(C_GREEN);
    g.setCursor(18, 148);
    g.print("Resultados impresos por Serie");
    g.setCursor(18, 164);
    g.print("a 115200 bps (Monitor Serie).");
    draw_footer(g, "GIRO:Tab CLICK:Correr Bench MANT:Menu");
  }
}

static void render_test_tone(Adafruit_GFX& g) {
  draw_header(g, "TONOS Y PRUEBAS");
  uint8_t n = audio_synth_get_track_count();
  for (uint8_t i = 0; i < n; ++i) {
    int16_t y = 32 + i * 24;
    bool sel = ((int8_t)i == s_toneCursor);
    bool act = (i == audio_synth_get_current_track()) && audio_synth_is_playing();
    g.fillRoundRect(6, y, 228, 22, 4, sel ? C_SEL : C_PANEL);
    if (sel) g.fillRect(6, y + 2, 4, 18, C_ACCENT);
    g.setTextColor(act ? C_GREEN : (sel ? C_TEXT : C_MUTED));
    g.setCursor(14, y + 7);
    if (i == 0) {
      g.printf("1. Tono %.0f Hz %s", audio_synth_get_tone_freq(),
               g_cfg.quant8BitSim ? "[8-bit]" : "[16-bit]");
    } else {
      g.print(audio_synth_get_track_info(i).name);
    }
    if (act) {
      g.setCursor(208, y + 7);
      g.print("[>]");
    }
  }

  // Selector rapido de frecuencia para pista 0 (Prob. 7c)
  g.fillRoundRect(6, 156, 228, 22, 4, C_PANEL2);
  g.setTextColor(C_ACCENT);
  g.setCursor(12, 163);
  g.printf("Frec Tono (click doble/Cfg): %.0f Hz", kTonePresets[s_toneFreqIdx]);

  draw_vu_bar(g, 6, 184, 228, 16, audio_i2s_get_peak(), s_vuPeakHold);
  draw_eq_strip(g, 207);
  draw_footer(g, "GIRO:Pista CLICK:Play/Frec MANT:Menu");
}

static void render_config_dsp(Adafruit_GFX& g) {
  draw_header(g, "CONFIGURACION DSP");

  char rows[7][36];
  snprintf(rows[0], sizeof(rows[0]), "Ecualizador 3B : %s", g_cfg.eqEnabled ? "ON" : "OFF");
  snprintf(rows[1], sizeof(rows[1]), "Filtro Prob. 8 : %s", dsp_filter_name(g_cfg.filterType));
  snprintf(rows[2], sizeof(rows[2]), "Frecuencia Fs  : %u Hz", (unsigned)g_cfg.recSampleRate);
  snprintf(rows[3], sizeof(rows[3]), "Grabacion SD   : %s",
           (g_cfg.recFormat == REC_FMT_IMA_ADPCM) ? "IMA ADPCM" : "WAV PCM");
  snprintf(rows[4], sizeof(rows[4]), "Grabar con FX  : %s", g_cfg.recFxEnabled ? "ON" : "OFF");
  snprintf(rows[5], sizeof(rows[5]), "Margen EQ -6dB : %s", g_cfg.preAtten6dB ? "ON" : "OFF");
  snprintf(rows[6], sizeof(rows[6]), "Sim 8-bit 11e  : %s", g_cfg.quant8BitSim ? "ON (8b)" : "OFF(16b)");

  for (int i = 0; i < 7; ++i) {
    int16_t y = 30 + i * 24;
    bool sel = (i == s_cfgCursor);
    g.fillRoundRect(6, y, 228, 22, 4, sel ? C_SEL : C_PANEL);
    if (sel) g.fillRect(6, y + 2, 4, 18, C_ACCENT);
    g.setTextColor(sel ? C_TEXT : C_MUTED);
    g.setCursor(14, y + 7);
    g.print(rows[i]);
  }

  draw_eq_strip(g, 207);
  draw_footer(g, "GIRO:Mover CLICK:Cambiar MANT:Menu");
}

// =============================================================================
// Manejo de Entrada (Encoder Rotativo + Pulsador SW)
// =============================================================================
static void on_encoder_delta(int delta) {
  if (delta == 0) return;

  // Ocultar de inmediato la ventana emergente de EQ al girar el encoder
  ui_pots_dismiss_overlay();

  if (s_volOverlay) {
    int v = (int)audio_i2s_get_volume() + delta * 5;
    if (v < 0) v = 0;
    if (v > MAX_VOLUME_PCT) v = MAX_VOLUME_PCT;
    audio_i2s_set_volume((uint8_t)v);
    return;
  }

  AppMode m = g_appMode;
  switch (m) {
    case MODE_MENU:
      s_menuCursor = (int8_t)((s_menuCursor + delta + 70) % 7);
      break;
    case MODE_PLAYER_SD:
      if (s_fileCount > 0) {
        s_playerCursor = (int8_t)((s_playerCursor + delta + (int)s_fileCount * 10) % (int)s_fileCount);
      }
      break;
    case MODE_RECORD_SD:
      if (!sd_rec_is_active()) {
        g_cfg.recFormat = (g_cfg.recFormat == REC_FMT_WAV_PCM) ? REC_FMT_IMA_ADPCM : REC_FMT_WAV_PCM;
      }
      break;
    case MODE_RECORD_RAM:
      s_ramCursor = (int8_t)((s_ramCursor + delta + 40) % 4);
      break;
    case MODE_MONITOR: {
      int mg = (int)g_cfg.monitorGainPct + delta * 5;
      if (mg < 5) mg = 5;
      if (mg > MAX_VOLUME_PCT) mg = MAX_VOLUME_PCT;
      g_cfg.monitorGainPct = (uint8_t)mg;
      audio_i2s_set_volume((uint8_t)mg);
      break;
    }
    case MODE_WAVELET: {
      int sub = ((int)g_cfg.waveletSubMode + delta + 40) % 4;
      g_cfg.waveletSubMode = (WaveletSubMode)sub;
      break;
    }
    case MODE_TEST_TONE: {
      int n = (int)audio_synth_get_track_count();
      s_toneCursor = (int8_t)((s_toneCursor + delta + n * 10) % n);
      break;
    }
    case MODE_CONFIG_DSP:
      s_cfgCursor = (int8_t)((s_cfgCursor + delta + 70) % 7);
      break;
  }
}

static void on_short_click() {
  ui_pots_dismiss_overlay();
  if (s_volOverlay) {
    s_volOverlay = false;
    return;
  }

  AppMode m = g_appMode;
  switch (m) {
    case MODE_MENU: {
      const AppMode targets[7] = {
        MODE_PLAYER_SD, MODE_RECORD_SD, MODE_RECORD_RAM,
        MODE_MONITOR, MODE_WAVELET, MODE_TEST_TONE, MODE_CONFIG_DSP
      };
      AppMode dst = targets[s_menuCursor];
      if (dst == MODE_PLAYER_SD) s_sdRescanReq = true;
      app_enter_mode(dst);
      break;
    }
    case MODE_PLAYER_SD: {
      if (s_fileCount == 0) break;
      PlayerInfo pi = audio_player_get_info();
      const MediaFileEntry& f = s_files[s_playerCursor];
      if (pi.playing && strcmp(pi.filename, f.name) == 0) {
        audio_player_toggle_pause();
      } else {
        if (audio_player_open(f.path)) {
          ui_display_toast(f.name, 1200);
        } else {
          ui_display_toast("Error abriendo archivo!", 1600);
        }
      }
      break;
    }
    case MODE_RECORD_SD: {
      if (sd_rec_is_active()) {
        uint32_t bytes = 0, ms = 0;
        app_stop_sd_record(&bytes, &ms);
        char msg[40];
        snprintf(msg, sizeof(msg), "Guardado %.1fs (%u KB)", ms / 1000.0f, (unsigned)(bytes / 1024));
        ui_display_toast(msg, 1800);
      } else {
        char path[64] = "";
        if (app_start_sd_record(path, sizeof(path))) {
          const char* b = strrchr(path, '/');
          strncpy(s_lastRecName, b ? (b + 1) : path, sizeof(s_lastRecName) - 1);
          ui_display_toast("Grabando en SD...", 1000);
        } else {
          ui_display_toast("Sin SD o error al grabar", 1600);
        }
      }
      break;
    }
    case MODE_RECORD_RAM: {
      if (s_ramCursor == 0) {
        if (ram_rec_is_recording()) app_stop_ram_record();
        else if (app_start_ram_record()) ui_display_toast("Grabando 6s PSRAM...", 1000);
        else ui_display_toast("PSRAM no disponible!", 1500);
      } else if (s_ramCursor == 1) {
        if (g_tel.ramPlaying && !g_tel.ramPlayDenoised) app_stop_ram_play();
        else if (!app_play_ram(false)) ui_display_toast("Grabe audio primero", 1200);
      } else if (s_ramCursor == 2) {
        ui_display_toast("Procesando DWT Denoise...", 1200);
        if (app_run_wavelet_denoise_ram()) ui_display_toast("Denoise listo! Escuche #4", 1800);
        else ui_display_toast("Grabe audio primero", 1400);
      } else if (s_ramCursor == 3) {
        if (g_tel.ramPlaying && g_tel.ramPlayDenoised) app_stop_ram_play();
        else if (!app_play_ram(true)) ui_display_toast("Ejecute Denoise primero", 1400);
      }
      break;
    }
    case MODE_MONITOR:
      g_cfg.monitorNoiseGate = !g_cfg.monitorNoiseGate;
      ui_display_toast(g_cfg.monitorNoiseGate ? "Noise Gate: ON" : "Noise Gate: OFF", 1000);
      break;

    case MODE_WAVELET: {
      if (g_cfg.waveletSubMode == WVL_SUB_SPECTRUM) {
        g_cfg.waveletType = (g_cfg.waveletType == WVL_DB2) ? WVL_HAAR : WVL_DB2;
        ui_display_toast((g_cfg.waveletType == WVL_DB2) ? "Wavelet: db2" : "Wavelet: Haar", 1000);
      } else if (g_cfg.waveletSubMode == WVL_SUB_DENOISE) {
        if (app_run_wavelet_denoise_ram()) ui_display_toast("Denoise OK! Ver Serie", 1600);
        else ui_display_toast("Grabe 6s PSRAM primero", 1500);
      } else if (g_cfg.waveletSubMode == WVL_SUB_COMPRESS) {
        char path[64] = "";
        if (app_run_wavelet_compress_ram(0.015f, path, sizeof(path))) {
          ui_display_toast("Comprimido .wvl OK!", 1600);
        } else {
          ui_display_toast("Requiere RAM + SD", 1500);
        }
      } else {
        dsp_wavelet_run_benchmark();
        ui_display_toast("Bench enviado por Serie", 1600);
      }
      break;
    }
    case MODE_TEST_TONE: {
      if (s_toneCursor == 0 && audio_synth_get_current_track() == 0 && audio_synth_is_playing()) {
        // Si el tono puro ya esta sonando, rotar frecuencia preset (100Hz..8kHz)
        s_toneFreqIdx = (int8_t)((s_toneFreqIdx + 1) % kNumTonePresets);
        audio_synth_set_tone_freq(kTonePresets[s_toneFreqIdx]);
        char msg[32];
        snprintf(msg, sizeof(msg), "Tono -> %.0f Hz", kTonePresets[s_toneFreqIdx]);
        ui_display_toast(msg, 1000);
      } else if ((uint8_t)s_toneCursor != audio_synth_get_current_track()) {
        if (s_toneCursor == 0) audio_synth_set_tone_freq(kTonePresets[s_toneFreqIdx]);
        audio_synth_play_track((uint8_t)s_toneCursor);
      } else {
        audio_synth_toggle_pause();
      }
      break;
    }
    case MODE_CONFIG_DSP: {
      switch (s_cfgCursor) {
        case 0: g_cfg.eqEnabled = !g_cfg.eqEnabled; break;
        case 1: {
          DspFilterType nf = (DspFilterType)(((int)g_cfg.filterType + 1) % (int)FLT_COUNT);
          g_cfg.filterType = nf;
          dsp_filters_set_type(nf);
          break;
        }
        case 2: {
          uint32_t nextFs = (g_cfg.recSampleRate == 22050) ? 16000
                          : (g_cfg.recSampleRate == 16000) ? 44100 : 22050;
          g_cfg.recSampleRate = nextFs;
          app_apply_sample_rate(nextFs);
          break;
        }
        case 3:
          g_cfg.recFormat = (g_cfg.recFormat == REC_FMT_WAV_PCM) ? REC_FMT_IMA_ADPCM : REC_FMT_WAV_PCM;
          break;
        case 4: g_cfg.recFxEnabled = !g_cfg.recFxEnabled; break;
        case 5: g_cfg.preAtten6dB  = !g_cfg.preAtten6dB;  break;
        case 6:
          g_cfg.quant8BitSim = !g_cfg.quant8BitSim;
          audio_i2s_set_quant8_sim(g_cfg.quant8BitSim);
          break;
      }
      break;
    }
  }
}

static void on_long_press() {
  ui_pots_dismiss_overlay();
  if (g_appMode == MODE_MENU) {
    s_volOverlay = !s_volOverlay;
  } else {
    s_volOverlay = false;
    app_enter_mode(MODE_MENU);
  }
}

static void poll_encoder_and_button() {
  int64_t rawCnt = s_encoder.getCount();
  int64_t stepPos = (rawCnt >= 0) ? (rawCnt / 2) : ((rawCnt - 1) / 2);
  int64_t delta = stepPos - s_lastEncStep;
  if (delta != 0) {
    s_lastEncStep = stepPos;
#if ENC_INVERT_DIR
    delta = -delta;
#endif
    on_encoder_delta((int)delta);
  }

  bool raw = digitalRead(PIN_ENC_SW);
  uint32_t now = millis();
  if (raw != s_btnPrevRaw) {
    s_btnDebounceMs = now;
    s_btnPrevRaw = raw;
  }
  if ((now - s_btnDebounceMs) > 25) {
    if (raw != s_btnStable) {
      s_btnStable = raw;
      if (s_btnStable == LOW) {
        s_btnDownMs   = now;
        s_longHandled = false;
      } else if (!s_longHandled) {
        on_short_click();
      }
    } else if (s_btnStable == LOW && !s_longHandled && (now - s_btnDownMs) >= 550) {
      s_longHandled = true;
      on_long_press();
    }
  }
}

void ui_display_init() {
  pinMode(PIN_TFT_BL, OUTPUT);
  digitalWrite(PIN_TFT_BL, HIGH);

  s_spiDisplay.begin(PIN_TFT_SCK, -1, PIN_TFT_MOSI, PIN_TFT_CS);
  s_tft.init(TFT_WIDTH, TFT_HEIGHT, SPI_MODE0);
  s_tft.setSPISpeed(TFT_SPI_HZ);
  s_tft.setRotation(TFT_ROTATION);
  s_tft.fillScreen(C_BG);

  if (s_canvas.begin()) {
    Serial.println("[UI] Sprite PSRAM 240x240 RGB565 (115 KB) inicializado -> 0 parpadeo");
  } else {
    Serial.println("[UI][WARN] Sin memoria para sprite; usando dibujo directo");
  }

  ESP32Encoder::useInternalWeakPullResistors = puType::up;
  s_encoder.attachHalfQuad(PIN_ENC_CLK, PIN_ENC_DT);
  s_encoder.setFilter(1023);
  s_encoder.clearCount();
  s_lastEncStep = 0;
  pinMode(PIN_ENC_SW, INPUT_PULLUP);

  ui_pots_init();
  float b = 0, m = 0, t = 0;
  ui_pots_get_db(&b, &m, &t);
  dsp_eq_update_gains(b, m, t);
}

void ui_display_update() {
  poll_encoder_and_button();

  // Actualizar potenciometros ADC1 (S1=6 Graves, S2=5 Medios, S3=4 Agudos)
  if (!g_cfg.eqOverrideSerial) {
    float b = 0, m = 0, t = 0;
    if (ui_pots_update(&b, &m, &t)) {
      dsp_eq_update_gains(b, m, t);
    }
  }

  // Limitar tasa de refresco a ~30 FPS (33 ms) para fluidez sin saturar SPI
  uint32_t now = millis();
  if ((now - s_lastFrameMs) < 33) return;
  s_lastFrameMs = now;

  AppMode curMode = g_appMode;
  if (curMode != s_prevRenderMode) {
    s_prevRenderMode = curMode;
    s_vuPeakHold     = 0.0f;
    s_micPeakHold    = 0.0f;
  }

  Adafruit_GFX& g = s_canvas.ready() ? (Adafruit_GFX&)s_canvas : (Adafruit_GFX&)s_tft;
  g.fillScreen(C_BG);

  switch (curMode) {
    case MODE_MENU:       render_menu(g);       break;
    case MODE_PLAYER_SD:  render_player(g);     break;
    case MODE_RECORD_SD:  render_record_sd(g);  break;
    case MODE_RECORD_RAM: render_record_ram(g); break;
    case MODE_MONITOR:    render_monitor(g);    break;
    case MODE_WAVELET:    render_wavelet(g);    break;
    case MODE_TEST_TONE:  render_test_tone(g);  break;
    case MODE_CONFIG_DSP: render_config_dsp(g); break;
  }

  // Overlay interactivo de curva EQ durante 1.4 s tras girar cualquier potenciometro
  uint32_t lastPotMs = ui_pots_last_change_ms();
  if (lastPotMs > 0 && (now - lastPotMs) < 1400 && !s_volOverlay) {
    draw_live_eq_overlay(g);
  }

  // Toast flotante superior
  if (now < s_toastUntilMs && s_toastText[0] != '\0') {
    g.fillRoundRect(14, 194, 212, 22, 5, 0x036B);
    g.drawRoundRect(14, 194, 212, 22, 5, C_ACCENT);
    g.setTextSize(1);
    g.setTextColor(C_TEXT);
    g.setCursor(22, 201);
    g.print(s_toastText);
  }

  // Volcado unico big-endian zero-copy al ST7789 por SPI2 @ 40 MHz
  if (s_canvas.ready()) {
    s_tft.startWrite();
    s_tft.setAddrWindow(0, 0, TFT_WIDTH, TFT_HEIGHT);
    s_tft.writePixels(s_canvas.rawBuffer(), (uint32_t)TFT_WIDTH * (uint32_t)TFT_HEIGHT, true, true);
    s_tft.endWrite();
  }
}
