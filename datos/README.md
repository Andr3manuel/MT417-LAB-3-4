# Datos, Señales de Prueba y Resultados (`datos/`)

Esta carpeta almacena las señales de prueba `.wav`, los flujos `.mp3` generados, las 15 figuras de la Parte I (regenerables ejecutando `main_parte1.m` desde cualquier directorio) y las mediciones experimentales de la Parte II.

> **Importante:** No mover ni renombrar los archivos `.wav` ni las figuras `fig_problema*.png` en la raíz de `datos/`, ya que `main_parte1.m` y `parte1_mp3/test_problema*.m` los leen y escriben directamente aquí.

## Contenido Actual (Parte I)

### Señales de Prueba (PCM 16 bits, 44.1 kHz, mono)
- `tono_puro.wav` — Tono puro de 1 kHz con ruido de fondo bajo.
- `musica_densa.wav` — Fragmento musical denso.
- `transitorio.wav` — Fragmento con transitorios marcados (evaluación de pre-eco y conmutación de ventanas).

### Salidas de Validación (Problema 5)
- `salida_tono_128k.mp3` y `reconstruido_tono_128k.wav` — Codificación y decodificación propia a 128 kbit/s.
- `corrupt_ber_1e-05.mp3` y `corrupt_ber_1e-04.mp3` — Pruebas de inyección de errores de bit (BER).

### Figuras Generadas por `main_parte1.m`
- **Problema 1:** `fig_problema1_subbandas.png`, `fig_problema1_tonos.png`, `fig_problema1_reconstruccion.png`
- **Problema 2:** `fig_problema2_bark_tq.png`, `fig_problema2_senales.png`
- **Problema 3:** `fig_problema3_ventanas.png`, `fig_problema3_barrido_alias.png`, `fig_problema3_preeco.png`
- **Problema 4:** `fig_problema4_offset_mse.png`, `fig_problema4_nmr.png`, `fig_problema4_reserva_bits.png`
- **Problema 5:** `fig_problema5_errores_bits.png`
- **Problema 6:** `fig_problema6_metricas_tasa.png`, `fig_problema6_espectrogramas.png`, `fig_problema6_perfilador.png`

## Subcarpetas para Mediciones Adicionales
- `pruebas_escucha/` — Resultados tabulados (CSV) de la prueba subjetiva MUSHRA (Problema 6d, ≥ 5 oyentes) y PEAQ si aplica.
- `mediciones_parte2/` — Capturas, grabaciones `.wav`/`.adpcm` del ESP32 y tablas CSV de mediciones de los Problemas 7 a 13 (caracterización INMP441, respuesta del EQ, latencia microSD, ciclos CPU, THD, resistencia 30 min y DWT).
