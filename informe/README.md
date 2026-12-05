# Informe en LaTeX (`informe/`)

Informe estructurado según la Sección 7 de `MT417_Laboratorio_3-4_2026-II.pdf`: resumen, introducción, marco teórico, Parte I, Parte II, wavelets, discusión integradora, conclusiones, declaración de uso de IA, referencias (`IEEEtran`) y apéndices A–F.

- `main.tex`: fuente del informe.
- `referencias.bib`: bibliografía.
- `figuras/`: renders CAD, PCB, fotos del prototipo y figuras de la Parte II. Las figuras de la Parte I se leen de `../datos/`.
- `MT417_L34_GRUPO.pdf`: informe compilado (cuerpo de 23 páginas; el límite es 30, sin apéndices).

## Compilación

```bash
cd informe
latexmk -pdf -jobname=MT417_L34_GRUPO main.tex
```

Requiere una distribución TeX con `babel` (español), `pgfplots`, `listings`, `pdfpages` e `IEEEtran`.
