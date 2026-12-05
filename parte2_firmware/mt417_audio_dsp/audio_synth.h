#pragma once
#include <Arduino.h>
#include <stddef.h>
#include <stdint.h>

// =============================================================================
// MT417 - Laboratorio 3-4: Generador de Senales de Prueba y Melodias
// Incluye tonos puros configurables (100 Hz - 8 kHz, Prob. 7c/11e), ruido blanco
// y barrido logaritmico (Prob. 8e/9d) ademas de melodias de demostracion.
// =============================================================================

enum TrackTimbre {
  TIMBRE_PURE_SINE = 0,
  TIMBRE_LOG_SWEEP,
  TIMBRE_WHITE_NOISE,
  TIMBRE_WARM_BELL,
  TIMBRE_RETRO_CHIP
};

struct SynthTrackInfo {
  const char* name;
  const char* subtitle;
  TrackTimbre timbre;
};

void                  audio_synth_init();
uint8_t               audio_synth_get_track_count();
const SynthTrackInfo& audio_synth_get_track_info(uint8_t index);
void                  audio_synth_play_track(uint8_t index);
void                  audio_synth_toggle_pause();
void                  audio_synth_stop();
uint8_t               audio_synth_get_current_track();
bool                  audio_synth_is_playing();
float                 audio_synth_get_progress();

// Control directo de frecuencia de tono puro (pista 0) y barrido digital finito
void audio_synth_set_tone_freq(float hz);
float audio_synth_get_tone_freq();
void audio_synth_start_finite_sweep(float fStart, float fEnd, float durationSec, uint32_t sampleRate);
bool audio_synth_render_finite_sweep(float* outMono, size_t numFrames, uint32_t sampleRate, bool* finished);

bool audio_synth_render_block(float* outMono, size_t numFrames, uint32_t sampleRate);
