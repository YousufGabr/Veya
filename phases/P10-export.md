# P10: Export

**Runs:** in parallel. **Needs:** P00. **Module:** `export`. **Owns:** `src/export/`, `tests/export/`

## Purpose

Export a board as PNG, JPG, SVG or PDF so that it looks like the canvas. PDF must stay sharp at any zoom.

Implements `IExporter`. Works on a `BoardSnapshot`, so the user can keep drawing during an export. The dialog belongs to P07.

## Implementation

### 1. Area and background
- Area: bounds of all content plus a margin of 5% of the longer side, at least 48 units. An empty board cannot be exported.
- The background color is always included. The pattern only if `ExportOptions::pattern` is set.

### 2. `BoardPainter`
Draws any object into a `QPainter`, in z order:

| Object | Method |
|---|---|
| Strokes, shapes, fragments | `IInkGeometry::outline`, filled |
| Pencil | `grainOutline`, filled |
| Highlighter | outline with `Darken` or `Lighten` where the target supports it |
| Text, notes | `ITextLayout`, as real text |
| Emojis, images, PDF pages | `IContentSource::paint` |

### 3. PNG and JPG
- 1x, 2x (default) or 4x. Limits: 16,384 pixels per side and 100 megapixels. `plan` reports a reduction before the export starts.
- Drawn in horizontal strips on worker threads, then encoded. JPG quality 92.

### 4. SVG
- Own writer, because Qt's does not support blending. Paths, `<text>` with `<tspan>` for formats, embedded emojis as vector.
- Highlighter uses `mix-blend-mode`. Imported PDF pages are embedded as pictures at 300 dots per inch.
- Images are embedded once and reused. No scripts, no outside links.

### 5. PDF
1. One page the size of the content, 0.75 points per unit. Boards above 200 inches are scaled down to the PDF limit.
2. Walk the objects in order and form layers. A highlighter starts a layer of its own, and so does a PDF page.
3. Draw all normal and highlighter layers as pages of one temporary PDF with `QPdfWriter`, so fonts are shared.
4. In PDFium, on `PdfiumThread`, create the final page. Place each layer with `FPDF_NewXObjectFromPage` and `FPDF_NewFormObjectFromXObject`, and each imported PDF page directly from its original file with its position and rotation. These functions are marked experimental, so the version is pinned.
5. Highlighter layers get `Darken`, or `Lighten` on dark boards. P00 confirmed that this works; see `tests/spikes/spike_pdf.cpp`.
6. Without a highlighter or PDF page, the `QPdfWriter` file is already the result.
7. Pencil has a budget of 3 million points per file. Above it the grain gets coarser.
8. Emojis typed inside text use a Windows color font. Test how they export. If poorly, draw the vector emoji in their place.

### 6. Safety
Write to a temporary name in the target folder and rename at the end. Cancel or failure leaves no file and does not damage an existing one. Progress is reported at least 5 times per second.

## Gate
- [ ] Contract tests pass.
- [ ] PNG, SVG and PDF of a board with every object type, rotated and overlapping, match a `BoardPainter` reference within tolerance. The PDF is drawn with PDFium at 800% for this.
- [ ] The PDF contains no pictures except those the user added, checked by reading its objects.
- [ ] Text in the PDF can be selected and searched. Text of an imported PDF page can be too.
- [ ] Highlighter over text is readable in all four formats.
- [ ] The pattern is absent by default and present when chosen. The background color is always there.
- [ ] A very large board reports its reduction, then exports.
- [ ] Cancelling at random moments leaves no files. Exporting over a file that is open in another program gives a clear message.
- [ ] 10,000 strokes export to PDF in under 10 seconds (Release).

Until the real modules exist, tests use the stand-ins and own sample outlines. P12 repeats the comparison with the real ones.
