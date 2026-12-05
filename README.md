# MT417 — Laboratorio 3-4: Procesamiento Digital de Señales (2026-II)

**Universidad Nacional de Ingeniería — Facultad de Ingeniería Mecánica — Ingeniería Mecatrónica**
**Docente:** Guillermo Joo · **Asistente:** Ronald Portocarrero
**Tema:** Codificación perceptual MPEG-1 Layer III (MP3) en MATLAB y sistema embebido de grabación, ecualización y reproducción de audio en ESP32-S3, con investigación en wavelets.

## Integrantes

| Integrante | Código UNI | GitHub | Responsabilidad |
| :--- | :---: | :--- | :--- |
| André Emanuel Baca Taipe | 20231024G | [`Andr3manuel`](https://github.com/Andr3manuel) | Parte II completa (Problemas 7–13), PCB, gabinete 3D, mediciones en hardware, integración del informe |
| Ryan Sebastian Villalobos Cardenas | 20232562B | [`RyanSVC18`](https://github.com/RyanSVC18) | Parte I: Problemas 1, 2 y 3 |
| Cesar Gomez Rojas | 20234522H | [`GrMax2004`](https://github.com/GrMax2004) | Parte I: Problemas 4 y 5 |
| Lhiam Meza Gómez | 20231073H | [`Lhiam1`](https://github.com/Lhiam1) | Parte I: Problema 6 |

---

## 1. Entregables

| Entregable | Ubicación |
| :--- | :--- |
| Informe (PDF compilado) | [`informe/MT417_L34_GRUPO.pdf`](informe/MT417_L34_GRUPO.pdf) |
| Fuente del informe (LaTeX + bibliografía) | [`informe/main.tex`](informe/main.tex), [`informe/referencias.bib`](informe/referencias.bib) |
| Parte I: códec MPEG-1 Layer III en MATLAB | [`parte1_mp3/`](parte1_mp3/) y [`main_parte1.m`](main_parte1.m) |
| Parte II + Problema 13: firmware ESP32-S3 | [`parte2_firmware/`](parte2_firmware/) |
| Hardware: esquemático, BOM, Gerber, CAD y STL | [`hardware/`](hardware/) |
| Señales de prueba, figuras y mediciones | [`datos/`](datos/) |
| Enunciado oficial | [`MT417_Laboratorio_3-4_2026-II.pdf`](MT417_Laboratorio_3-4_2026-II.pdf) |

## 2. Estructura del repositorio

```text
.
├── main_parte1.m          # Script maestro: regenera figuras y tablas de la Parte I desde cualquier carpeta
├── parte1_mp3/            # Códec MP3 (Problemas 1–6), tablas ISO/IEC 11172-3 y test_problema1..6.m
├── parte2_firmware/
│   ├── mt417_audio_dsp/   # Firmware FreeRTOS dual-core (Core 0: E/S, UI, SD · Core 1: DSP, códecs, DWT)
│   └── scripts_apoyo/     # Exportación de coeficientes, referencia IMA ADPCM, análisis offline
├── hardware/
│   ├── esquematico/       # Schematic_PDS-PCB_2026-12-03.pdf
│   ├── pcb/               # BOM y Gerber
│   └── gabinete/          # SolidWorks (.SLDPRT/.SLDASM) y STL
├── datos/                 # .wav, .mp3, figuras fig_problema*.png, mediciones_parte2/, pruebas_escucha/
└── informe/               # main.tex, referencias.bib, figuras/ y PDF final
```

## 3. Reproducibilidad

- **Parte I (MATLAB R2021b o superior):** agregar la raíz del repositorio al *path* y ejecutar `main_parte1`. Ejecuta los Problemas 1 a 6 y regenera las 15 figuras en `datos/`. Los bloques del códec son propios; `ffmpeg`/LAME se usan solo como referencia de comparación en el Problema 6 y para verificar interoperabilidad.
- **Parte II (ESP32-S3-DevKitC-1 N16R8):** instrucciones de compilación, librerías y pines en [`parte2_firmware/README.md`](parte2_firmware/README.md).
- **Informe:** `cd informe && latexmk -pdf -jobname=MT417_L34_GRUPO main.tex` (detalles en [`informe/README.md`](informe/README.md)).

## 4. Estado del trabajo

| Componente | Peso | Estado |
| :--- | :---: | :--- |
| Parte I: Problemas 1–6 | 35% | Implementado y validado. Incluye banco polifásico, Modelo Psicoacústico II, MDCT con conmutación de ventanas, `preflag`/`scalefac_scale`, `scfsi`, reserva de bits (`main_data_begin`), CRC-16, decodificador, comparación con LAME/FFmpeg y perfilador. |
| Parte II: Problemas 7–12 | 40% | Implementado y medido en hardware real; mediciones en `datos/mediciones_parte2/`. |
| Problema 13 (Wavelets) | 10% | DWT *lifting* (Haar y `db2`, J=5, N=1024), espectro por octavas, *denoising* Donoho–Johnstone y compresor `.wvl`, medidos en el ESP32-S3. |
| Informe LaTeX | 15% | `informe/MT417_L34_GRUPO.pdf` compilado; cuerpo de 23 páginas (límite 30) más apéndices A–F. |
| Bonificación (PCB y gabinete) | +10% | Esquemático, BOM, Gerber, CAD y STL, y prototipo ensamblado (fotos en el informe). |

## 5. Declaración de uso de herramientas de IA

Conforme a la Sección 9 del enunciado, el grupo utilizó asistentes de IA como apoyo. El trabajo se hizo de forma iterativa, con varios *prompts* y varias conversaciones por integrante. Cada integrante revisó lo que propuso el asistente, lo contrastó con el enunciado, la norma ISO/IEC 11172-3, las hojas de datos o sus propias mediciones, y puede explicar y modificar su parte en la sustentación.

| Integrante | Herramienta de IA | Bloque |
| :--- | :--- | :--- |
| André Baca | Google Antigravity (Gemini 4 Neon y Gemini 4 Hydrogen, nivel *High*) | Parte II y Problema 13, hardware, informe LaTeX, organización del repositorio |
| Ryan Villalobos | Claude | Parte I, Problemas 1–3 |
| Cesar Gomez | Codex | Parte I, Problemas 4–5 |
| Lhiam Meza | Claude | Parte I, Problema 6 |

## 6. Flujo de trabajo en GitHub

- Cada integrante trabaja en su bloque y registra sus cambios con commits propios.
- Prefijos de commits: `feat(parte1):`, `fix(parte1):`, `feat(parte2):`, `feat(hardware):`, `docs(informe):`, `chore(repo):`.
