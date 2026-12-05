#pragma once
#include "app_state.h"
#include <stddef.h>
#include <stdint.h>

// =============================================================================
// MT417 - Laboratorio 3-4 (Problema 8)
// Banco de filtros FIR (N=64 Hamming) e IIR (biquads esp-dsp Forma Directa II)
// con recalculo dinamico por transformacion bilineal y benchmark de ciclos.
// =============================================================================

void        dsp_filters_init(uint32_t sampleRate);
void        dsp_filters_set_rate(uint32_t sampleRate);
void        dsp_filters_set_type(DspFilterType type);
void        dsp_filters_reset_state();
void        dsp_filters_process(const float* in, float* out, size_t len);
void        dsp_filters_benchmark();
const char* dsp_filter_name(DspFilterType type);
