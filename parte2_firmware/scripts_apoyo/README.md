# Scripts de Apoyo a la Parte II (`parte2_firmware/scripts_apoyo/`)

Colocar aquí los scripts auxiliares en MATLAB o Python solicitados en la Parte II:
- **Problema 8d:** Script MATLAB que diseña el filtro paso-bajo FIR (`N=64`, Hamming, `fc=4 kHz`, `fs=16 kHz`) y el biquad Butterworth de segundo orden, y exporta los coeficientes en precisión simple como cabecera C (`filter_coeffs.h`).
- **Problema 10c:** Implementación de referencia en MATLAB o Python del codificador y decodificador **IMA ADPCM** (`nBlockAlign = 256` bytes) para validar la implementación en C del ESP32 bit a bit.
- **Problema 7 / 9 / 11 / 13:** Scripts de análisis de grabaciones del ESP32 (PSD de Welch con ponderación A, estimador $\hat{H}(f)$, THD y curva tasa-distorsión comparativa).
