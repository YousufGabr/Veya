# P06: Selection, editing and erasers

**Runs:** in parallel. **Needs:** P00. **Module:** `edit`. **Owns:** `src/edit/`, `tests/edit/`

## Purpose

Everything the user does with objects already on the board: select, move, resize, rotate, recolor, copy, reorder and erase. Also placing shapes and arrows from the toolbar.

Implements `IEditActions` and the tools `Select`, `Erase`, `Shape` and `Arrow`.

## Implementation

### 1. Selecting
- Click selects the topmost object, using `IInkGeometry::hit` for ink and bounds for the rest, with a tolerance of 6 screen pixels.
- Ctrl+click adds or removes. Dragging on empty space draws a frame and selects objects at least half inside. Shift+drag starts a frame even over an object.
- Click on empty space or Esc clears. Double-click on text or a note calls `ITextEditing::begin`.

### 2. Moving, resizing and rotating
- While dragging: `ICanvas::lift` with a matrix for moving and rotating, `setPreview` for resizing, because line thickness may stay the same. The document changes only on release, as one command.
- Eight resize handles. The opposite side stays in place. Shift keeps proportions.
- The rotation handle turns around the centre of the selection. Shift snaps to 15 degrees. The angle is shown in the frame's `badge`. This module keeps the frame on the canvas current whenever the selection or document changes.
- One rotated object keeps its rotated frame and is resized along its own axes. Several objects use an upright frame. If one of them is rotated, resizing keeps proportions, to avoid slanting.
- All calculation uses `moved`, `rotated` and `resized`, with the `ThicknessPolicy` from settings.
- Near the window's edge, the view scrolls while dragging.
- Esc during a drag restores everything.

### 3. Actions
- Recolor: applies to ink, shapes and text. Images and emojis in the selection are left alone.
- Duplicate: offset by 16 units, new objects selected. Repeating continues the offset.
- Order: to front and to back, keeping the order within the selection.
- Arrow keys move by 1 unit, with Ctrl by 10. Repeated presses within 500 ms count as one undo step.

### 4. Clipboard
- Copy writes three forms: the app's own format (CBOR of the objects with needed assets), a PNG, and plain text if text is selected.
- Paste, in order of preference: own format, image, files, text. Images and files go to `IContentImport`; text becomes a text box.
- Pasted objects get new IDs and appear at the cursor, or in the middle of the view.
- Own-format data from the clipboard is decoded with the same strict checks as a file, because other programs can write it.

### 5. Erasers
- **Normal:** a circle of `eraserSizePx` screen pixels. Collect its path, call `IInkGeometry::erase` for touched objects, show the result with `setPreview`, and apply one command on release. Affects only ink and shapes.
- **Object:** deletes each erasable object that the pointer crosses. Crossed objects fade until release, then are deleted as one command.
- **Images and PDF pages are never erased,** in either mode. Always ask `isErasable`. They can be deleted only by selecting them and pressing Delete.
- The circle is visible while hovering with the eraser.
- Pieces keep the place of the original in the drawing order.

### 6. Shape and Arrow tools
Drag to place a line, arrow, double arrow, rectangle, ellipse, triangle or diamond with the current pen's color and thickness. Shift gives equal sides or 15 degree steps. The new object is selected afterwards.

## Gate
- [ ] Contract tests pass.
- [ ] Every gesture and action is exactly one undo step, and undo restores the identical objects.
- [ ] Resizing follows all three thickness settings, for strokes, shapes and fragments.
- [ ] Rotating by 360 degrees in random steps returns each object to its place within 0.01 units.
- [ ] Neither eraser changes an image or PDF page, tested with an eraser path across every object type.
- [ ] Copy and paste between two boards carries images over, and the content stays identical.
- [ ] Damaged clipboard data is rejected without a crash.
- [ ] Dragging 1,000 selected objects stays under 2 ms per event in this module (Release).
