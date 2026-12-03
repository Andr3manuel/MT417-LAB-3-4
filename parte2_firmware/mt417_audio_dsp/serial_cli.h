#pragma once
#include <Arduino.h>

// =============================================================================
// MT417 - Laboratorio 3-4: Consola Serie de Mediciones y Diagnostico (115200 bps)
// Permite ejecutar todas las pruebas cuantitativas (Prob. 7 a 13) y la prueba de
// resistencia multimodo de 30 minutos (Prob. 12d) sin reflashear el firmware.
// =============================================================================

void serial_cli_init();
void serial_cli_poll();
bool serial_cli_stress_active();
