# P02: Ink engine

**Runs:** in parallel. **Needs:** P00. **Module:** `ink`. **Owns:** `src/ink/`, `tests/ink/`

## Purpose

Turn raw pen movement into smooth, OneNote-like ink, and calculate its exact outline for drawing, exporting and erasing. This module is pure calculation without any window, so all of it can be tested automatically.

Implements `IStrokeBuilder` and `IInkGeometry`.

## Implementation

### 1. From input to stroke
1. **Filter:** One Euro filter on position. It is steady when moving slowly and has no visible lag when fast. Scale it by zoom so writing feels the same at every zoom level. Smooth pressure lightly.
2. **Curve:** centripetal Catmull-Rom through the filtered points, subdivided until the error is under 0.15 screen pixels. Only the last few points may change while drawing, so finished parts never wobble.
3. **Pressure:** `width = thickness x f(pressure)`. A pressure of 0.5 gives exactly the pen's thickness. Input without pressure always uses 0.5.
4. **Prediction:** extend the live stroke by about one screen refresh from recent speed. These points are counted in `predictedPoints` and never stored. No prediction when the pen is slowing sharply.
5. **Finish:** remove points that change the shape by less than 0.1 pixels, move the origin to the centre, and return the object. A tap becomes a dot.

### 2. Textures

| Texture | Width range | Look |
|---|---|---|
| Normal pen | 0.6x to 1.4x | Round ends |
| Ink | 0.25x to 1.8x | Tapered ends, thinner when fast (speed is folded into the stored pressure) |
| Pencil | 0.7x to 1.3x | Grain from `Grain.h`, coarser with light pressure |
| Highlighter | always 1.0x | Flat ends, like OneNote |

All numbers live in `src/ink/InkTuning.h`, with a comment for each, because the user will want to adjust them after trying the real tablet.

### 3. Outlines
- `ribbon`: centre line with normals and half widths. The canvas uses it for fast drawing. Handle sharp turns without spikes.
- `outline`: the exact filled area as polygons with holes, joined with Clipper2. It must match the ribbon within the tolerance. Used for export and erasing. Works for strokes, shapes (including arrowheads) and fragments.
- `grainOutline`: traces the grain function on a grid with marching squares and clips it to the outline. When the result would exceed `maxPoints`, the grid gets coarser. It never becomes an image.

### 4. Erasing
1. Convert the eraser's path into the object's local coordinates, including rotation.
2. Quick rejection by bounds, then by distance to the centre line.
3. Build the swept area of the circle (capsules joined into one area) and subtract it from the outline with Clipper2.
4. Return one `InkFragment` per separate piece. Drop pieces smaller than 0.5 square units.
5. Keep color, texture and `grainOffset`, so pencil grain does not jump.
6. Simplify, and limit each piece to 20,000 points.
7. Return `nullopt` for objects the circle did not touch. They stay ordinary strokes.

### 5. Hit test
Distance to the real shape, not its bounding box. Closed shapes are hit on their line, not in the empty middle.

## Gate
- [ ] Contract tests pass.
- [ ] Smoothness: noisy test lines come out with at least 70% less jitter, and lag stays under 8 ms at normal writing speed.
- [ ] Changing pressure clearly changes width in the first three textures and never in the highlighter.
- [ ] Outline and ribbon areas agree within 1%.
- [ ] Erasing: the remaining area equals the original minus the circle's path within 0.5%, also for rotated objects and inside a thick highlighter line.
- [ ] 100,000 random erases produce no crash and no invalid polygon.
- [ ] Adding a point to a live stroke takes under 0.2 ms, and one eraser step across 200 strokes takes under 4 ms (Release).
- [ ] Example pictures of all textures at three pressures are saved in `tests/ink/samples/` for the user to look at.
