# P04: Canvas renderer

**Runs:** in parallel. **Needs:** P00. **Module:** `render`. **Owns:** `src/render/`, `tests/render/`

## Purpose

Draw an infinite board smoothly with as few resources as possible. This is a top priority of the project. The canvas only displays; it never changes the document.

Implements `ICanvas` and the QML type `WhiteboardCanvas`.

## Implementation

### 1. Scene
`WhiteboardCanvas` is a `QQuickItem` that builds scene graph nodes in `updatePaintNode`:

```
Root
  Background: color and pattern, one rectangle, pattern computed in the shader
  Content, in z order:
      ChunkNode    up to 64 consecutive ink objects or 32,000 vertices, one draw call
      TextNode     QSGTextNode, filled from ITextLayout
      PictureNode  from IContentSource
  Lifted objects   moved with one matrix while dragging
  Live stroke
  Overlay          selection frame, handles, marquee, eraser circle
```

### 2. Ink material
- Vertex: position relative to the chunk, normal, half width, color, texture kind, pressure.
- The vertex shader widens edges by half a screen pixel, and the fragment shader fades them. Lines thinner than one pixel fade instead of flickering. No multisampling.
- Pencil includes `grain.glsl` (function `wbGrain`), in the object's own coordinates, so grain stays still while zooming.
- Highlighter uses `Min` blending on light boards and `Max` on dark ones. P00 confirmed that this works; see `tests/spikes/spike_blend.cpp`.
- Fragments are triangulated with earcut, with faded edges along their outline.
- Shaders are compiled at build time with `qt_add_shaders`, with `BATCHABLE`, or drawing fails.

### 3. Precision
Object positions are `double`. Each chunk has its own origin, and the matrix is calculated in `double` before converting. Ink must look exact at a distance of 10 million units from the centre.

### 4. Speed
- Pan and zoom change only matrices.
- Off-screen chunks are skipped. Meshes unused for a while are released above 256 MB.
- An edited chunk is rebuilt on a worker thread while the old one stays visible. A finished stroke replaces the live one without a flicker: keep the live stroke until the chunk that contains it is ready.
- Two levels of detail: simplify strokes when zoomed far out.
- The live stroke only appends vertices. Work per event does not grow with its length.
- Text and pictures outside the view are not created. Very small text is drawn as simple bars.

### 5. Pictures
Ask `IContentSource` for the size needed on screen, in steps of a factor of two. Show the best available at once, and replace it when `ready` arrives. When zoomed far into a PDF page, request only the visible region. Texture memory limit: 256 MB.

### 6. View
- Zoom from 5% to 1000%, centred on the cursor. `setView(animate)` moves in 150 ms and can be interrupted by input.
- No timers when idle. If nothing changes, no frame is drawn.
- Respect the Windows setting for reduced animations.

### 7. Thumbnail
Drawn off-screen on a worker thread, showing all content with a margin, at most 640 pixels wide.

## Gate
- [ ] Contract tests pass.
- [ ] Reference pictures match for all object types, textures, rotations, light and dark boards, at five zoom levels.
- [ ] Overlapping highlighter does not darken, and text under it stays readable.
- [ ] Idle for 10 seconds: 0 frames drawn.
- [ ] 10,000 strokes: pan and zoom at 120 frames per second or more on this computer (Release).
- [ ] Appending to a live stroke of 5,000 points stays under 1 ms per event.
- [ ] No visible jump when a live stroke becomes a finished one, checked frame by frame.
- [ ] Opening and closing 100 boards does not increase memory.
