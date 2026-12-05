#pragma once
#include <stddef.h>
#include <stdint.h>

// =============================================================================
// MT417 - Laboratorio 3-4 (Problema 9)
// Ecualizador parametrico de 3 bandas (Bristow-Johnson: Low-Shelf 200 Hz,
// Peaking 1000 Hz, High-Shelf 8000 Hz [6000 Hz si fs <= 16 kHz], Q=0.707)
// con doble banco atomico de coeficientes sin clics y limitador suave.
// =============================================================================

void  dsp_eq_init(uint32_t sampleRate);
void  dsp_eq_set_rate(uint32_t sampleRate);
void  dsp_eq_update_gains(float bassDb, float midDb, float trebleDb);
void  dsp_eq_reset_state();
void  dsp_eq_process(float* buf, size_t len, bool eqEnabled, bool preAtten6dB);
float dsp_eq_eval_mag_db(float freqHz);
float dsp_eq_get_high_shelf_freq();
