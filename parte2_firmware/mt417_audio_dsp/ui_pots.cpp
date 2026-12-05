#include "ui_pots.h"
#include "pinout_config.h"
#include <math.h>

static const uint8_t kPotPins[3] = {PIN_POT_BASS, PIN_POT_MID, PIN_POT_TREBLE};

// Rango util calibrado en mV del ADC1 del ESP32-S3 (0..3.3V con atenuacion 11dB)
static constexpr float kMvMin          = 120.0f;
static constexpr float kMvMax          = 3100.0f;
static constexpr float kEmaAlpha       = 0.10f; // Suavizado fuerte contra ruido SPI/Clase-D
static constexpr float kHystDb         = 0.65f; // Histeresis para actualizar EQ sin temblor
static constexpr float kOverlayTrigDb  = 1.00f; // Umbral minimo para abrir ventana emergente EQ
static constexpr float kCenterSnap     = 0.75f; // Zona muerta central -> 0.0 dB exacto

static float    s_emaMv[3]        = {1610.0f, 1610.0f, 1610.0f};
static float    s_publishedDb[3]  = {0.0f, 0.0f, 0.0f};
static float    s_overlayRefDb[3] = {0.0f, 0.0f, 0.0f};
static uint32_t s_lastRawMv[3]    = {1610, 1610, 1610};
static uint32_t s_lastChangeMs    = 0;
static uint32_t s_initMs          = 0;
static bool     s_initialized     = false;

// Media recortada de 16 muestras: descarta los 2 picos mas altos y 2 mas bajos
static float read_pin_mv_trimmed(uint8_t pin) {
  constexpr int N = 16;
  uint16_t vals[N];
  for (int i = 0; i < N; ++i) {
    vals[i] = (uint16_t)analogReadMilliVolts(pin);
  }
  // Ordenamiento por insercion rapido (N=16)
  for (int i = 1; i < N; ++i) {
    uint16_t key = vals[i];
    int j = i - 1;
    while (j >= 0 && vals[j] > key) {
      vals[j + 1] = vals[j];
      j--;
    }
    vals[j + 1] = key;
  }
  uint32_t sum = 0;
  for (int i = 2; i < N - 2; ++i) {
    sum += vals[i];
  }
  return (float)sum / (float)(N - 4);
}

static float mv_to_db(float mv) {
  if (mv < kMvMin) mv = kMvMin;
  if (mv > kMvMax) mv = kMvMax;
  float norm = (mv - kMvMin) / (kMvMax - kMvMin); // [0.0, 1.0]
  float db = (norm * 24.0f) - 12.0f;              // [-12.0, +12.0] dB
  if (fabsf(db) < kCenterSnap) db = 0.0f;
  // Cuantizacion en pasos limpios de 0.5 dB para estabilidad visual y auditiva
  return roundf(db * 2.0f) * 0.5f;
}

void ui_pots_init() {
  analogReadResolution(12);
  for (int i = 0; i < 3; ++i) {
    analogSetPinAttenuation(kPotPins[i], ADC_11db);
    float mv = read_pin_mv_trimmed(kPotPins[i]);
    s_emaMv[i]        = mv;
    s_lastRawMv[i]    = (uint32_t)mv;
    s_publishedDb[i]  = mv_to_db(mv);
    s_overlayRefDb[i] = s_publishedDb[i];
  }
  s_lastChangeMs = 0;
  s_initMs       = millis();
  s_initialized  = true;
}

bool ui_pots_update(float* bassDb, float* midDb, float* trebleDb) {
  if (!s_initialized) ui_pots_init();

  bool changed = false;
  bool triggerOverlay = false;

  for (int i = 0; i < 3; ++i) {
    float mv = read_pin_mv_trimmed(kPotPins[i]);
    s_lastRawMv[i] = (uint32_t)mv;
    s_emaMv[i] = kEmaAlpha * mv + (1.0f - kEmaAlpha) * s_emaMv[i];

    float candidateDb = mv_to_db(s_emaMv[i]);
    if (fabsf(candidateDb - s_publishedDb[i]) >= kHystDb) {
      s_publishedDb[i] = candidateDb;
      changed = true;
    }
    if (fabsf(s_publishedDb[i] - s_overlayRefDb[i]) >= kOverlayTrigDb) {
      s_overlayRefDb[i] = s_publishedDb[i];
      triggerOverlay = true;
    }
  }

  // Solo mostrar overlay despues de estabilizar arranque (> 1.5 s) y ante giro real >= 1.0 dB
  if (triggerOverlay && (millis() - s_initMs) > 1500) {
    s_lastChangeMs = millis();
  }

  if (bassDb)   *bassDb   = s_publishedDb[0];
  if (midDb)    *midDb    = s_publishedDb[1];
  if (trebleDb) *trebleDb = s_publishedDb[2];
  return changed;
}

void ui_pots_get_db(float* bassDb, float* midDb, float* trebleDb) {
  if (bassDb)   *bassDb   = s_publishedDb[0];
  if (midDb)    *midDb    = s_publishedDb[1];
  if (trebleDb) *trebleDb = s_publishedDb[2];
}

void ui_pots_get_raw_mv(uint32_t mvOut[3]) {
  if (!mvOut) return;
  for (int i = 0; i < 3; ++i) mvOut[i] = s_lastRawMv[i];
}

uint32_t ui_pots_last_change_ms() {
  return s_lastChangeMs;
}

void ui_pots_dismiss_overlay() {
  s_lastChangeMs = 0;
  for (int i = 0; i < 3; ++i) {
    s_overlayRefDb[i] = s_publishedDb[i];
  }
}
