# Parte II — Firmware ESP32-S3 (`parte2_firmware/`)

Firmware modular completo en tiempo real sobre **FreeRTOS dual-core** para el sistema embebido de grabación, filtrado, ecualización, compresión, reproducción y análisis Wavelet (**Problemas 7 a 13**) sobre **ESP32-S3-DevKitC-1 N16R8** (16 MB Flash, 8 MB OPI PSRAM), verificado contra [`hardware/esquematico/Schematic_PDS-PCB_2026-12-03.pdf`](../hardware/esquematico/Schematic_PDS-PCB_2026-12-03.pdf).

---

## 1. Arquitectura Dual-Core y Módulos (`mt417_audio_dsp/`)

* **Núcleo 1 (Prioridad 5):** `task_dsp` — decodificación (`libhelix-mp3`, WAV PCM, IMA ADPCM, `.wvl`), banco de filtros `esp-dsp`, ecualizador paramétrico de 3 bandas (doble banco atómico sin clics + limitador suave), codificación `IMA ADPCM`, análisis Wavelet *lifting* en vivo y salida `I²S1 TX`.
* **Núcleo 0:** `task_i2s_rx` (prio 4, `INMP441` + HPF DC 20 Hz), `task_sd_io` (prio 3, escritura 512 B y precarga `StreamBuffer`), `task_ui` (prio 2, **sprite PSRAM 240×240 sin parpadeo** + encoder + potenciómetros `ADC1`), `task_cli` (prio 1, consola serie de mediciones y prueba de 30 min).

| Problema | Subsistemas Exigidos | Estado | Módulos en `mt417_audio_dsp/` |
| :---: | :--- | :---: | :--- |
| **Prob. 7** | Adquisición `INMP441` (`I²S0 RX` 24→32 bits, `float`, HPF DC 20 Hz) + tonos `MAX98357A` | ✅ Completo | `audio_mic.*`, `audio_i2s.*`, `audio_synth.*` |
| **Prob. 8** | Filtros FIR (`N=64` Hamming alineado 16 B) e IIR (Butterworth, Chebyshev, BP, Notch) con `esp-dsp` + benchmark ciclos | ✅ Completo | `filter_coeffs.h`, `dsp_filters.*` |
| **Prob. 9** | EQ paramétrico 3 bandas (Bristow-Johnson, guarda Nyquist a 16 kHz) + 3 potenciómetros `ADC1` calibrados + curva en vivo | ✅ Completo | `dsp_eq.*`, `ui_pots.*` |
| **Prob. 10** | Grabación `WAV PCM` e `IMA ADPCM` (`nBlockAlign=256`, 505 m/bloque) en `microSD` (512 B) + buffer 6 s en PSRAM | ✅ Completo | `ima_adpcm.*`, `sd_storage.*` |
| **Prob. 11** | Reproductor `MP3` (`libhelix-mp3`), `WAV`, `ADPCM` y `.wvl` con cambio dinámico de `fs` sin clics + prueba THD | ✅ Completo | `audio_player.*`, `audio_i2s.*` |
| **Prob. 12** | Integración de 7 modos en sprite PSRAM sin parpadeo, *Monitorear* anti-acople, latencia y prueba de resistencia 30 min | ✅ Completo | `mt417_audio_dsp.ino`, `psram_canvas.h`, `ui_display.*`, `serial_cli.*` |
| **Prob. 13** | DWT/IDWT *lifting* (Haar y `db2`, $J=5$, $N=1024$), espectro 6 octavas, *denoising* Donoho-Johnstone OLA y compresor `.wvl` | ✅ Completo | `dsp_wavelet.*` |

---

## 2. Mapa de Pines Verificado (PCB `PDS-PCB Rev 1.0`)

| Periférico | Bus | GPIOs |
| :--- | :--- | :--- |
| **TFT ST7789 1.54" (240×240)** | SPI2 (`FSPI`, 40 MHz) | `SCK=12`, `MOSI=11`, `CS=10`, `DC=9`, `RST=8`, `BL=7` |
| **Encoder Rotativo KY-040** | GPIO + PCNT | `CLK=1`, `DT=2`, `SW=42` |
| **Amplificador MAX98357A** | `I²S1` (TX) | `BCLK=39`, `LRC=40`, `DIN=41` |
| **Micrófono INMP441** | `I²S0` (RX) | `SCK=15`, `WS=16`, `SD=17` (`L/R` a GND) |
| **MicroSD (3.3 V)** | SPI3 (`HSPI`, 20 MHz) | `SCK=14`, `MISO=13`, `MOSI=21`, `CS=47` |
| **Potenciómetros EQ 3 Bandas** | `ADC1` calibrado | **`S1=GPIO 6` (Graves)**, **`S2=GPIO 5` (Medios)**, **`S3=GPIO 4` (Agudos)** |

---

## 3. Compilación y Carga (Arduino IDE / `arduino-cli`)

### Configuración obligatoria en Arduino IDE (core `esp32` 3.x)
* **Placa:** `ESP32S3 Dev Module`
* **Flash Size:** `16MB (128Mb)`
* **PSRAM:** **`OPI PSRAM`** *(requerido para el sprite 240×240 sin parpadeo y la grabación de 6 s en RAM)*
* **USB CDC On Boot:** `Enabled` *(para el Monitor Serie a 115200 bps)*
* **Librerías externas:** `Adafruit GFX Library`, `Adafruit ST7735 and ST7789 Library`, `ESP32Encoder` (`esp-dsp` y `libhelix-mp3` ya vienen precompilados en el core `esp32 3.3.x`).

### Compilación por línea de comandos (`arduino-cli`)
```powershell
arduino-cli compile --fqbn "esp32:esp32:esp32s3:PSRAM=opi,FlashSize=16M,USBMode=hwcdc,CDCOnBoot=cdc" parte2_firmware/mt417_audio_dsp
```

---

## 4. Controles de Interfaz y Consola Serie (115200 bps)

### Encoder Rotativo + 3 Potenciómetros
* **Giro:** navega menús/archivos, ajusta ganancia en *Monitorear*, cambia pestañas en *Wavelet* o ajusta volumen.
* **Clic corto (`SW`):** entra al modo, reproduce/pausa, inicia/detiene grabación o alterna parámetros.
* **Pulsación larga (`SW` ≥ 0.55 s):** vuelve al Menú Principal (o activa ajuste de Volumen estando en el Menú Principal).
* **Potenciómetros `S1/S2/S3`:** ajustan Graves (`200 Hz`), Medios (`1 kHz`) y Agudos (`8 kHz` / `6 kHz` a 16 kHz) en `[-12, +12] dB` y despliegan automáticamente la **curva de respuesta en frecuencia en vivo** sobre el sprite PSRAM.

### Comandos del Monitor Serie (`help`)
* `status` — Reporte completo de SRAM/PSRAM, *stack high-water marks*, carga CPU Core 1, underruns, latencia SD y lecturas `ADC1` en mV (Prob. 12c).
* `bench_filters` / `bench_adpcm` / `bench_wavelet` — Medición exacta de ciclos por muestra/trama y verificación MSE/SNR (Prob. 8e, 10c/d, 13b).
* `rec_silence [seg]` / `sd_latency [seg]` — Captura de silencio (`/rec/SILENCE.wav`, Prob. 7d) y ensayo de latencia de escritura SD de 60 s (Prob. 10a).
* `sweep [eq|flt|both]` — Barrido digital en loopback interno guardado como WAV estéreo `[x, y]` (`/rec/SWEEP_XY.wav`) para estimar $\hat{H}(f)$ (Prob. 8e, 9d).
* `thd_capture [8bit]` / `tone <hz> [8bit]` — Tono de 1 kHz con captura acústica simultánea por `INMP441` (16-bit vs cuantización 8-bit simulada en ESP32-S3, Prob. 7c y 11e).
* `wvl_denoise` / `wvl_comp [q]` — *Denoising* Donoho-Johnstone OLA y compresión `.wvl` sobre la grabación PSRAM (Prob. 13d/e).
* `stress [min]` — Secuenciador automatizado multimodo de 30 min con telemetría CSV cada 30 s (Prob. 12d).

---

## 5. Scripts de Apoyo (`scripts_apoyo/`)

| Archivo | Problema | Función |
| :--- | :---: | :--- |
| `export_filter_coeffs.m` | **Prob. 8d** | Diseña en MATLAB el FIR `N=64` (Hamming, `fc=4 kHz`) y biquad Butterworth y exporta `filter_coeffs.h`. |
| `ima_adpcm_ref.py` / `.m` | **Prob. 10c** | Implementación de referencia bit-exacta IMA ADPCM (`nBlockAlign=256`, `505` muestras/bloque). |
| `analyze_parte2.py` | **Prob. 7d, 8e, 9d, 11e** | Calcula PSD Welch ponderada A (`noise`), $\hat{H}(f)$ desde WAV estéreo (`tf`) y THD (`thd`). |
