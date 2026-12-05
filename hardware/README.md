# Hardware — Diseño Electrónico, PCB, BOM y Gabinete

Carpeta exigida en las **Secciones 2 y 6** y los **Apéndices C y D** de `MT417_Laboratorio_3-4_2026-II.pdf`.

## Archivos Entregados

```text
hardware/
├── README.md
├── esquematico/
│   └── Schematic_PDS-PCB_2026-12-03.pdf              # Esquemático vectorial (Apéndice C)
├── pcb/
│   ├── BOM_PDS-PCB_2026-12-03.csv                    # Lista de materiales (Apéndice D)
│   └── Gerber_PDS-PCB_PCB_PDS-PCB_2_2026-12-03.zip   # Archivos de fabricación Gerber
└── gabinete/
    ├── ENSAMBLAJE FINAL.SLDASM                       # Ensamblaje completo SolidWorks
    ├── *.SLDPRT                                      # Piezas CAD (caja, tapa, PCB, módulos)
    └── STL/                                          # Mallas listas para impresión 3D (CAJA BASE.STL / CAJA TAPA.STL)
```

## Criterios Cubiertos (Sección 6)

- [x] **Esquemático completo** con designadores y conexiones (`esquematico/Schematic_PDS-PCB_2026-12-03.pdf`).
- [x] **PCB y Gerbers de fabricación** (`pcb/Gerber_PDS-PCB_*.zip`) + **BOM** (`pcb/BOM_PDS-PCB_2026-12-03.csv`).
- [x] **Gabinete 3D en SolidWorks + STL** (`gabinete/`) con accesos externos para `microSD`, puerto USB, 3 potenciómetros (`S1/S2/S3`), encoder rotativo, pantalla `ST7789`, altavoz 32 mm y micrófono `INMP441`.
