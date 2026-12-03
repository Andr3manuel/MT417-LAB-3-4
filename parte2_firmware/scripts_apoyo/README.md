# Scripts de Apoyo a la Parte II (`parte2_firmware/scripts_apoyo/`)

Scripts auxiliares en MATLAB y Python para diseñar coeficientes, validar bit a bit el códec embebido y analizar las grabaciones generadas por el ESP32-S3:

| Archivo | Problema | Descripción y Uso |
| :--- | :---: | :--- |
| `export_filter_coeffs.m` | **Prob. 8d** | Diseña en MATLAB el FIR paso-bajo `N=64` (Hamming, `fc=4 kHz`) para `16`, `22.05` y `44.1 kHz` y el biquad Butterworth de 2.º orden; grafica magnitud, fase y retardo de grupo y exporta `../mt417_audio_dsp/filter_coeffs.h` alineado a 16 bytes (68 taps). |
| `ima_adpcm_ref.py` | **Prob. 10c** | Implementación de referencia bit-exacta en Python del codificador/decodificador **IMA ADPCM** (`wFormatTag=0x0011`, `nBlockAlign=256`, 505 muestras/bloque). Incluye autoprueba: `python ima_adpcm_ref.py --self-test`. |
| `ima_adpcm_ref.m` | **Prob. 10c** | Implementación equivalente en MATLAB del codificador/decodificador IMA ADPCM de referencia. |
| `analyze_parte2.py` | **Prob. 7d, 8e, 9d, 11e** | Analiza grabaciones `.wav` del ESP32-S3: PSD de Welch con ponderación A (`noise`), estimador $\hat{H}(f)=\hat{S}_{xy}/\hat{S}_{xx}$ desde WAV estéreo `[x, y]` (`tf`), y THD/SNR de tono 1 kHz (`thd`). Autoprueba: `python analyze_parte2.py --self-test`. |
