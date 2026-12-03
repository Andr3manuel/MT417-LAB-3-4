# Mediciones Experimentales de la Parte II (`datos/mediciones_parte2/`)

Guardar aquí los archivos CSV, logs serie y grabaciones de validación correspondientes a los Problemas 7 a 13:
- **Problema 7:** Respuesta en frecuencia medida del `INMP441` (100 Hz – 8 kHz) y grabación de 10 s en silencio (PSD Welch + ponderación A).
- **Problema 8:** Ciclos por muestra (`dsps_fir_f32_ae32` y `dsps_biquad_f32_ae32` vs C genérico) y barrido digital.
- **Problema 9:** Respuesta medida $\hat{H}(f)$ del ecualizador (graves, medios, agudos) y curva de calibración del `ADC1`.
- **Problema 10:** Latencia de escritura `microSD` durante 60 s, grabaciones WAV vs IMA ADPCM y comparación SNR/ciclos.
- **Problema 11:** Tiempos por trama MP3 (128 y 320 kbit/s), carga de CPU, *underruns* I²S y comparación THD `MAX98357A` vs salida de 8 bits.
- **Problema 12:** Latencia micrófono–altavoz en modo *Monitorear*, presupuesto de memoria/CPU y registro de prueba de resistencia de 30 min.
- **Problema 13:** Reconstrucción DWT (Haar y `db2`, $J=5$, $N=1024$), ciclos *lifting* vs convolución, *denoising* Donoho-Johnstone y curva tasa–distorsión wavelet.
