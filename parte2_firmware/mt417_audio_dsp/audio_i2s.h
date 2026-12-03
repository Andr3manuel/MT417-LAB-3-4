#pragma once
#include <Arduino.h>
#include <stddef.h>
#include <stdint.h>

/**
 * Inicializa el periferico I2S_NUM_1 en modo maestro transmisor (16 bits, estereo).
 */
bool audio_i2s_init(uint32_t sampleRate);

/**
 * Envia un bloque de muestras mono flotantes [-1.0, 1.0] al MAX98357A
 * duplicandolas a L/R, aplicando volumen maestro y actualizando el pico de VU.
 */
void audio_i2s_write_mono(const float* monoSamples, size_t numFrames);

/**
 * Envia silencio limpio al DMA para evitar zumbidos durante la pausa.
 */
void audio_i2s_write_silence(size_t numFrames);

/**
 * Ajusta el volumen digital maestro (0 a 100%).
 */
void audio_i2s_set_volume(uint8_t volumePct);

/**
 * Obtiene el volumen digital maestro actual (0 a 100%).
 */
uint8_t audio_i2s_get_volume();

/**
 * Retorna el nivel de pico normalizado [0.0, 1.0] para el vumetro en pantalla.
 */
float audio_i2s_get_peak();
