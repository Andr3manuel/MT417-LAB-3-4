#pragma once
#include <Arduino.h>

// =============================================================================
// MT417 - Laboratorio 3-4: Mapa de Pines Verificado contra PCB Rev 1.0
// Referencia: hardware/esquematico/Schematic_PDS-PCB_2026-12-03.pdf
// Placa: ESP32-S3-DevKitC-1 N16R8 (16 MB Flash, 8 MB OPI PSRAM)
// =============================================================================

// --- Pantalla TFT 1.54" SPI ST7789 (240x240) - Bus SPI2 (FSPI) ---
#define PIN_TFT_SCK      12
#define PIN_TFT_MOSI     11
#define PIN_TFT_CS       10
#define PIN_TFT_DC        9
#define PIN_TFT_RST       8
#define PIN_TFT_BL        7
#define TFT_WIDTH       240
#define TFT_HEIGHT      240
#define TFT_ROTATION      0
#define TFT_SPI_HZ 40000000   // 40 MHz para volcado de sprite PSRAM a 30+ FPS

// --- Encoder Rotativo KY-040 (Unico control de navegacion) ---
#define PIN_ENC_CLK       1
#define PIN_ENC_DT        2
#define PIN_ENC_SW       42   // Activo en bajo (INPUT_PULLUP)
#define ENC_INVERT_DIR    1   // 1 = horario baja en menu y sube valor

// --- Amplificador I2S MAX98357A + Altavoz 4 ohm 2W - Bus I2S1 (TX) ---
#define PIN_I2S_TX_BCLK  39
#define PIN_I2S_TX_LRC   40
#define PIN_I2S_TX_DIN   41

// --- Microfono MEMS I2S INMP441 - Bus I2S0 (RX) ---
#define PIN_MIC_SCK      15
#define PIN_MIC_WS       16
#define PIN_MIC_SD       17

// --- Lector MicroSD 3.3V - Bus SPI3 (HSPI, independiente del TFT) ---
#define PIN_SD_SCK       14
#define PIN_SD_MISO      13
#define PIN_SD_MOSI      21
#define PIN_SD_CS        47
#define SD_SPI_HZ  20000000

// --- Potenciometros Ecualizador 3 Bandas (ADC1) ---
// Verificado contra PCB: S1=GPIO6 (Graves), S2=GPIO5 (Medios), S3=GPIO4 (Agudos)
#define PIN_POT_BASS      6   // S1
#define PIN_POT_MID       5   // S2
#define PIN_POT_TREBLE    4   // S3

// --- Parametros de Audio y Memoria ---
#define AUDIO_BLOCK_FRAMES       256    // Baja latencia (~11.6 ms @ 22.05 kHz, ~5.8 ms @ 44.1 kHz)
#define AUDIO_MAX_BLOCK_FRAMES   512
#define DEFAULT_REC_SAMPLE_RATE  22050  // Evita degeneracion high-shelf 8 kHz (Prob. 9b) y ejercita cambio fs vs 44.1 kHz (Prob. 11d)
#define DEFAULT_PLAY_SAMPLE_RATE 44100
#define DEFAULT_VOLUME_PCT       100    // Arranca al 100% (0 dBFS) para volumen pleno
#define MAX_VOLUME_PCT           150    // Hasta 150% (+6.8 dB boost digital con soft-clipping)
#define DEFAULT_MONITOR_VOL_PCT  60     // Punto de partida audible en modo Monitorear
#define RAM_REC_SECONDS          6      // >= 5 s exigidos en Problema 10e (alojado en PSRAM)
#define SD_REC_RING_BYTES        262144 // 256 KB PSRAM (> 5 s de margen ante picos de latencia SD)
#define MAX_MEDIA_FILES          48
