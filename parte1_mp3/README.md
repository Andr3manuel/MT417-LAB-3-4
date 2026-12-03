# Parte I — Codificador y Decodificador MPEG-1 Layer III (`parte1_mp3/`)

Implementación en MATLAB del códec perceptual **ISO/IEC 11172-3 Layer III** (mono, 44.1 kHz, CBR 64 / 96 / 128 / 192 kbit/s) sin invocar codificadores externos dentro del flujo de codificación.

## Reproducibilidad

Ejecutar desde la raíz o desde **cualquier carpeta** (agregando la raíz al path de MATLAB):

```matlab
main_parte1
```

Esto ejecuta secuencialmente `test_problema1.m` a `test_problema6.m` y regenera las 15 figuras en `../datos/`.

## Correspondencia con el Diagrama de Bloques y Problemas 1 a 6

| Problema | Módulos Principales | Script de Validación |
| :---: | :--- | :--- |
| **Configuración / Flujo** | `mp3_encode.m`, `mp3_config.m`, `mp3_state_init.m`, `get_frame.m` | `../main_parte1.m` |
| **Problema 1** | `polyphase_analysis.m`, `polyphase_synthesis.m` | `test_problema1.m` |
| **Problema 2** | `psymodel2.m` | `test_problema2.m` |
| **Problema 3** | `hybrid_mdct.m`, `hybrid_imdct.m`, `alias_reduction.m`, `alias_reconstruction.m` | `test_problema3.m` |
| **Problema 4** | `inner_loop.m`, `outer_loop.m`, `huffman_encode.m` | `test_problema4.m` |
| **Problema 5** | `format_frame.m`, `pack_bits_msb.m`, `huffman_decode.m`, `mp3_decode.m` | `test_problema5.m` |
| **Problema 6** | Evaluación integral (tasa, SNR/segSNR/NMR, espectrogramas y perfilador) | `test_problema6.m` |

## Tablas Normativas (`tables/`)
Contiene las tablas transcritas de la norma ISO/IEC 11172-3 (`C_window.json`, `D_window.json`, `c_alias.json`, `sfb_441.json`, `psy_data.txt`, `huffcode.txt`, `huffdec.txt` y el paquete consolidado `tables_iso11172_3.mat`).

---

## Lista Detallada de Pendientes — Parte I (Problemas 1 a 6)

> **Nota para el equipo:** El códec base ya corre extremo a extremo (`main_parte1.m`) y genera 15 figuras en `../datos/`, pero quedan los siguientes ajustes técnicos, pruebas faltantes y verificaciones normativas para cumplir al 100 % con `MT417_Laboratorio_3-4_2026-II.pdf`.  
> Cada corrección debe quedar registrada en commits propios del integrante responsable (con `git config user.name` y `user.email` configurados).

### Problema 1 — Banco de Filtros Polifásico *(Responsable: Ryan)*
- [ ] **1(c) Medición de solapamiento entre subbandas:** En `test_problema1.m` ya se miden atenuación en banda de rechazo y ancho de transición, pero falta calcular y reportar explícitamente el **solapamiento entre bandas adyacentes** (frecuencia de cruce y atenuación en el cruce).
- [ ] **Formato de figuras (Sección 2):** Verificar uso de `stem` para secuencias discretas cortas (ej. energía por subbanda de tonos en `test_problema1.m`, que actualmente usa `bar`) y escala logarítmica en frecuencia cuando el contenido supera una década.

### Problema 2 — Modelo Psicoacústico II *(Responsable: Ryan)*
- [ ] **2(b) FFT de bloque corto (256 puntos):** En `psymodel2.m` actualmente solo se calcula la FFT de 1024 puntos y se fija `c(141:end) = 0.4`. Implementar las **3 FFT de 256 puntos** con ventana de Hann para bloques cortos, evaluar `c` en baja frecuencia conforme a Layer III, documentar el índice exacto de corte a `c = 0.4` y transferir `xmin`/`SMR` usando `cfg.sfb_short` cuando `blockType == 2`.

### Problema 3 — MDCT, Conmutación de Ventanas y Reducción de Alias *(Responsable: Ryan)*
- [ ] **3(b) Segunda condición de cancelación de alias asimétrica (Ec. 8):** En `test_problema3.m` solo se comprueba $w_a^2[N+n] + w_b^2[n] = 1$. Agregar la verificación numérica de $w_a[N+n]\,w_a[2N-1-n] = w_b[n]\,w_b[N-1-n]$ en todas las fronteras entre ventanas legalmente consecutivas (`Normal->Start`, `Start->Short`, `Short->Short`, `Short->Stop`, `Stop->Normal`).
- [ ] **3(f) Pre-eco real codificado a 64 kbit/s:** Actualmente `test_problema3.m` (líneas 203–247) solo aplica análisis-síntesis MDCT **sin cuantificación**. Reemplazar ese tramo para **codificar y decodificar `transitorio.wav` a 64 kbit/s** en ambos modos (forzando solo bloques largos vs. conmutación adaptativa) y medir la energía del error en los 10 ms previos al ataque (diferencia en dB).

### Problema 4 — Cuantificación No Uniforme, Lazos de Control y Huffman *(Responsable: Cesar)*
- [ ] **4(c) `preflag`, `scalefac_scale` y 3.ª condición de parada:** En `outer_loop.m` implementar el uso real de `preflag` (`pretab[sfb]`), la conmutación de `scalefac_scale` ($\text{sfm} \in \{0.5, 1\}$ según Ec. 10) y las **tres condiciones de parada** de la norma ISO/IEC 11172-3, propagando ambos campos a `format_frame.m` y `mp3_decode.m`.
- [ ] **4(d) Entropía empírica y redundancia $\bar{L} - H$ por tabla (pares y cuádruplas):**
  - En `huffman_encode.m` (`encode_count1`), evaluar tanto la **tabla 32 (A)** como la **tabla 33 (B)** y seleccionar la que minimice bits (hoy fija tabla 32).
  - En `test_problema4.m`, calcular la entropía empírica $H$, longitud media $\bar{L}$ y redundancia $\bar{L} - H$ **por tabla usada**, incluyendo los pares de `big_values` y las **cuádruplas** de `count1`.
- [ ] **4(e) Implementar `scfsi` (pendiente total):** Implementar la reutilización de factores de escala entre gránulo 1 y gránulo 2 (`scfsi` de 4 bandas) en `format_frame.m` y `mp3_decode.m`, y cuantificar en `test_problema4.m` **cuántos bits ahorra** en `musica_densa.wav`.
- [ ] **4(f) Reserva de bits real (`main_data_begin`):** Hoy `outer_loop.m` solo actualiza `st.res_bits` sin prestar bits adicionales a los gránulos con transitorios y `format_frame.m` escribe siempre `main_data_begin = 0`. Implementar el préstamo real desde la reserva cuando `PE` es alto, escribir el desplazamiento real en `main_data_begin` y soportar el *bit reservoir* en `mp3_decode.m`.

### Problema 5 — Formateo del Flujo de Bits y Decodificador *(Responsable: Cesar)*
- [ ] **5(a) CRC-16 opcional y conformidad ISO de `side_info`:**
  - Implementar opción de CRC-16 con polinomio $x^{16} + x^{15} + x^2 + 1$ (`protection_bit = 0`).
  - Corregir `format_frame.m` para cumplir estrictamente el formato ISO: escribir `scalefac_compress` acorde a `slen1`/`slen2` reales, serializar `window_switching_flag` y `block_type` (bloques cortos/inicio/parada), y codificar `region0_count`/`region1_count` en índices de bandas `sfb` menos 1.
- [ ] **5(b) Decodificación completa en `mp3_decode.m` y `huffman_decode.m`:**
  - Leer `blockType`, `preflag`, `scalefac_scale`, `scfsi`, `main_data_begin` y verificar CRC-16 si está activo.
  - Implementar el **reordenamiento de bloques cortos** en el decodificador.
  - Corregir decodificación de `count1` (actualmente `mp3_decode.m` asigna `count1 = 0`, impidiendo leer cuádruplas; según ISO se decodifican cuádruplas hasta agotar `part2_3_length`).
- [ ] **5(c) Comparación con reconstrucción local e interoperabilidad con `ffmpeg`:**
  - En `test_problema5.m`, comparar la salida de `mp3_decode.m` directamente contra la **reconstrucción local** del codificador (error ≈ 0 numérico).
  - Validar interoperabilidad ejecutando `ffmpeg -v error -i datos/salida_tono_128k.mp3 -f null -` (y sobre las 3 señales) y reportar la salida sin errores.
- [ ] **5(d) Inyección de BER solo en datos principales:** Modificar `test_problema5.m` para invertir bits exclusivamente dentro de `main_data` (sin destruir cabeceras ni `side_info`) con tasas $10^{-5}$ y $10^{-4}$, observando la propagación de errores entre tramas causada por `main_data_begin`.

### Problema 6 — Evaluación del Códec (Tasa, Distorsión, Calidad y Complejidad) *(Responsable: Liam)*
- [ ] **6(b) NMR media perceptual real:** Reemplazar la aproximación `nmr_med = -(snr_glob - 15.0)` en `test_problema6.m` (línea 90) por el cálculo real de la **NMR media [25]** comparando la energía del error por banda contra el umbral de enmascaramiento `xmin` del modelo psicoacústico.
- [ ] **6(c) Espectrogramas incluyendo transitorios:** Agregar a `test_problema6.m` el espectrograma de `transitorio.wav` a 64 kbit/s (además de `musica_densa.wav`) para mostrar claramente los tres artefactos pedidos: limitación de ancho de banda, *birdies* y **pre-eco**.
- [ ] **6(d) Prueba de escucha subjetiva MUSHRA (pendiente total):** Preparar los estímulos (original, referencia oculta, ancla paso-bajo de 3.5 kHz, nuestro MP3 y codificador de referencia), evaluar con **al menos 5 oyentes** y guardar la planilla CSV + gráfico resumen en `../datos/pruebas_escucha/`. *(Opcional bonificación: ODG con PEAQ).*
- [ ] **6(e) Comparación con codificador maduro `LAME`/`FFmpeg` (pendiente total):** Codificar las 3 señales con `ffmpeg`/`lame` a las mismas tasas (64, 96, 128, 192 kbit/s), comparar SNR, segSNR, NMR media y escucha subjetiva, y documentar qué decisiones del codificador de referencia explican la diferencia.
- [ ] **6(f) Uso del perfilador de MATLAB (`profile`):** Complementar las mediciones de `tic`/`toc` en `test_problema6.m` con `profile on` / `profile('info')` para reportar el tiempo exacto por función del codificador y decodificador y el factor de tiempo real (RTF).

### Redacción en el Informe (`../informe/main.tex` — Secciones 3, 4 y Apéndice A)
- [ ] **Ryan:** Marco Teórico (psicoacústica, banco polifásico, MDCT) y Problemas 1–3 (`1a`, `1c`, `2a–c`, `3a–d`).
- [ ] **Cesar:** Marco Teórico (cuantificación, Huffman), Problemas 4–5 (`4a`, `4d`, `4f`, `5a`, `5d`) y Apéndice A (`\lstinputlisting`).
- [ ] **Liam:** Problema 6 (`6a–f`), Portada, Resumen, Introducción, Discusión integradora, Conclusiones, integración de Parte II (insumos de Andre) y compilación final de `MT417_L34_GRUPO.pdf`.
- [ ] Verificar que `main_parte1` regenere sin errores todas las figuras y tablas desde cualquier carpeta.
