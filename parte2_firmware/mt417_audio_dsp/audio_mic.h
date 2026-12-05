#pragma once
#include <Arduino.h>
#include <stddef.h>
#include <stdint.h>

// =============================================================================
// MT417 - Laboratorio 3-4 (Problema 7: Adquisicion INMP441 por I2S0 RX)
// Palabra de 24 bits justificada a la izquierda en ranuras de 32 bits (canal L),
// conversion a punto flotante [-1, 1] y filtro paso-alto DC de 1.er orden (20 Hz).
// =============================================================================

bool     audio_mic_init(uint32_t sampleRate);
bool     audio_mic_set_sample_rate(uint32_t sampleRate);
uint32_t audio_mic_get_sample_rate();

size_t   audio_mic_read_block(float* outMono, size_t numFrames, uint32_t timeoutMs);
void     audio_mic_reset_hpf();
float    audio_mic_get_peak_dbfs();
