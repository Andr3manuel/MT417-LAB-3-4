#pragma once
#include <Arduino.h>

/**
 * Inicializa la pantalla TFT ST7789 (SPI2 / FSPI), la luz de fondo
 * y el encoder rotativo (GPIO + PCNT).
 */
void ui_display_init();

/**
 * Procesa entradas del encoder, pulsador y actualiza la pantalla ST7789.
 * Llamar periodicamente desde la tarea UI (ej. cada 20 ms).
 */
void ui_display_update();
