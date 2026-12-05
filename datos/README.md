# Datos, señales de prueba y resultados (`datos/`)

> No mover ni renombrar los `.wav` ni las `fig_problema*.png` de esta carpeta: `main_parte1.m` y `parte1_mp3/test_problema*.m` los leen y escriben aquí.

## Parte I
- **Señales de prueba** (PCM 16 bits, 44,1 kHz, mono): `tono_puro.wav`, `musica_densa.wav`, `transitorio.wav`.
- **Problema 5:** `salida_tono_128k.mp3`, `reconstruido_tono_128k.wav`, `corrupt_ber_1e-05.mp3`, `corrupt_ber_1e-04.mp3`.
- **Figuras** `fig_problema1_*.png` … `fig_problema6_*.png` (15 en total), generadas por `main_parte1.m`.
- **Problema 6:** `tabla_problema6_comparativa.csv` (códec propio vs. LAME a 64/96/128/192 kbit/s).
- `pruebas_escucha/`: 12 estímulos `.wav` y `ejecutar_mushra.m`. Las puntuaciones de oyentes están pendientes.

## Parte II (`mediciones_parte2/`)
Mediciones reales en el ESP32-S3 por puerto serie: `mediciones_esp32_hardware.txt` (registro completo), `benchmarks_ciclos_esp32.csv`, `presupuesto_memoria_cpu.csv`, `latencia_microsd.csv`, `stress_5min.csv` y `wavelet_tasa_distorsion.csv`.
