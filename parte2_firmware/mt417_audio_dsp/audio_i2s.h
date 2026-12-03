#pragma once
#include <Arduino.h>
#include <stddef.h>
#include <stdint.h>

// =============================================================================
// MT417 - Laboratorio 3-4: Salida I2S1 TX hacia MAX98357A
// Soporta reconfiguracion dinamica de tasa sin clics (Prob. 11d), control de
// volumen perceptual, conteo de underruns y simulacion 8-bit (Prob. 11e).
// =============================================================================

bool     audio_i2s_init(uint32_t sampleRate);
bool     audio_i2s_set_sample_rate(uint32_t sampleRate);
uint32_t audio_i2s_get_sample_rate();

void     audio_i2s_write_mono(const float* monoSamples, size_t numFrames);
void     audio_i2s_write_silence(size_t numFrames);
void     audio_i2s_arm_fade_in();

void     audio_i2s_set_volume(uint8_t volumePct);
uint8_t  audio_i2s_get_volume();
void     audio_i2s_set_quant8_sim(bool enable);
bool     audio_i2s_get_quant8_sim();

float    audio_i2s_get_peak();
uint32_t audio_i2s_get_underruns();
void     audio_i2s_reset_underruns();
