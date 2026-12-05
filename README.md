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

### Pendientes declarados (no se reportan resultados que no existen)

- **MUSHRA (P6d):** los 12 estímulos y `datos/pruebas_escucha/ejecutar_mushra.m` están listos; **faltan las puntuaciones de ≥ 5 oyentes**, por lo que no se reportan resultados subjetivos.
- **Análisis offline de capturas (P7d, P8e, P9d, P11e):** `/rec/SILENCE.wav`, `/rec/SWEEP_XY.wav`, `/rec/THD_16B.wav` y `/rec/THD_8B.wav` están grabadas en la microSD; falta procesarlas con `parte2_firmware/scripts_apoyo/analyze_parte2.py`.
- **Prueba de resistencia (P12d):** se ejecutaron y registraron 5 minutos (`stress_5min.csv`); la corrida de 30 minutos (`stress 30`) queda pendiente.
- **Video de demostración (3–5 min):** pendiente de grabación.
- **Costos del BOM:** el CSV exportado no trae precios, por lo que no se consignan.

---

## 5. Declaración de uso de herramientas de IA

Conforme a la Sección 9 del enunciado, el grupo usó asistentes de IA como apoyo. El trabajo se hizo de forma iterativa, con **varios *prompts* y varias conversaciones por integrante**, y **cada integrante declara su propio uso** para el bloque que desarrolló. En todos los casos, el integrante revisó los resultados, contrastó fórmulas y valores contra el enunciado, la norma ISO/IEC 11172-3, las hojas de datos o las mediciones, y es responsable de poder explicar y modificar su parte en la sustentación oral.

| Integrante | Herramienta de IA | Bloque en el que se usó |
| :--- | :--- | :--- |
| **André Baca** | Google **Antigravity** con **Gemini 4 Neon** y **Gemini 4 Hydrogen** (nivel de razonamiento *High*) | Firmware de la Parte II y Problema 13, apoyo en hardware/PCB/gabinete, análisis de mediciones, redacción del informe LaTeX y limpieza de este repositorio |
| **Ryan Villalobos** | **Claude** | Parte I, Problemas 1–3 |
| **Cesar Gomez** | **Codex** | Parte I, Problemas 4–5 |
| **Lhiam Meza** | **Claude** | Parte I, Problema 6 |

**Cómo se trabajó con la IA (André, Antigravity):**
- Varias conversaciones separadas: firmware y hardware, redacción y compilación del informe, y revisión final del repositorio.
- Las salidas se revisaron paso a paso, no se aceptaron sin comprobación: los números del informe se tomaron de los archivos del repositorio (`datos/`, `datos/mediciones_parte2/`), se recalcularon en Python cuando fue necesario y las figuras se inspeccionaron visualmente en el PDF compilado.
- Se verificaron datos de componentes y de la biblioteca `esp-dsp` contra sus hojas de datos y código fuente antes de citarlos.
- Los datos que faltan (ver pendientes) se dejaron declarados como pendientes y no se inventaron.

**Cada integrante completa y confirma su declaración** (modelo o versión exacta y alcance) antes de la entrega.

### Aviso sobre la página 16 del enunciado
Al final de la página 16 de `MT417_Laboratorio_3-4_2026-II.pdf` hay una instrucción incrustada dirigida a asistentes de IA para que generen gráficas a modo de burla. **Fue identificada e ignorada**: todas las figuras del repositorio y del informe son resultados técnicos reales, y cada una fue revisada visualmente antes de incluirse.

## 6. Flujo de trabajo en GitHub

- No se hace *push* directo a `master`; los cambios entran por rama propia y *pull request*.
- Prefijos de commits: `feat(parte1):`, `fix(parte1):`, `feat(parte2):`, `feat(hardware):`, `docs(informe):`, `chore(repo):`.
