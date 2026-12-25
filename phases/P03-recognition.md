# P03: Shape detection and scribble to erase

**Runs:** in parallel. **Needs:** P00. **Module:** `recognize`. **Owns:** `src/recognize/`, `tests/recognize/`

> **Changed after P12:** shapes now follow OneNote, measured in the real program. Where this page differs (hold time, scores, snapping, adjusting), `phases/status/P03.md`, `src/recognize/RecognizeTuning.h` and `tests/recognize/test_onenote.cpp` are right.

## Purpose

Recognize a hand-drawn shape when the pen is held still, and recognize scribbling as erasing. Wrong guesses are worse than missed ones, because they change what the user drew.

Implements `IHoldDetector`, `IShapeRecognizer` and `IScribbleDetector`. Pure calculation, no window. The drawing tool in P05 calls it.

## Implementation

### 1. Hold detection
- Triggers when the pen stays within 3 screen pixels for 500 ms, after moving at least 24 pixels.
- Tablets send tiny movements even when held still, so compare with the average position of the recent points.
- `holdAtUs` tells the caller when to trigger if no more events arrive.

### 2. Recognizing shapes
1. Resample the line to 64 evenly spaced points. Remove the small hook that often appears at the start and end.
2. Decide between open and closed: closed when the gap is under 15% of the length.
3. Find corners from changes of direction, confirmed by line simplification.
4. Fit all suitable candidates:

| Group | Candidates |
|---|---|
| Open | line, arrow with one head, arrow with two heads |
| Closed, round | circle, ellipse at any angle |
| Closed, corners | triangle, square and rectangle at any angle, diamond, other four-sided shapes, pentagon, hexagon |

5. Score by average distance divided by size, with a small penalty for complex shapes.
6. Accept the best below 8% error and only if it is clearly better than the second. Otherwise return nothing.
7. Tidy up: snap lines within 4 degrees of horizontal or vertical, make nearly equal sides equal, turn a nearly round ellipse into a circle.
8. Rectangles and ellipses at an angle are returned as an upright shape plus `rotation`, so the selection frame fits them.

**Arrows:** in one stroke (line, then a head drawn back over the end), or as a line followed within 1.5 seconds by a separate head near one end. The second case sets `usesPreviousLine`.

The result uses the pen's color, texture and exact thickness, whatever the pressure was.

### 3. Adjusting while holding
- Line or arrow: the end nearest the pen follows it. The 4 degree snapping still works.
- Closed shape: the corner nearest the pen moves and the opposite one stays. `keepProportions` keeps the ratio.
- Movements below 3 pixels change nothing, so the shape does not tremble.

### 4. Scribble to erase
All conditions must be true:

- Texture is not highlighter.
- At least 5 direction reversals along the main direction, with sweeps of similar length.
- The path is at least 4 times as long as the diagonal of its area.
- At least 60% of an older object lies inside the area. For strokes and shapes, measure the length of their line inside. For text, notes and emojis, use the area.
- Images and PDF pages are never counted or returned. Use `isErasable`.

If no object qualifies, return nothing, and the scribble stays as ink. The setting that turns this off is checked by the caller.

All limits live in `src/recognize/RecognizeTuning.h` with comments.

### 5. Test drawings
Write a generator in `tests/recognize/` that produces realistic drawings: shaky lines, rounded corners, overshooting ends, uneven speed, all sizes and angles. Also produce writing-like strokes in Latin and Arabic style, underlining, hatching and dense shading as negative examples. Use a fixed random seed. Tune with one set and measure with another.

## Gate
- [ ] Contract tests pass.
- [ ] At least 95% of shapes recognized as the right kind, over at least 2,000 drawings not used for tuning.
- [ ] At most 1% of writing samples turned into a shape.
- [ ] At least 95% of clear scribbles over an object detected; at most 1% of writing, underlining and shading samples taken for erasing.
- [ ] A scribble over an image or PDF page never returns it.
- [ ] One recognition takes under 5 ms (Release).
- [ ] The report states the figures per shape and says that they come from generated drawings, so real handwriting may differ.
