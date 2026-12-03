#pragma once
#include <Arduino.h>

// =============================================================================
// MT417 - Laboratorio 3-4: Mapa de Pines para ESP32-S3 Dev Module
// Coincide con hardware/ARQUITECTURA_PROTOTIPO.md
// =============================================================================

// --- Pantalla TFT 1.54" SPI ST7789 (240x240) - Bus SPI2 (FSPI) ---
#define PIN_TFT_SCK   12
#define PIN_TFT_MOSI  11
#define PIN_TFT_CS    10
#define PIN_TFT_DC     9
#define PIN_TFT_RST    8
#define PIN_TFT_BL     7
#define TFT_WIDTH     240
#define TFT_HEIGHT    240
#define TFT_ROTATION   0   // Ajustar 0, 1, 2 o 3 segun orientacion en tu caja

// --- Encoder Rotativo de 5 Pines (Navegacion) ---
#define PIN_ENC_CLK    1
#define PIN_ENC_DT     2
#define PIN_ENC_SW    42   // Activo en bajo (INPUT_PULLUP)
#define ENC_INVERT_DIR 1   // 1 = sentido horario baja en menu y sube volumen

// --- Amplificador I2S MAX98357A + Altavoz 4 ohm 2W - Bus I2S1 (TX) ---
#define PIN_I2S_TX_BCLK  39
#define PIN_I2S_TX_LRC   40
#define PIN_I2S_TX_DIN   41

// --- Parametros de Audio ---
#define AUDIO_SAMPLE_RATE    44100
#define AUDIO_BLOCK_FRAMES   512     // ~11.6 ms por bloque a 44.1 kHz
#define DEFAULT_VOLUME_PCT   100     // Arranca al 100% digital (0 dBFS) para maxima potencia

// =============================================================================
// Pines Reservados para Siguientes Etapas (MicroSD, Mic INMP441, Potenciometros)
// =============================================================================
// MicroSD (SPI3): SCK=14, MISO=13, MOSI=21, CS=47  (Alimentar a 3.3V!)
// Mic INMP441 (I2S0): SCK=15, WS=16, SD=17
// Potenciometros EQ (ADC1): Graves=4, Medios=5, Agudos=6
// Boton Auxiliar: GPIO 18
