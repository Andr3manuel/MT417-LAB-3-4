#pragma once
#include <Arduino.h>
#include <stdint.h>

// =============================================================================
// MT417 - Laboratorio 3-4 (Problema 9e: Lectura calibrada de 3 potenciometros)
// Mapa PCB verificado: S1=GPIO6 (Graves), S2=GPIO5 (Medios), S3=GPIO4 (Agudos)
// Usa ADC1 calibrado (analogReadMilliVolts) + media recortada 16x + EMA + histeresis.
// =============================================================================

void     ui_pots_init();
bool     ui_pots_update(float* bassDb, float* midDb, float* trebleDb);
void     ui_pots_get_db(float* bassDb, float* midDb, float* trebleDb);
void     ui_pots_get_raw_mv(uint32_t mvOut[3]);
uint32_t ui_pots_last_change_ms();
void     ui_pots_dismiss_overlay();
