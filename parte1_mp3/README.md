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

## Resultados y análisis

Los resultados, figuras y discusión de los Problemas 1 a 6 están en `../informe/MT417_L34_GRUPO.pdf`. El código completo se incluye en el Apéndice A del informe.
