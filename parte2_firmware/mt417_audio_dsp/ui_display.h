#pragma once
#include <Arduino.h>
#include <stdint.h>

// =============================================================================
// MT417 - Laboratorio 3-4 (Problema 12a): Interfaz Grafica ST7789 + Encoder
// Renderizado completo en sprite PSRAM (PsramCanvas16) sin parpadeo a 30+ FPS,
// navegacion de 7 modos por encoder rotativo y curva EQ en vivo con S1/S2/S3.
// =============================================================================

void ui_display_init();
void ui_display_update();
void ui_display_toast(const char* msg, uint32_t durationMs = 1600);
void ui_display_notify_sd_changed();
