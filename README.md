# MT417 — Laboratorio 3-4: Procesamiento Digital de Señales (2026-II)

**Universidad Nacional de Ingeniería — Facultad de Ingeniería Mecánica — Ingeniería Mecatrónica**  
**Tema:** Codificación Perceptual MPEG-1 Layer III (MP3) y Sistema Embebido de Grabación, Ecualización y Reproducción de Audio en ESP32-S3.

---

## 1. Estructura Oficial del Repositorio

Organizado estrictamente según la **Sección 2** de `MT417_Laboratorio_3-4_2026-II.pdf`:

```text
.
├── main_parte1.m                     # Script maestro MATLAB (regenera figuras y pruebas de Parte I desde cualquier ruta)
├── parte1_mp3/                       # [35%] Códec MPEG-1 Layer III en MATLAB (Problemas 1–6) + tablas ISO/IEC 11172-3
│   ├── README.md
│   ├── tables/                       # Ventanas C/D, bandas sfb, modelo psicoacústico y tablas Huffman normativas
│   ├── mp3_encode.m / mp3_decode.m   # Flujo completo de codificación y decodificación
│   └── test_problema1.m ... 6.m      # Validación unitaria y generación de gráficas por problema
├── parte2_firmware/                  # [40% + 10%] Firmware ESP32-S3 en FreeRTOS (Problemas 7–13)
│   ├── README.md
│   ├── mt417_audio_dsp/              # Proyecto embebido modular (Core 0: E/S-UI-SD | Core 1: DSP-EQ-Códecs-DWT)
│   └── scripts_apoyo/                # Scripts MATLAB/Python de apoyo (exportación de coeficientes .h, ref. IMA ADPCM)
├── hardware/                         # [Sección 6 / Bonificación] Diseño físico y documentación de prototipo
│   ├── README.md
│   ├── ARQUITECTURA_PROTOTIPO.md     # Mapa de pines ESP32-S3, buses independientes y notas de montaje
│   ├── MT417_Lista_Materiales_Laboratorio_3-4.xlsx / .csv
│   ├── esquematico/                  # Proyecto KiCad y PDF vectorial (Apéndice C)
│   ├── pcb/                          # Diseño PCB, capas PDF, vista 3D y archivos Gerber
│   └── gabinete/                     # CAD / STL del gabinete con aislamiento acústico y accesos externos
├── datos/                            # Señales de prueba (.wav), flujos (.mp3), figuras (.png) y mediciones
│   ├── README.md
│   ├── tono_puro.wav / musica_densa.wav / transitorio.wav
│   ├── fig_problema1_*.png ... fig_problema6_*.png
│   ├── pruebas_escucha/              # Resultados MUSHRA (≥ 5 oyentes) y PEAQ (si aplica)
│   └── mediciones_parte2/            # Mediciones experimentales de los Problemas 7–13
├── informe/                          # [15%] Fuente LaTeX estructurada según la Sección 7 (MT417_L34_GRUPO.pdf)
│   ├── README.md
│   ├── main.tex                      # Documento maestro (Secciones 1–10 y Apéndices A–F)
│   ├── referencias.bib               # Bibliografía normativa (IEEEtran)
│   └── figuras/                      # Figuras vectoriales y fotos del prototipo
├── MT417_Laboratorio_3-4_2026-II.pdf # Enunciado oficial del laboratorio
├── .gitignore                        # Excluye temporales MATLAB/LaTeX/KiCad, builds y carpeta local pruebas/
└── README.md
```

---

## 2. Reproducibilidad Rápida

### Parte I — MATLAB (R2021b o superior)
El código se ejecuta desde **cualquier carpeta** sin rutas fijas. En MATLAB, agregar la raíz del repositorio al *path* y ejecutar:

```matlab
main_parte1
```

Esto verifica las tablas normativas ISO/IEC 11172-3, ejecuta los Problemas 1 a 6 y regenera las 15 figuras en `datos/`.

### Parte II — Firmware ESP32-S3
Ver instrucciones detalladas de compilación, librerías (`Adafruit GFX`, `Adafruit ST7789`, `ESP32Encoder`, `esp-dsp`) y mapa de pines en [`parte2_firmware/README.md`](parte2_firmware/README.md) y [`hardware/ARQUITECTURA_PROTOTIPO.md`](hardware/ARQUITECTURA_PROTOTIPO.md).

### Informe LaTeX
Ver instrucciones de compilación hacia `MT417_L34_GRUPO.pdf` en [`informe/README.md`](informe/README.md).

---

## 3. Matriz de Cumplimiento de la Rúbrica (Sección 8)

| Componente | Peso | Estado | Detalle y Pendientes |
| :--- | :---: | :---: | :--- |
| **Parte I: Problemas 1 a 6** | **35%** | 🟢 Casi completo | Código completo (`parte1_mp3/`), `main_parte1.m` y 15 figuras generadas. **Pendiente:** validar interoperabilidad con `ffmpeg` (Prob. 5c), ejecutar prueba subjetiva **MUSHRA** con ≥ 5 oyentes (Prob. 6d) y comparación con codificador maduro `LAME`/`FFmpeg` (Prob. 6e). |
| **Parte II: Problemas 7 a 12** | **40%** | 🟡 En progreso | Base FreeRTOS dual-core con pantalla `ST7789`, encoder y salida `I²S1` (`MAX98357A`) operativa. **Pendiente:** adquisición `INMP441` (`I²S0`, Prob. 7), filtros `esp-dsp` (Prob. 8), EQ 3 bandas + potenciómetros `ADC1` (Prob. 9), grabación `WAV`/`IMA ADPCM` + 5 s RAM + `microSD` (Prob. 10), reproductor `MP3`/`WAV`/`ADPCM` (Prob. 11) y validación 30 min + latencia (Prob. 12). |
| **Investigación: Problema 13 (Wavelets)** | **10%** | ⬜ Pendiente | Implementar DWT/IDWT *lifting* (Haar y `db2`, $J=5$, $N=1024$), barras de energía por octava, *denoising* Donoho-Johnstone y compresor wavelet. |
| **Informe LaTeX (`MT417_L34_GRUPO.pdf`)** | **15%** | 🟡 Plantilla lista | Plantilla completa en `informe/main.tex` y `referencias.bib` conforme a Sección 7. **Pendiente:** redactar análisis, demostraciones y compilar PDF (≤ 30 páginas sin apéndices). |
| **Video de demostración (3–5 min)** | Requisito | ⬜ Pendiente | Grabar sin cortes mostrando todos los modos de operación del dispositivo físico. |
| **Bonificación (PCB, gabinete, M/S, PEAQ, LC3/Opus)** | **+10%** | 🟡 En diseño | BOM y arquitectura listos en `hardware/`; pendiente esquemático KiCad, PCB/Gerbers y gabinete 3D. |

---

## 4. Flujo de Trabajo en Git y GitHub (Trabajo Grupal)

La guía indica que **el historial de commits debe reflejar el trabajo de todos los integrantes** y que la sustentación oral es obligatoria.

### Subir este repositorio a GitHub por primera vez
1. Crea un repositorio vacío en GitHub (sin `README` ni `.gitignore` para evitar conflictos).
2. Conecta el remoto y sube la rama principal:
   ```bash
   git branch -M main
   git remote add origin https://github.com/<TU_USUARIO>/<NOMBRE_REPO>.git
   git push -u origin main
   ```

### Ramas y Convención de Commits por Integrante
* `feat/parte2-mic-sd` — Problema 7 y 10 (`INMP441` + `microSD` + `WAV`/`IMA ADPCM`)
* `feat/parte2-dsp-eq` — Problemas 8 y 9 (filtros `esp-dsp` + EQ 3 bandas + potenciómetros `ADC1`)
* `feat/parte2-player-wavelet` — Problemas 11, 12 y 13 (reproductor MP3 + integración + DWT)
* `docs/hardware-kicad` — Esquemático KiCad, PCB/Gerbers y gabinete
* `docs/informe-latex` — Redacción del informe `MT417_L34_GRUPO.pdf`

Prefijos recomendados: `feat(parte2):`, `fix(parte1):`, `docs(hardware):`, `docs(informe):`, `chore(repo):`.
