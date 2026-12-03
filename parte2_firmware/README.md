# Parte II — Firmware ESP32-S3 (`parte2_firmware/`)

Firmware modular en tiempo real sobre **FreeRTOS (Núcleo 0: E/S, MicroSD y UI; Núcleo 1: DSP, Filtros, EQ, Códecs y DWT)** para el sistema embebido de grabación, ecualización y reproducción de audio MT417.

---

## Estructura de la Carpeta

```text
parte2_firmware/
├── README.md                  # Esta guía de compilación, uso y mapa de módulos
├── mt417_audio_dsp/           # Proyecto principal de firmware (ESP32-S3 / Arduino-ESP32 + esp-dsp)
│   ├── mt417_audio_dsp.ino    # Inicialización y tareas FreeRTOS (Core 0 / Core 1)
│   ├── pinout_config.h        # Mapa centralizado de pines (ver hardware/ARQUITECTURA_PROTOTIPO.md)
│   ├── audio_i2s.h / .cpp     # Salida I2S1 TX hacia MAX98357A + control de volumen y vúmetro
│   ├── audio_synth.h / .cpp   # Generador de tonos/chirp/melodías de prueba (Hito 1)
│   └── ui_display.h / .cpp    # Interfaz TFT 1.54" ST7789 (240x240) + Encoder rotativo
└── scripts_apoyo/             # Scripts MATLAB/Python de apoyo a Parte II (coeficientes .h, ref. ADPCM)
```

---

## Mapa de Módulos vs. Problemas de la Rúbrica (Problemas 7 a 13)

| Problema | Subsistemas Exigidos | Estado Actual | Módulo Previsto en `mt417_audio_dsp/` |
| :---: | :--- | :---: | :--- |
| **Prob. 7** | Adquisición `INMP441` (`I2S0 RX` 24→32 bits, float, HPF DC) + tono `MAX98357A` | 🟡 Parcial (TX listo, falta RX) | `audio_mic.h / .cpp` |
| **Prob. 8** | Filtros FIR (`N=64`) y biquad Butterworth con `esp-dsp` (`dsps_fir_f32_ae32`, `dsps_biquad_f32_ae32`) | ⬜ Pendiente | `dsp_filters.h / .cpp` + `filter_coeffs.h` |
| **Prob. 9** | Ecualizador paramétrico 3 bandas (Bristow-Johnson) + 3 potenciómetros `ADC1` calibrados + intercambio seguro | ⬜ Pendiente | `dsp_eq.h / .cpp` + `ui_pots.h / .cpp` |
| **Prob. 10** | Grabación `WAV PCM` e `IMA ADPCM` (`nBlockAlign=256`) en `microSD` + buffer 5 s en RAM/PSRAM | ⬜ Pendiente | `sd_storage.h / .cpp` + `ima_adpcm.h / .cpp` |
| **Prob. 11** | Reproductor `MP3` (punto fijo), `WAV` y `ADPCM` en tiempo real con EQ/filtros + prueba THD | ⬜ Pendiente | `audio_player.h / .cpp` |
| **Prob. 12** | Integración de modos (*Grabar*, *Reproducir*, *Monitorear*, *Wavelet*), latencia y prueba 30 min | 🟡 Base FreeRTOS | `mt417_audio_dsp.ino` + `ui_display.*` |
| **Prob. 13** | Transformada Wavelet Discreta (*lifting* Haar y `db2`, $J=5$, $N=1024$), energía por octava y *denoising* | ⬜ Pendiente | `dsp_wavelet.h / .cpp` |

---

## Cómo Compilar y Subir (Arduino IDE / CLI)

1. Abre `parte2_firmware/mt417_audio_dsp/mt417_audio_dsp.ino` en **Arduino IDE** (con core `esp32` 3.x).
2. En **Herramientas (Tools)** selecciona:
   * **Placa:** `ESP32S3 Dev Module`
   * **USB CDC On Boot:** `Enabled` *(si conectas por puerto `USB` nativo para Monitor Serie)*
   * **PSRAM:** `OPI PSRAM` o `QSPI PSRAM` *(según el modelo exacto de tu módulo S3)*
3. Librerías requeridas:
   * `Adafruit GFX Library`
   * `Adafruit ST7735 and ST7789 Library`
   * `ESP32Encoder`
   * Biblioteca `esp-dsp` (integrada en ESP-IDF / Arduino-ESP32 3.x para los Problemas 8 y 9)

---

## Controles de la Interfaz Actual (Encoder 5 pines)

* **Girar (`CLK` / `DT`):** desplaza el cursor por las pistas/modos o ajusta el volumen (`0%–100%` en pasos de `5%`).
* **Click corto (`SW`):** selecciona pista o alterna *Reproducir / Pausa*.
* **Mantener presionado (`SW` ≥ 0.55 s):** entra o sale del *Modo Volumen*.
