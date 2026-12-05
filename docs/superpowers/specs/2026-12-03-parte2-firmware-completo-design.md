# Diseño de Firmware Completo — Parte II y Sección de Investigación (MT417 Lab 3-4)

**Fecha:** 2026-12-03  
**Plataforma:** ESP32-S3-DevKitC N16R8 (16 MB Flash, 8 MB OPI PSRAM, Xtensa LX7 dual-core @ 240 MHz)  
**Entorno:** Arduino-ESP32 `3.3.12` (ESP-IDF v5.5.5, `espressif__esp-dsp` 1.8.0, `chmorgan__esp-libhelix-mp3` 1.0.3)  
**Alcance:** Problemas 7 a 13 completos (`parte2_firmware/mt417_audio_dsp/` + `parte2_firmware/scripts_apoyo/`)

---

## 1. Intención y Motivación

Completar el sistema embebido autónomo de grabación, filtrado, ecualización, compresión, reproducción y análisis Wavelet en tiempo real sobre el hardware físico ya diseñado (PCB `PDS-PCB Rev 1.0` y gabinete 3D en SolidWorks). El firmware debe permitir tanto la demostración fluida y sin cortes en el prototipo físico (video de 3–5 min y sustentación oral) como la extracción reproducible de todas las mediciones cuantitativas exigidas por los Problemas 7 a 13 sin necesidad de reflashear entre pruebas.

---

## 2. Objetivos, No-Objetivos y Anti-Objetivos

### Objetivos
- Cubrir el 100% de los requisitos embebidos de los **Problemas 7 a 12** (adquisición `INMP441`, filtros `esp-dsp`, ecualizador paramétrico 3 bandas con potenciómetros `ADC1`, grabación `WAV PCM` e `IMA ADPCM` en `microSD` + grabación ≥ 5 s en PSRAM, reproductor `MP3`/`WAV`/`ADPCM` en tiempo real, modo *Monitorear*, validación 30 min y telemetría de latencia/memoria/CPU).
- Cubrir el 100% del **Problema 13** (*Modo Wavelet*: DWT/IDWT *lifting* Haar y `db2` con $J=5$, $N=1024$, visualización de energía por octava en tiempo real, *denoising* Donoho-Johnstone y compresor wavelet por umbralado + cuantización + codificación entrópica).
- Mantener una única fuente de verdad compilable con `arduino-cli` y el core `esp32 3.3.12` ya instalado localmente.
- Proveer los scripts auxiliares en `parte2_firmware/scripts_apoyo/` (diseño/exportación de coeficientes en MATLAB, referencia bit-exacta IMA ADPCM en Python y MATLAB, y análisis de mediciones).

### No-Objetivos
- Migración a ESP-IDF nativo (`idf.py`) o integración del códec opcional LC3/Opus (`esp_audio_codec`, Prob. 10f).
- Rediseño del hardware/PCB ni modificación de la Parte I (`parte1_mp3/`).
- Soporte de conectividad Wi-Fi/BLE (la radio se mantiene apagada para minimizar ruido y consumo).

### Anti-Objetivos (Fallas inaceptables incluso si compila)
- Clics o estallidos audibles al mover potenciómetros del EQ o al cambiar frecuencia de muestreo entre una canción MP3 (`44.1 kHz`) y una grabación (`22.05 / 16 kHz`).
- Subdesbordamientos (`underruns`) de I²S o bloqueos del audio causados por el redibujo de la pantalla `ST7789` o latencia de escritura de la `microSD`.
- Pines incorrectos respecto al esquemático `Schematic_PDS-PCB_2026-12-03.pdf` (en particular, invertir Graves/Agudos en los potenciómetros).
- Fallos de alineación de memoria al invocar `dsps_fir_f32_aes3` en ESP32-S3.

---

## 3. Restricciones de Hardware y Software

### 3.1 Mapa de Pines Verificado contra `Schematic_PDS-PCB_2026-12-03.pdf`

| Subsistema | Bus / Periférico | Señales y GPIOs | Notas críticas |
| :--- | :--- | :--- | :--- |
| **TFT ST7789 240×240** | SPI2 (`FSPI`) | `SCK=12`, `MOSI=11`, `CS=10`, `DC=9`, `RST=8`, `BL=7` | 24 MHz estable |
| **Encoder KY-040** | GPIO + PCNT | `CLK=1`, `DT=2`, `SW=42` (`INPUT_PULLUP`) | Único control de navegación (GPIO 18 libre/no conectado) |
| **MAX98357A (Altavoz 4 Ω)** | `I2S_NUM_1` (TX) | `BCLK=39`, `LRC=40`, `DIN=41` | Mono clase D, 16 bits Philips; `SD` flotante = `(L+R)/2` |
| **INMP441 (Micrófono)** | `I2S_NUM_0` (RX) | `SCK=15`, `WS=16`, `SD=17` | 24 bits en ranura de 32 bits, canal izquierdo (`L/R` a GND) |
| **MicroSD (3.3 V)** | SPI3 (`HSPI`) | `CLK=14`, `MISO=13`, `MOSI=21`, `CS=47` | Bus SPI independiente del TFT |
| **Potenciómetros EQ** | `ADC1` | **`S1=GPIO6` (Graves)**, **`S2=GPIO5` (Medios)**, **`S3=GPIO4` (Agudos)** | Confirmado por el usuario contra PCB; calibración `analogReadMilliVolts` |

### 3.2 Restricciones de Plataforma (ESP32-S3 + Arduino-ESP32 3.3.12)
1. **Sin DAC interno de 8 bits:** El ESP32-S3 no posee periférico DAC interno (a diferencia del ESP32 clásico LX6). Para la comparación del Problema 11(e), el firmware proveerá un modo de **cuantización uniforme de 8 bits por software** sobre el tono de 1 kHz enviado al `MAX98357A` (para medir SNR/THD comparativa 16 bits vs 8 bits en el mismo camino acústico) y documentará la diferencia de hardware del S3.
2. **Alineación SIMD en `esp-dsp`:** `dsps_fir_f32_aes3` en ESP32-S3 exige que el número de coeficientes sea múltiplo de 4, que los arreglos `coeffs` y `delay` estén alineados a 16 bytes (`alignas(16)`), y que `delay` tenga longitud `coeffs_len + 4`. Para el FIR orden `N=64` (65 coeficientes reales), se rellena con 3 ceros finales a `68` coeficientes (`68 % 4 == 0`).
3. **Convención de `dsps_biquad_f32`:** `esp-dsp` implementa Forma Directa II con `coef[5] = { b0, b1, b2, a1, a2 }` normalizados a `a0 = 1`, siguiendo $H(z) = \frac{b_0 + b_1 z^{-1} + b_2 z^{-2}}{1 + a_1 z^{-1} + a_2 z^{-2}}$.
4. **PSRAM disponible:** 8 MB OPI PSRAM (`ps_malloc`), usada para el búfer circular de grabación SD (128 KB–256 KB) y el búfer de grabación de 6 s en RAM (Prob. 10e), manteniendo las tareas, pilas y bloques DSP activos en SRAM interna rápida.

---

## 4. Enfoques Evaluados y Decisión

1. **Opción A — Firmware modular único en Arduino-ESP32 + consola serie de mediciones *(Elegida)*:** mantiene el proyecto `parte2_firmware/mt417_audio_dsp/`, reutiliza `esp-dsp` 1.8.0 y `libhelix-mp3` 1.0.3 ya precompilados en `Arduino-ESP32 3.3.12`, integra los 7 modos en pantalla y ofrece comandos serie para sacar todas las métricas sin reflashear.
2. **Opción B — Firmware de demo + sketches separados de benchmark:** más simple por archivo, pero obliga a reflashear varias veces durante pruebas y sustentación y duplica drivers/pinout.
3. **Opción C — Migración a ESP-IDF nativo (`idf.py`):** permitiría `esp_audio_codec` (LC3/Opus opcional), pero no está instalado localmente y rompe la base ya probada en Arduino.

---

## 5. Arquitectura del Sistema

### 5.1 Estrategia de Frecuencias de Muestreo (Prob. 7a, 9b, 11d, 13c)
- **Grabación y Monitoreo por defecto:** `22050 Hz` (`Nyquist = 11.025 kHz`). Resuelve la degeneración del *high-shelf* a `8 kHz` ($\omega_0 = 2\pi \cdot 8000 / 22050 \approx 2.28 < \pi$) y difiere de los MP3 a `44.1 kHz`, lo que ejercita explícitamente la reconfiguración dinámica de `I2S1` del Prob. 11(d).
- **Tasas seleccionables en Configuración:** `16000 Hz` (requerida para el FIR $N=64$ del Prob. 8d y la partición exacta por octavas Wavelet del Prob. 13c; a `16 kHz`, la banda *high-shelf* del EQ se desplaza automáticamente a `6000 Hz` para evitar $\omega_0 = \pi, \alpha = 0$), `22050 Hz` y `44100 Hz`.
- **Reproducción SD:** `I2S1` se reconfigura automáticamente a la tasa de la cabecera del archivo (`WAV`, `ADPCM` o trama `MP3`) aplicando rampa de silencio (*fade-out/fade-in*) y recalculando coeficientes del EQ y filtro activo sin clics.

### 5.2 Tareas FreeRTOS y Sincronización (Código 2 de la guía)

| Tarea | Núcleo | Prioridad | Pila | Responsabilidad |
| :--- | :---: | :---: | :---: | :--- |
| `task_dsp` | **Core 1** | **5** (máx.) | 8192 B | Cadena de audio en tiempo real: decodificación (o lectura RX/PSRAM/Synth) → filtro `esp-dsp` → EQ 3 biquads (doble banco atómico) → limitador → `I2S1 TX`; o procesamiento DWT/IDWT en Modo Wavelet |
| `task_i2s_rx` | **Core 0** | **4** | 4096 B | Lectura DMA de `I2S0` (`INMP441`, 32 bits → 24 bits → `float`), filtro HPF DC 1er orden ($f_c = 20\text{ Hz}$), alimentación al búfer circular PSRAM de entrada |
| `task_sd_io` | **Core 0** | **3** | 8192 B | Escritura en bloques múltiplos de 512 B (`WAV PCM` / `IMA ADPCM`) desde el búfer circular de grabación; lectura precargada desde `microSD` hacia búfer de reproducción; medición de latencia SD |
| `task_ui` | **Core 0** | **2** | 6144 B | Lectura calibrada y filtrada de potenciómetros `ADC1` (`S1/S2/S3`), actualización del banco inactivo de coeficientes del EQ, máquina de estados del encoder, renderizado parcial `ST7789` (~20–30 Hz) |
| `task_cli` | **Core 0** | **1** | 6144 B | Consola serie no bloqueante (`115200 bps`) para ejecutar benchmarks, barridos, capturas de silencio, diagnósticos de memoria/CPU y pruebas de estrés |

### 5.3 Mecanismos de Sincronización, Flujo de Datos y Memoria
- **Intercambio sin clics del EQ (Código 2):** estructura `eq_bank_t { float coef[3][5]; }` en arreglo doble `bank[2]` + índice atómico `activeBank` + bandera `pendingSwap`. `task_ui` calcula los nuevos coeficientes en `bank[1 - active]` (manteniendo intactos los estados `w[3][2]` continuos en `task_dsp` para evitar saltos de estado) y publica el cambio; `task_dsp` conmuta al inicio del siguiente bloque.
- **Flujo de Grabación SD (`MODE_RECORD_SD`):** durante la grabación, `I2S1 TX` permanece silenciado (evita realimentación acústica dentro del gabinete). Por defecto se graba la señal limpia post-HPF de 20 Hz (`Rec FX: OFF`, necesario para ruido de fondo Prob. 7d y SNR limpia Prob. 10d), con opción `Rec FX: ON` en Config DSP si se desea grabar con filtro+EQ aplicados. El flujo respeta la división dual-core de la Figura 2: `task_i2s_rx` (Core 0) → cola/búfer de entrada → `task_dsp` (Core 1: aplica FX si `Rec FX=ON` y ejecuta el codificador `IMA ADPCM` en bloques de 505 muestras → 256 B cuando el formato es ADPCM) → búfer circular de salida en PSRAM (`256 KB`, > 5 s de margen frente a picos de latencia SD) → `task_sd_io` (Core 0: escribe en múltiplos exactos de 512 B).
- **Búfer de grabación en RAM (Prob. 10e, PSRAM):** `6 segundos` a la tasa activa (`22050 * 6 * 2 = 264.6 KB` en `int16_t`; hasta `529.2 KB` a `44.1 kHz`), alojado en PSRAM (`ps_malloc`) con justificación cuantitativa frente a SRAM interna.
- **Búfer de reproducción SD → DSP:** `StreamBuffer` de `32 KB` para PCM/ADPCM o búfer de lectura de `8 KB` + ventana `MAINBUF_SIZE` para `libhelix-mp3`.
- **Captura de pruebas cuantitativas (Prob. 7c, 8e, 9d, 11e, 12b):**
  - **Barrido digital (`sweep`, Prob. 8e y 9d):** loopback puramente digital interno en `task_dsp` (aísla los filtros/EQ de la acústica del gabinete); excita con barrido logarítmico o ruido blanco y guarda en SD un WAV estéreo `/rec/SWEEP_XY.wav` con canal L = entrada `x[n]` y canal R = salida `y[n]` para estimar $\hat{H}(f) = \hat{S}_{xy}/\hat{S}_{xx}$ en `analyze_parte2.py`, además de imprimir tabla rápida de magnitud por Monitor Serie.
  - **Prueba THD acústica (`thd_capture [8bit]`, Prob. 11e):** operación *full-duplex* simultánea `I2S1 TX` (tono puro 1 kHz, 16 bits o cuantizado a 8 bits por software) + `I2S0 RX` (`INMP441`) durante 3 s, guardando `/rec/THD_16B.wav` o `/rec/THD_8B.wav` en microSD.
  - **Latencia en `MODE_MONITOR` (Prob. 12b):** instrumentación con `esp_timer_get_time()` que descompone período DMA RX, tiempo de bloque DSP y profundidad de cola DMA TX (en ms), más comando de captura de impulso.

---

## 6. Diseño Modular (`parte2_firmware/mt417_audio_dsp/`)

1. **`pinout_config.h`**: Pines exactos de la PCB, constantes de tamaño de bloque (`AUDIO_BLOCK_FRAMES = 256` o `512` según modo, con `256` por defecto para baja latencia en *Monitorear* y `512` en grabación/reproducción), y límites de memoria.
2. **`app_state.h`**: Enumeraciones de modos del sistema (`MODE_PLAYER_SD`, `MODE_RECORD_SD`, `MODE_RECORD_RAM`, `MODE_MONITOR`, `MODE_WAVELET`, `MODE_TEST_TONE`), tipo de filtro activo, formato de grabación (`WAV_PCM` / `WAV_ADPCM`), frecuencia activa, ganancias EQ, y estadísticas en vivo (ciclos CPU, underruns, latencia SD, pico RX/TX).
3. **`audio_i2s.h / .cpp`** (*I²S1 TX — MAX98357A*): Driver ESP-IDF v5 (`driver/i2s_std.h`), reconfiguración segura de frecuencia de muestreo (`audio_i2s_set_sample_rate()`), control de volumen maestro, rampa suave anti-clic en cambios de modo/tasa, contador de subdesbordamientos, vúmetro de salida y opción de cuantización 8-bit para prueba del Prob. 11(e).
4. **`audio_mic.h / .cpp`** (*Prob. 7 — I²S0 RX — INMP441*): Driver `driver/i2s_std.h` en `I2S_NUM_0` (ranura de 32 bits, canal izquierdo), desplazamiento aritmético `sample >> 8` (24 bits con signo) a `float` normalizado `[-1, 1]`, filtro paso-alto DC de primer orden $y[n] = x[n] - x[n-1] + R\,y[n-1]$ con $R = e^{-2\pi f_c / f_s}$ ($f_c = 20\text{ Hz}$), cálculo de nivel RMS/pico en dBFS y medida de latencia DMA.
5. **`filter_coeffs.h` + `dsp_filters.h / .cpp`** (*Prob. 8 — Filtros `esp-dsp`*):
   - Banco seleccionable en tiempo real (todos los IIR como biquads de 2.º orden recalculados dinámicamente por transformación bilineal al cambiar `fs`, más 3 tablas FIR pre-exportadas en `filter_coeffs.h` para mantener `fc = 4 kHz` en `16 / 22.05 / 44.1 kHz`):
     - `0: BYPASS`
     - `1: FIR LPF N=64` (ventana Hamming, `fc = 4 kHz`, 65 taps rellenos a 68 para alineación de 16 B en `dsps_fir_f32_aes3`, con tablas para `16`, `22.05` y `44.1 kHz`)
     - `2: IIR Butterworth LPF` (2.º orden, `fc = 4 kHz`, `Q = 0.7071`)
     - `3: IIR Chebyshev Tipo I HPF` (2.º orden, rizado `1 dB`, `fc = 300 Hz`)
     - `4: IIR Bandpass` (2.º orden, `f0 = 1000 Hz`, `Q = 1.5`)
     - `5: IIR Notch` (2.º orden, rechazo de red eléctrica `f0 = 60 Hz`, `Q = 10.0`)
   - Implementación mediante `dsps_fir_f32` y `dsps_biquad_f32`.
   - Rutina de benchmark `dsp_filters_benchmark()` que mide ciclos por muestra usando `esp_cpu_get_cycle_count()` comparando `dsps_fir_f32_aes3` vs `dsps_fir_f32_ansi` y `dsps_biquad_f32_aes3` vs `dsps_biquad_f32_ansi`, además de prueba de respuesta con barrido digital.
6. **`dsp_eq.h / .cpp` + `ui_pots.h / .cpp`** (*Prob. 9 — EQ 3 bandas + Potenciómetros ADC1*):
   - Fórmulas de Bristow-Johnson (Low-Shelf `200 Hz`, Peaking `1000 Hz`, High-Shelf `8000 Hz` o `6000 Hz` si `fs ≤ 16 kHz`, `Q = 0.707`, ganancias `[-12, +12] dB`).
   - Recálculo automático cuando cambia `fs` o algún potenciómetro cambia > `0.25 dB` (histéresis + filtro EMA sobre `analogReadMilliVolts` en GPIO 6, 5 y 4).
   - Estrategia de margen (*headroom*): preatenuación configurable (`-6 dB` opcional) + limitador suave `tanhf` en salida para evitar recorte duro a `+12 dB`.
   - Activación/desactivación instantánea (`EQ ON/OFF`) desde menú.
7. **`ima_adpcm.h / .cpp`** (*Prob. 10c — IMA ADPCM desde cero en C*):
   - Codificador y decodificador puro en C sin bibliotecas externas, tablas estándar de 89 pasos (`stepTable`) e índices (`indexTable`).
   - Bloques de `nBlockAlign = 256` bytes: cabecera de 4 bytes (`int16_t pred`, `uint8_t stepIdx`, `uint8_t reserved=0`) + 252 bytes = 504 nibbles (LSN primero, conforme a Microsoft WAVE `0x0011`) → **505 muestras por bloque** (razón de compresión exacta $1010/256 \approx 3.945:1$).
   - Benchmark integrado de ciclos/muestra y SNR/SNR segmentada.
8. **`sd_storage.h / .cpp`** (*Prob. 10a, 10e — MicroSD + Grabación WAV/ADPCM + 5 s RAM*):
   - Montaje `SD` en bus `SPI3` (`14, 13, 21, 47`) a `20 MHz`.
   - Escritura de cabeceras `RIFF/WAV` estándar para PCM (`wFormatTag = 0x0001`) e IMA ADPCM (`wFormatTag = 0x0011`, incluyendo bloque `fact` obligatorio) con escritura en múltiplos de 512 B y actualización de tamaños al cerrar.
   - Estadísticas de latencia de escritura por bloque (promedio, p95, p99, máximo en ms) para el ensayo de 60 s.
   - Escáner de archivos reproducibles (`.mp3`, `.wav`, `.wvl`) y gestor de nombres automáticos `/rec/REC_001.wav` / `/rec/ADP_001.wav`.
   - Grabadora de 6 s en PSRAM (`ram_rec_start`, `ram_rec_stop`, `ram_rec_play`) con aplicación en tiempo real del EQ y filtro durante la reproducción.
9. **`audio_player.h / .cpp`** (*Prob. 11 — Reproductor MP3, WAV y ADPCM*):
   - Decodificador MP3 de punto fijo mediante `libhelix-mp3` (`MP3InitDecoder`, `MP3FindSyncWord`, `MP3Decode`, salto automático de etiquetas ID3v2).
   - Decodificadores WAV PCM (16 bits mono/estéreo) e IMA ADPCM (`0x0011`).
   - Mezcla estéreo a mono `(L + R) * 0.5f` **antes** del filtrado y EQ (mitad de costo computacional al ser el `MAX98357A` monofónico).
   - Telemetría por trama: tiempo de decodificación (µs), tiempo de DSP (µs), carga de CPU y conteo de subdesbordamientos.
10. **`dsp_wavelet.h / .cpp`** (*Prob. 13 — Wavelets embebidas*):
    - DWT e IDWT en C por esquema ***lifting*** para **Haar** y **Daubechies-4 (`db2`)** con $J = 5$ niveles sobre tramas de $N = 1024$ muestras.
    - Implementación de referencia por convolución para medir y comparar ciclos por trama contra *lifting* y verificar reconstrucción perfecta (MSE $\approx 10^{-12}$ en float32).
    - **Submodo 1 — Energía por octava en tiempo real (`WVL_LIVE_SPECTRUM`):** opera concurrentemente como derivación (*tap*) de `audio_player` (pista SD seleccionada o sintetizador reproduciéndose en `I2S1 TX`): acumula bloques de 1024 muestras en `task_dsp`, calcula energía por nivel (`d1..d5`, `a5`) en dB y publica las 6 barras a `task_ui` (con etiquetas de banda según `fs`, ej. `16 kHz`: `4–8k, 2–4k, 1–2k, 500–1k, 250–500, 0–250 Hz`) y opcionalmente por puerto serie.
    - **Submodo 2 — *Denoising* Donoho-Johnstone (`WVL_DENOISE`, procesamiento por lotes):** se ejecuta en modo offline (con `I2S1 TX` en silencio durante el cálculo para no generar underruns) sobre la grabación en PSRAM (o el último archivo `/rec/*.wav` seleccionado), aplicando $\hat{\sigma} = \text{MAD}(d_1)/0.6745$, $\lambda = \hat{\sigma}\sqrt{2\ln N}$ y umbralado suave con **solapamiento y suma (OLA 50% con ventana Hann)**; guarda el resultado en búfer PSRAM alterno y `/rec/DENOISE.wav` para escuchar A/B instantáneo (*Original* vs *Wavelet Denoise* vs *Filtro Lineal Prob. 8*).
    - **Submodo 3 — Compresor Wavelet (`WVL_COMPRESS`, procesamiento por lotes):** sobre el búfer PSRAM o un `.wav` de SD, ejecuta DWT `db2` $J=5$ → umbralado → cuantización uniforme (paso `q` configurable) → codificación entrópica RLE de ceros + empaquetado de coeficientes no nulos en archivo `.wvl`, reconstruye para reportar tasa (kbit/s), razón de compresión y SNR frente a ADPCM, y permite reproducir el `.wvl` directamente desde *Reproducir SD*.
    - **Submodo 4 — Benchmark Wavelet (`WVL_BENCH`):** ejecuta verificación de reconstrucción perfecta y tabla de ciclos *lifting* vs convolución para Haar y `db2`.
11. **`audio_synth.h / .cpp`** (*Tonos, barrido logarítmico, ruido blanco y melodías de prueba*): Extiende el módulo existente añadiendo tono puro configurable (100 Hz–8 kHz para Prob. 7c y 1 kHz para Prob. 11e), ruido blanco y barrido logarítmico (Prob. 8e y 9d).
12. **`ui_display.h / .cpp`** (*Prob. 12a — Interfaz TFT ST7789 con Sprite Full-Screen en PSRAM + Encoder*):
    - **Renderizado sin parpadeo vía Sprite en PSRAM (`PsramCanvas16`):** subclase ligera de `Adafruit_GFX` cuyo *framebuffer* completo `240×240 RGB565` (`115.2 KB`) se aloja en PSRAM (`ps_malloc`, ~1.4% de los 8 MB disponibles). Toda la escena (fondos, barras de VU con *peak-hold*, curva de ecualización en vivo, barras Wavelet, overlay de potenciómetros) se dibuja primero en memoria y se transfiere a la `ST7789` en una sola ráfaga SPI (`startWrite` → `setAddrWindow` → `writePixels` → `endWrite` a 40 MHz, ~23 ms por cuadro → 30+ FPS fluidos y **cero parpadeo**), manteniendo el proyecto 100% autocontenido en el repositorio (sin depender de `User_Setup.h` externos de `TFT_eSPI`).
    - Navegación con un único encoder: **Giro** = mover cursor / ajustar parámetro; **Clic corto** = entrar / ejecutar / Play-Pausa; **Pulsación larga (≥ 0.55 s)** = volver al menú principal (o entrar a Volumen desde el menú raíz).
    - **Pantallas:**
      1. *Menú Principal* (7 opciones claras + barra superior con modo, volumen, estado SD y EQ ON/OFF).
      2. *Reproducir SD* (lista de `.mp3/.wav/.wvl`, progreso, formato/tasa, VU con *peak-hold*, filtro/EQ en vivo).
      3. *Grabar SD* (selector `WAV PCM` / `IMA ADPCM`, tasa, contador de tiempo, nivel dBFS, indicador REC rojo).
      4. *Grabar 5 s RAM* (flujo directo `Grabar → Reproducir con EQ → Denoise DWT`).
      5. *Monitorear* (micrófono → filtro → EQ → altavoz en tiempo real, con **mitigación de acople por ganancia conservadora `35%` + compuerta de ruido `-48 dBFS` + limitador suave `tanhf` + HPF/Notch activables** — sin AEC adaptativo para no penalizar la latencia del Prob. 12b).
      6. *Modo Wavelet* (selector Haar/`db2`, submodos: *Espectro 6 Octavas en vivo*, *Denoise grabación*, *Compresor .wvl* y *Benchmark*).
      7. *Tono / Pruebas y Config DSP* (activar/desactivar EQ, `Rec FX ON/OFF`, elegir filtro del Prob. 8, elegir `fs`, tonos 100 Hz–8 kHz, ruido blanco, barrido, modo 8-bit).
    - **Overlay de EQ en vivo:** barra inferior compacta permanente + vista interactiva con barras/curva de respuesta al girar `S1/S2/S3` mostrando `B`, `M`, `T` en dB.
13. **`serial_cli.h / .cpp`**: Intérprete de comandos serie (`help`, `status`, `bench_filters`, `bench_adpcm`, `bench_wavelet`, `rec_silence [seg]`, `sd_latency [seg]`, `sweep`, `thd_capture [8bit]`, `tone <hz> [8bit]`, `eq <b_db> <m_db> <t_db>`, `filter <0..5>`, `stress [min]`, `wvl_denoise`, `wvl_comp <q>`). El comando **`stress [min]`** (por defecto 30 min, Prob. 12d) ejecuta un **secuenciador automatizado multimodo** que rota cada 2 min entre *Monitorear*, *Grabar SD* (archivo rotativo temporal `/rec/_stress.wav` eliminado al terminar), *Grabar/Reproducir RAM*, *Reproducir SD/Synth* y *Wavelet Spectrum*, registrando cada 30 s en formato CSV: memoria SRAM/PSRAM libre y mínima, *stack high-water mark* por tarea, carga CPU, subdesbordamientos I²S y errores SD.

---

## 7. Scripts de Apoyo (`parte2_firmware/scripts_apoyo/`)

1. **`export_filter_coeffs.m`** (MATLAB — Prob. 8d): diseña el FIR paso-bajo orden `N=64` (Hamming, `fc=4 kHz`, `fs=16 kHz`) y el biquad Butterworth 2.º orden, grafica magnitud, fase y retardo de grupo, y genera `parte2_firmware/mt417_audio_dsp/filter_coeffs.h`.
2. **`ima_adpcm_ref.py`** y **`ima_adpcm_ref.m`** (Prob. 10c): codificador/decodificador IMA ADPCM de referencia (`nBlockAlign=256`, `wFormatTag=0x0011`) con prueba de verificación bit-a-bit y cálculo de SNR / SNR segmentada.
3. **`analyze_parte2.py`** (Prob. 7, 9, 11, 13): procesa grabaciones `.wav` del ESP32 y registros CSV del Monitor Serie para generar métricas y gráficas (PSD de Welch con ponderación A, $\hat{H}(f) = \hat{S}_{xy}/\hat{S}_{xx}$, THD, latencia SD y curva tasa-distorsión Wavelet vs ADPCM).

---

## 8. Decisiones Delegadas al Implementador

- Paleta exacta de colores secundarios, iconos simples y espaciado en píxeles de las subpantallas TFT (respetando la estética oscura actual de `ui_display.cpp` y redibujo parcial sin parpadeo).
- Formato exacto de las tablas ASCII/CSV impresas por `serial_cli.cpp` siempre que sean fáciles de copiar a Python/MATLAB.
- Nombres internos de archivos temporales de prueba y estructura de carpetas auxiliares en la `microSD` (`/rec`, `/music`).
