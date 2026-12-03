# Informe Final en LaTeX (`informe/`)

Plantilla oficial estructurada exactamente según la **Sección 7 (Estructura del Informe)** de `MT417_Laboratorio_3-4_2026-II.pdf`.

## Reglas de Entrega (Secciones 2 y 7)
- El documento final debe entregarse como **`MT417_L34_GRUPO.pdf`** (reemplazar `GRUPO` por el número/identificador del grupo) junto con toda su fuente `.tex` y `.bib`.
- El **cuerpo del informe (sin apéndices)** no debe exceder **30 páginas**.
- Usar figuras vectoriales (`.pdf` / `.eps`) cuando sea posible; las figuras de la Parte I generadas en `../datos/` ya están enlazadas vía `\graphicspath{{../datos/}{figuras/}}`.
- Todas las ecuaciones deben estar numeradas y cada afirmación técnica no derivada debe citar una referencia en `referencias.bib`.

## Compilación

Con `latexmk` (recomendado, genera automáticamente bibliografía y referencias cruzadas):

```bash
cd informe
latexmk -pdf -jobname=MT417_L34_GRUPO main.tex
```

O de forma manual con `pdflatex` + `bibtex`:

```bash
cd informe
pdflatex -jobname=MT417_L34_GRUPO main.tex
bibtex MT417_L34_GRUPO
pdflatex -jobname=MT417_L34_GRUPO main.tex
pdflatex -jobname=MT417_L34_GRUPO main.tex
```
