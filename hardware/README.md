# Hardware — Diseño Electrónico, PCB, BOM y Gabinete

Carpeta exigida en las **Secciones 2 y 6** y los **Apéndices C y D** de la guía (`MT417_Laboratorio_3-4_2026-II.pdf`).

## Estructura

```text
hardware/
├── README.md                                  # Este archivo
├── ARQUITECTURA_PROTOTIPO.md                  # Mapa de pines ESP32-S3, buses y notas de montaje
├── MT417_Lista_Materiales_Laboratorio_3-4.xlsx # Lista de materiales (BOM) con referencias y costos
├── MT417_Lista_Materiales_Laboratorio_3-4.csv  # BOM en formato plano para versionado Git
├── esquematico/                               # Proyecto KiCad (.kicad_sch, .kicad_pro) y PDF vectorial
├── pcb/                                       # Diseño de placa (.kicad_pcb), Gerbers (.zip), capas y vista 3D
└── gabinete/                                  # Diseño mecánico del gabinete (CAD/STEP/STL y planos)
```

## Criterios Evaluados en la Sección 6 (Implementación Física)

- [ ] **Esquemático completo** con designadores, valores y notas de diseño en KiCad (exportado como PDF vectorial para el Apéndice C).
- [ ] **PCB o placa perforada soldada** con criterio equivalente (no protoboard como versión final):
  - Plano de tierra continuo y condensadores de desacoplo junto a cada integrado (`470 µF` + `100 nF` en `MAX98357A`, `100 nF` en `INMP441`, `MicroSD` y nodos `ADC1`).
  - Separación física entre pistas de salida del amplificador clase D (`OUT+`/`OUT-`) y líneas `I²S0` del micrófono `INMP441`.
  - Pistas de potencia dimensionadas para corriente de pico del amplificador.
- [ ] **Acústica y mecánica**: orificio acústico del `INMP441` despejado, alejado del altavoz y aislado mecánicamente de vibraciones.
- [ ] **Lista de materiales (BOM)** con referencias de fabricante y costo + archivos de fabricación (**Gerber**).
- [ ] **Gabinete** con accesibilidad externa a la tarjeta `microSD`, controles (3 potenciómetros + encoder) y puerto USB de programación/alimentación.
