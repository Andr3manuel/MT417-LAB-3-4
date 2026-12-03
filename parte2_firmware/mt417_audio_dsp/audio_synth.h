#pragma once
#include <Arduino.h>
#include <stddef.h>
#include <stdint.h>

enum TrackTimbre {
  TIMBRE_PURE_SINE = 0,
  TIMBRE_LOG_SWEEP,
  TIMBRE_WARM_BELL,
  TIMBRE_RETRO_CHIP
};

struct SynthTrackInfo {
  const char* name;
  const char* subtitle;
  TrackTimbre timbre;
};

/**
 * Inicializa el motor de sintesis de audio.
 */
void audio_synth_init();

/**
 * Cantidad total de pistas de prueba/melodias integradas.
 */
uint8_t audio_synth_get_track_count();

/**
 * Devuelve metadatos de la pista solicitada.
 */
const SynthTrackInfo& audio_synth_get_track_info(uint8_t index);

/**
 * Selecciona una pista y comienza a reproducirla desde el inicio.
 */
void audio_synth_play_track(uint8_t index);

/**
 * Alterna reproduccion / pausa en la pista actual.
 */
void audio_synth_toggle_pause();

/**
 * Detiene la reproduccion.
 */
void audio_synth_stop();

/**
 * Retorna el indice de la pista actualmente seleccionada.
 */
uint8_t audio_synth_get_current_track();

/**
 * Retorna true si el audio esta reproduciendose activamente.
 */
bool audio_synth_is_playing();

/**
 * Retorna el progreso [0.0, 1.0] de la melodia o ciclo actual.
 */
float audio_synth_get_progress();

/**
 * Genera el siguiente bloque de muestras mono flotantes [-1.0, 1.0].
 * Retorna true si genero audio activo, false si esta en pausa.
 */
bool audio_synth_render_block(float* outMono, size_t numFrames, uint32_t sampleRate);
