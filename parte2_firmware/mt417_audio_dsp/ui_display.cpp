#include "ui_display.h"
#include "pinout_config.h"
#include "audio_synth.h"
#include "audio_i2s.h"

#include <SPI.h>
#include <Adafruit_GFX.h>
#include <Adafruit_ST7789.h>
#include <ESP32Encoder.h>

// Paleta de colores RGB565
static constexpr uint16_t COL_BG        = 0x0841; // Gris pizarra muy oscuro
static constexpr uint16_t COL_HEADER    = 0x10A4; // Azul marino
static constexpr uint16_t COL_ROW_EVEN  = 0x0862;
static constexpr uint16_t COL_ROW_ODD   = 0x0C83;
static constexpr uint16_t COL_CURSOR    = 0x1A75; // Azul electrico seleccion
static constexpr uint16_t COL_VOL_BOX   = 0x036B; // Teal resaltado modo volumen
static constexpr uint16_t COL_ACCENT    = 0x07FF; // Cian
static constexpr uint16_t COL_PLAY      = 0x2EE9; // Verde brillante
static constexpr uint16_t COL_PAUSE     = 0xFDA0; // Ambar
static constexpr uint16_t COL_RED       = 0xF986; // Rojo suave VU
static constexpr uint16_t COL_YELLOW    = 0xFFE0; // Amarillo VU
static constexpr uint16_t COL_TEXT      = 0xFFFF; // Blanco
static constexpr uint16_t COL_MUTED     = 0x94B2; // Gris claro
static constexpr uint16_t COL_BORDER    = 0x2966;

enum UiMode {
  UI_MODE_BROWSE = 0,
  UI_MODE_VOLUME
};

// Bus SPI2 (FSPI) dedicado a la pantalla (deja HSPI/SPI3 libre para MicroSD)
static SPIClass s_spiDisplay(FSPI);
static Adafruit_ST7789 s_tft(&s_spiDisplay, PIN_TFT_CS, PIN_TFT_DC, PIN_TFT_RST);
static ESP32Encoder s_encoder;

// Estado de interfaz
static UiMode  s_uiMode       = UI_MODE_BROWSE;
static uint8_t s_cursorIdx    = 2; // Comienza resaltando "3. Himno Alegria"
static int64_t s_lastStepPos  = 0;

// Estado anterior para redibujo parcial sin parpadeo
static bool    s_prevPlaying  = false;
static uint8_t s_prevVol      = 255;
static uint8_t s_prevTrack    = 255;
static uint8_t s_prevCursor   = 255;
static UiMode  s_prevMode     = (UiMode)255;
static uint32_t s_lastMeterMs = 0;

// Maquina de estados del pulsador SW del encoder
static bool     s_btnPrevRaw   = HIGH;
static bool     s_btnStable    = HIGH;
static uint32_t s_btnDebounceMs = 0;
static uint32_t s_btnDownMs    = 0;
static bool     s_longHandled  = false;

static void drawHeader() {
  bool playing = audio_synth_is_playing();
  uint8_t vol = audio_i2s_get_volume();

  s_tft.fillRect(0, 0, TFT_WIDTH, 34, COL_HEADER);
  s_tft.drawFastHLine(0, 34, TFT_WIDTH, COL_BORDER);

  // Titulo izquierdo
  s_tft.setTextSize(1);
  s_tft.setTextColor(COL_ACCENT);
  s_tft.setCursor(8, 6);
  s_tft.print("MT417 AUDIO");

  s_tft.setTextColor(playing ? COL_PLAY : COL_PAUSE);
  s_tft.setCursor(8, 19);
  s_tft.print(playing ? "> REPRODUCIENDO" : "|| EN PAUSA");

  // Pastilla de volumen derecha
  uint16_t pillBg = (s_uiMode == UI_MODE_VOLUME) ? COL_VOL_BOX : 0x18E5;
  uint16_t pillBorder = (s_uiMode == UI_MODE_VOLUME) ? COL_ACCENT : COL_BORDER;
  s_tft.fillRoundRect(142, 5, 92, 24, 4, pillBg);
  s_tft.drawRoundRect(142, 5, 92, 24, 4, pillBorder);

  s_tft.setTextColor((s_uiMode == UI_MODE_VOLUME) ? COL_ACCENT : COL_TEXT);
  s_tft.setCursor(150, 13);
  s_tft.printf("VOL: %3u%%", vol);
}

static void drawTrackRow(uint8_t idx) {
  const uint16_t rowY = 40 + idx * 23;
  const uint16_t rowH = 22;
  const bool isCursor = (idx == s_cursorIdx);
  const bool isActive = (idx == audio_synth_get_current_track());
  const bool isPlaying = isActive && audio_synth_is_playing();

  uint16_t bg = isCursor ? COL_CURSOR : ((idx % 2 == 0) ? COL_ROW_EVEN : COL_ROW_ODD);
  s_tft.fillRect(4, rowY, TFT_WIDTH - 8, rowH, bg);

  if (isCursor) {
    s_tft.fillRect(4, rowY, 4, rowH, COL_ACCENT);
  }

  const SynthTrackInfo& info = audio_synth_get_track_info(idx);
  s_tft.setTextSize(1);
  s_tft.setTextColor(isCursor ? COL_TEXT : (isActive ? COL_PLAY : COL_MUTED));
  s_tft.setCursor(14, rowY + 7);
  s_tft.print(info.name);

  // Indicador de pista activa a la derecha
  if (isActive) {
    s_tft.setCursor(206, rowY + 7);
    s_tft.setTextColor(isPlaying ? COL_PLAY : COL_PAUSE);
    s_tft.print(isPlaying ? "[>]" : "[=]");
  }
}

static void drawInfoBar() {
  uint8_t activeIdx = audio_synth_get_current_track();
  const SynthTrackInfo& activeInfo = audio_synth_get_track_info(activeIdx);

  s_tft.fillRect(0, 180, TFT_WIDTH, 22, COL_BG);
  s_tft.drawFastHLine(0, 179, TFT_WIDTH, COL_BORDER);

  s_tft.setTextSize(1);
  s_tft.setTextColor(COL_MUTED);
  s_tft.setCursor(8, 187);
  if (s_uiMode == UI_MODE_VOLUME) {
    s_tft.setTextColor(COL_ACCENT);
    s_tft.print("MODO VOLUMEN: Gira para ajustar");
  } else {
    s_tft.print(activeInfo.subtitle);
  }
}

static void drawMeters() {
  // Barra de progreso fina (y=202)
  float prog = audio_synth_get_progress();
  if (prog < 0.0f) prog = 0.0f;
  if (prog > 1.0f) prog = 1.0f;
  int progW = (int)(prog * (TFT_WIDTH - 16));
  s_tft.fillRect(8, 202, progW, 3, COL_ACCENT);
  s_tft.fillRect(8 + progW, 202, (TFT_WIDTH - 16) - progW, 3, 0x18E5);

  // Vumetro segmentado en tiempo real (y=208..217)
  float peak = audio_i2s_get_peak();
  constexpr int NUM_SEGS = 20;
  constexpr int SEG_W = 9;
  constexpr int SEG_GAP = 2;
  int activeSegs = (int)roundf(peak * NUM_SEGS);
  if (activeSegs > NUM_SEGS) activeSegs = NUM_SEGS;

  for (int s = 0; s < NUM_SEGS; ++s) {
    int sx = 10 + s * (SEG_W + SEG_GAP);
    uint16_t col = 0x18E5;
    if (s < activeSegs) {
      if (s < 12) col = COL_PLAY;
      else if (s < 17) col = COL_YELLOW;
      else col = COL_RED;
    }
    s_tft.fillRect(sx, 208, SEG_W, 8, col);
  }
}

static void drawFooter() {
  s_tft.fillRect(0, 222, TFT_WIDTH, 18, COL_HEADER);
  s_tft.drawFastHLine(0, 221, TFT_WIDTH, COL_BORDER);
  s_tft.setTextSize(1);
  s_tft.setTextColor(COL_MUTED);
  s_tft.setCursor(6, 227);
  if (s_uiMode == UI_MODE_VOLUME) {
    s_tft.print("GIRO: +/- Vol   CLICK: Volver a lista");
  } else {
    s_tft.print("GIRO:Menu  CLICK:Play  MANT:Volumen");
  }
}

void ui_display_init() {
  // Encender luz de fondo
  pinMode(PIN_TFT_BL, OUTPUT);
  digitalWrite(PIN_TFT_BL, HIGH);

  // Iniciar SPI2 dedicado a pantalla
  s_spiDisplay.begin(PIN_TFT_SCK, -1, PIN_TFT_MOSI, PIN_TFT_CS);
  s_tft.init(TFT_WIDTH, TFT_HEIGHT, SPI_MODE0);
  s_tft.setSPISpeed(24000000); // 24 MHz estable en PCB perforada/cables
  s_tft.setRotation(TFT_ROTATION);
  s_tft.fillScreen(COL_BG);

  // Configurar encoder rotativo con filtro antirrebote por hardware PCNT
  ESP32Encoder::useInternalWeakPullResistors = puType::up;
  s_encoder.attachHalfQuad(PIN_ENC_CLK, PIN_ENC_DT);
  s_encoder.setFilter(1023);
  s_encoder.clearCount();
  s_lastStepPos = 0;

  pinMode(PIN_ENC_SW, INPUT_PULLUP);

  // Dibujo inicial completo
  drawHeader();
  uint8_t n = audio_synth_get_track_count();
  for (uint8_t i = 0; i < n; ++i) {
    drawTrackRow(i);
  }
  drawInfoBar();
  drawMeters();
  drawFooter();

  s_prevPlaying = audio_synth_is_playing();
  s_prevVol     = audio_i2s_get_volume();
  s_prevTrack   = audio_synth_get_current_track();
  s_prevCursor  = s_cursorIdx;
  s_prevMode    = s_uiMode;
}

static void handleEncoderRotation() {
  // En attachHalfQuad, cada paso fisico (detent) equivale normalmente a 2 cuentas
  int64_t rawCount = s_encoder.getCount();
  int64_t stepPos = rawCount / 2;
  int64_t delta = stepPos - s_lastStepPos;
  if (delta == 0) return;

  s_lastStepPos = stepPos;
#if ENC_INVERT_DIR
  delta = -delta;
#endif

  if (s_uiMode == UI_MODE_BROWSE) {
    int count = (int)audio_synth_get_track_count();
    int next = ((int)s_cursorIdx + (int)delta) % count;
    if (next < 0) next += count;
    s_cursorIdx = (uint8_t)next;
    Serial.printf("[UI] Cursor -> %s\n", audio_synth_get_track_info(s_cursorIdx).name);
  } else {
    int vol = (int)audio_i2s_get_volume() + (int)delta * 5;
    if (vol < 0) vol = 0;
    if (vol > 100) vol = 100;
    audio_i2s_set_volume((uint8_t)vol);
    Serial.printf("[UI] Volumen -> %d%%\n", vol);
  }
}

static void handleEncoderButton() {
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
        // Pulsacion iniciada
        s_btnDownMs = now;
        s_longHandled = false;
      } else {
        // Pulsacion liberada -> si no fue long press, es click corto
        if (!s_longHandled) {
          if (s_uiMode == UI_MODE_VOLUME) {
            s_uiMode = UI_MODE_BROWSE;
            Serial.println("[UI] Salida modo volumen");
          } else {
            if (s_cursorIdx != audio_synth_get_current_track()) {
              audio_synth_play_track(s_cursorIdx);
              Serial.printf("[UI] Reproduciendo pista %u: %s\n",
                            s_cursorIdx, audio_synth_get_track_info(s_cursorIdx).name);
            } else {
              audio_synth_toggle_pause();
              Serial.printf("[UI] %s\n", audio_synth_is_playing() ? "PLAY" : "PAUSA");
            }
          }
        }
      }
    } else if (s_btnStable == LOW && !s_longHandled && (now - s_btnDownMs) >= 550) {
      // Long press detectado -> alternar modo volumen
      s_longHandled = true;
      s_uiMode = (s_uiMode == UI_MODE_BROWSE) ? UI_MODE_VOLUME : UI_MODE_BROWSE;
      Serial.printf("[UI] Modo -> %s\n", (s_uiMode == UI_MODE_VOLUME) ? "VOLUMEN" : "NAVEGACION");
    }
  }
}

void ui_display_update() {
  handleEncoderRotation();
  handleEncoderButton();

  bool playing  = audio_synth_is_playing();
  uint8_t vol   = audio_i2s_get_volume();
  uint8_t track = audio_synth_get_current_track();

  if (playing != s_prevPlaying || vol != s_prevVol || s_uiMode != s_prevMode) {
    drawHeader();
  }

  if (s_cursorIdx != s_prevCursor || track != s_prevTrack || playing != s_prevPlaying) {
    if (s_prevCursor < audio_synth_get_track_count()) drawTrackRow(s_prevCursor);
    if (s_prevTrack < audio_synth_get_track_count() && s_prevTrack != s_prevCursor) {
      drawTrackRow(s_prevTrack);
    }
    drawTrackRow(s_cursorIdx);
    if (track != s_cursorIdx) drawTrackRow(track);
  }

  if (track != s_prevTrack || s_uiMode != s_prevMode) {
    drawInfoBar();
  }

  if (s_uiMode != s_prevMode) {
    drawFooter();
  }

  uint32_t now = millis();
  if ((now - s_lastMeterMs) >= 50) {
    s_lastMeterMs = now;
    drawMeters();
  }

  s_prevPlaying = playing;
  s_prevVol     = vol;
  s_prevTrack   = track;
  s_prevCursor  = s_cursorIdx;
  s_prevMode    = s_uiMode;
}
