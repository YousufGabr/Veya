# Whiteboard App: Implementation Plan (Part A)

This plan turns `whiteboard-app-plan.md` (the "feature plan") into build instructions. It covers all of Part A. Part B (online groups) is not planned or built here.

**To build it:** the work is split into phases for parallel agents in [`phases/`](phases/README.md). Start there. This file is the overall specification and records the decisions. Where the two differ, `phases/` wins.

---

## 1. Decisions

### 1.1 Settled with the user on 2026-12-25

| # | Topic | Decision |
|---|---|---|
| D1 | Stickers | Emojis and sticky notes, like Microsoft Whiteboard. Emojis come from Microsoft's Fluent set |
| D2 | Rotation | Every object can be rotated |
| D3 | Pen thickness and zoom | Like OneNote: thickness is measured in board units, so ink grows and shrinks with the canvas |
| D4 | Highlighter and pressure | Like OneNote. Built as constant width. **Not confirmed from a source**, so it is on the checklist in 12.3, and is one constant to change |
| D5 | Erasers and images or PDFs | No eraser mode, and no scribble, ever removes an image or PDF page. They are deleted only by selecting them and pressing Delete. The object eraser does delete text, notes and emojis; the normal eraser affects only ink and shapes |
| D6 | Thickness when resizing | A setting: "Handwriting only" (default), "Everything" or "Never" |
| D7 | Picking a tool while mouse and tablet have separate modes | The tool applies to the device that clicked it. The selected pen is shared by both |
| D8 | App name and file extension | "Whiteboard" and `.wboard` for now. The name and icon live in one place, so they can change later |
| D9 | Installer | One setup file that needs no administrator rights and can either install the app or unpack a portable copy (phase P11) |
| D10 | Version control | **Managed by the user.** Execution never runs git commands that change anything: no `init`, `add`, `commit`, branch or push |

### 1.2 Items marked (proposed) in the feature plan

All proposed Part A items are treated as accepted: configurable pen buttons, Windows Ink and WinTab with a manual switch, single undo for scribble, the shortcut table, one SQLite file per board, and the group foundations.

### 1.3 Deliberately left out

Laser pointer, ruler, lasso selection, emoji skin tone variants, templates, dark interface theme, other interface languages, Android and iOS, and everything in Part B.

---

## 2. What has been checked

### 2.1 This computer

| Item | State |
|---|---|
| Compiler | Visual Studio 2022 Community, MSVC 14.44, Windows SDK 10.0.26100. Ready to use |
| CMake and Ninja | Bundled with Visual Studio. Ready to use |
| Qt 6 | **Not installed.** Installed in P00 |
| Strawberry Perl | Its `g++`, `cmake` and libraries come first on PATH and **would be picked up by mistake**. The build must exclude them |
| Hardware | i9-12900K, 64 GB RAM, RTX 3070 Ti, 1920x1080 at 143 Hz |
| Tablet | Wacom device connected, driver service running, `wintab32.dll` present |
| Rights | No administrator rights needed for anything below |

### 2.2 Libraries, checked against source code or packages

| Finding | Consequence |
|---|---|
| Qt 6.12.1 is the current LTS and has MSVC 2022 packages | Use 6.12.1, not 6.13 |
| `aqtinstall` 3.3.0 **fails** to find 6.12.1 | Download the archives directly from `download.qt.io` |
| Qt can switch between Ink and WinTab at run time with `QWindowsApplication::setWinTabEnabled` | It is a private API, so it is isolated in one file |
| Qt's Ink path reports only one barrel button and scales pressure to 1024 levels | WinTab is the better mode for two separately assigned buttons. Settings must say so |
| Qt delivers the full Ink pen history unless compression is turned on | No input points are lost. Leave compression off |
| `QSGMaterialShader` supports `Min` and `Max` blending | Highlighter overlaps will not darken |
| PDFium can place a page from one PDF inside another and set a blend mode | Imported PDFs stay vector on export, with no extra library |
| Microsoft's Fluent emoji set has 1,595 flat SVG emojis without skin tones, 5.4 MB, MIT licence | Bundle all of them, pinned to commit `1ffb34c752ecf5d402f04cfb4b392c77f57c54bc` |
| Inno Setup 7.1.1 is available with a published SHA-256 | Used to build the setup file |
| Microsoft Whiteboard's shortcut list was read from Microsoft's support page | Used in section 9 |

### 2.3 Not proven yet

These are tested first, in P00, before anything depends on them. Each has a fallback.

| Question | Fallback |
|---|---|
| Does PDFium write the blend mode for a whole embedded page? | Export highlighter at 40% opacity, in vector |
| Does `Min` blending work inside Qt's renderer? | Merge the outline into one polygon and draw it at 40% opacity |
| Do tablet events reach a window event filter before Qt Quick uses them? | Override `QQuickWindow::tabletEvent` |
| Does Windows' built-in `tar` extract Qt's `.7z` files? | Use `py7zr` in a temporary Python environment |

---

## 3. Technology

| Part | Choice | Licence |
|---|---|---|
| Language | C++20, MSVC 2022 | |
| Framework | Qt 6.12.1: Core, Gui, Qml, Quick, QuickControls2 (Basic style), Sql, Svg, Concurrent, Test | LGPLv3 / GPLv3 |
| PDF reading and assembly | PDFium `chromium/8230`, `pdfium-win-x64.tgz` | BSD / Apache 2 |
| Polygon operations | Clipper2 | BSL 1.0 |
| Triangulation | earcut.hpp | ISC |
| Database | SQLite, through Qt's bundled driver | Public domain |
| Emojis | Fluent UI Emoji, flat style | MIT |
| Setup file | Inno Setup 7.1.1, build tool only | Inno Setup License |

All are compatible with GPLv3. Every third-party notice goes in `THIRD_PARTY.md`, and the app has an About page showing them.

---

## 4. Architecture

Module boundaries, folders and interfaces are defined in `phases/CONTRACTS.md` and `phases/README.md`. This section gives the overview.

```
 QML interface (Home, Board, Settings)
        |  properties and commands
 Application layer     AppController, BoardController, ToolState
        |
 +------+-----------+--------------+-------------+
 Input             Editing         Rendering     Export
 PointerRouter     Commands/Undo   CanvasItem    Raster, SVG, PDF
 Tools             Recognizers     Mesh builder
 +------+-----------+--------------+-------------+
        |
 Core model            Document, Object, SpatialIndex
        |
 Storage               BoardStore (writer thread), AssetStore, BoardLibrary
```

**Rules**

1. `core`, `ink`, `recognize`, `storage` and `export` never include Qt Quick, so they can be tested without a window.
2. Objects are immutable. An edit creates a new version. This makes undo, background saving and rendering safe without locks.
3. All document changes go through `Document::apply(Command)`. There is no other way to modify a board, so nothing can escape autosave or undo.

### 4.1 Threads

| Thread | Work |
|---|---|
| Main | Input, document changes, interface |
| Render (Qt) | Uploads and draws finished geometry |
| Writer, one per open board | SQLite only |
| Worker pool | Tessellation, image decoding, thumbnails, export |
| PDFium, single | All PDFium calls, because the library is not thread-safe |

---

## 5. Data model and storage

### 5.1 Coordinates

- Board positions are `double`. One unit is one pixel at 100% zoom (96 per inch).
- Each object has a `double` origin and stores its points as `float` relative to it. This keeps ink precise far from the centre of an infinite canvas.
- Zoom range: 5% to 1000%.

### 5.2 Objects

Common fields: `id` (UUIDv7), `type`, `z` (sortable text key, so objects can be reordered without renumbering), `origin`, `rotation`, `bounds` (of the rotated object), `created`, `modified`, `revision`.

| Type | Own fields |
|---|---|
| `Stroke` | texture, color, thickness, points (x, y, pressure) |
| `Shape` | kind, vertices or ellipse axes, color, thickness, texture, arrowheads |
| `InkFragment` | polygon with holes, color, texture. This is what remains after partial erasing |
| `TextBox` | width, list of formatted runs |
| `Note` | same as TextBox, plus fill color and size |
| `Emoji` | emoji code and size. The picture comes from the app, not the board file |
| `Image` | asset hash, natural size |
| `PdfPage` | asset hash, page number, page size |

### 5.3 Board file

```sql
PRAGMA application_id = 0x57424F44;   -- "WBOD"
PRAGMA user_version  = 1;             -- file format version

CREATE TABLE meta    (key TEXT PRIMARY KEY, value) WITHOUT ROWID;
  -- board_id, title, created, modified, background color and pattern, pens, last view
CREATE TABLE objects (id BLOB PRIMARY KEY, type INTEGER NOT NULL, z TEXT NOT NULL,
                      x0 REAL, y0 REAL, x1 REAL, y1 REAL,
                      revision INTEGER NOT NULL, modified INTEGER NOT NULL,
                      payload BLOB NOT NULL) WITHOUT ROWID;
CREATE INDEX objects_z ON objects(z);
CREATE TABLE assets  (hash BLOB PRIMARY KEY, mime TEXT NOT NULL,
                      size INTEGER NOT NULL, data BLOB NOT NULL);
CREATE TABLE thumb   (id INTEGER PRIMARY KEY CHECK (id = 1), png BLOB);
```

- Payloads are CBOR with integer keys. Unknown keys are preserved, so an older version cannot destroy newer data.
- A file with a higher `user_version` opens read-only with a clear message.
- Older files are backed up before they are upgraded.
- Assets are stored once per SHA-256 hash. Unused ones are removed when a board closes, never while undo could still need them.

### 5.4 Autosave (top priority)

1. Every finished action is queued for the writer thread immediately. There is no save button.
2. The writer groups everything that arrives within 50 ms into one transaction.
3. Settings: `journal_mode=WAL`, `synchronous=FULL`, `locking_mode=EXCLUSIVE`. A finished transaction survives a power cut, and a second copy of the app cannot corrupt the board.
4. Closing a board or the app waits for the queue to empty, then folds the WAL into the main file, leaving one clean file.
5. If saving fails (disk full, drive removed), a persistent red banner appears, changes stay in memory, and saving is retried with increasing delay. The app offers "Save a copy elsewhere".
6. Backups: the first time a board is opened each day, a copy is made with `VACUUM INTO` in the app data folder. The last three are kept.
7. Each open runs `PRAGMA quick_check`. If it fails, the damaged file is kept untouched and the newest good backup is offered.

**Worst case:** a crash loses the stroke being drawn and at most the last 50 ms of finished work.

### 5.5 Library, settings and presets

- Default folder: `Documents\Whiteboards`. Changing it offers to move existing boards. Each file is copied, verified, then removed from the old place.
- The home screen lists files by reading `meta` and `thumb` only. A file watcher picks up outside changes.
- Deleting asks first, then sends the file to the Windows Recycle Bin and shows an Undo message.
- Settings and presets are JSON in the app data folder, written atomically with `QSaveFile`.
- **Portable copy:** if `portable.ini` is next to the program, settings, backups and the default boards folder live in `Data\` beside it, and nothing is written elsewhere.
- There are two kinds of preset, each with its own list: a background preset holds the color, pattern (none, dots, grid, lines) and pattern spacing; a pen preset holds 1 to 10 pens. Exactly one preset of each kind is the default; it cannot be deleted until another is chosen.
- A new board copies one background preset and one pen preset. Editing a preset later does not change existing boards. An open board can be given another preset of either kind.
- A board copied from a group keeps its background and gets the default pen preset of the user who copies it.
- Combined presets of earlier versions become one of each kind, with the same name.

### 5.6 Sharing format

There is no sharing file. Part A contains permanent IDs, a file version number and assets stored once, so the format can be added without reworking the app.

---

## 6. Ink

### 6.1 Input to stroke

1. **Filter:** a One Euro filter on position (steady when slow, no lag when fast) and light smoothing on pressure.
2. **Curve:** centripetal Catmull-Rom through the filtered points, subdivided until the error is below 0.15 screen pixels.
3. **Width:** `thickness x f(pressure)`. A pressure of 0.5 gives exactly the pen's thickness. Mouse input uses that value throughout.
4. **On pen up:** remove points that change the shape by less than 0.1 pixels, then store.
5. **Prediction:** one frame of predicted movement is drawn ahead of the pen to hide latency. It is never saved.

| Texture | Width range | Look |
|---|---|---|
| Normal pen | 0.6x to 1.4x | Solid, round ends |
| Ink | 0.25x to 1.8x | Solid, tapered ends, thinner when fast |
| Pencil | 0.7x to 1.3x | Grain, coarser with light pressure |
| Highlighter | 1.0x | Flat ends, never hides what is underneath |

### 6.2 Pencil grain

Grain is a fixed noise function of position within the object, so it does not shimmer when moving or zooming, and overlapping parts do not darken. On screen the shader evaluates it. For vector export the same function is traced into small polygons and clipped to the stroke outline, so PDF and SVG stay vector. Above a size budget the grain gets coarser instead of turning into an image.

### 6.3 Highlighter

Uses `Min` blending on light boards and `Max` on dark boards. Text stays readable and overlapping strokes do not darken.

### 6.4 Erasers

- **Normal eraser:** the circle's path is subtracted from each touched stroke or shape using Clipper2. The rest becomes one `InkFragment` per separate piece, so pieces can be selected, moved and recolored individually. This removes only what the circle touched, even inside a thick highlighter line.
- **Object eraser:** deletes the ink, shape, text, note or emoji under the cursor. Dragging deletes everything crossed.
- **Images and PDF pages are protected** from both modes and from scribble to erase (D5). The check is in one shared function, `isErasable`, so no path can miss it.
- Rotated objects are erased by converting the circle's path into the object's own coordinates.
- One press-to-release is one undo step.
- Eraser size is set in screen pixels, with a visible circle.

---

## 7. Rendering

`CanvasItem` is a `QQuickItem` that builds Qt scene graph nodes with a custom material.

```
Root
  Background color + pattern (one quad, computed in the shader)
  Content: chunks in z order
      ChunkNode  up to 64 consecutive ink objects or 32k vertices, one draw call
      TextNode   QSGTextNode (sharp at any zoom)
      ImageNode  images, emojis, PDF pages
  Lifted objects (being dragged, resized or rotated)
  Live stroke
  Overlay: selection frame, resize and rotation handles, eraser circle
```

- **Pan and zoom** change only a matrix. No geometry is rebuilt.
- **Antialiasing** is done in the vertex and fragment shader: edges are widened by half a pixel and faded. Lines thinner than a pixel fade instead of flickering. No multisampling memory is needed.
- **Vertex:** position, normal, half width, color, texture kind. Positions are relative to the chunk.
- **Culling:** off-screen chunks are skipped. Geometry unused for a while is released above a 256 MB limit.
- **Editing** one object rebuilds one chunk, on a worker thread, while the old one stays visible.
- **Images** are decoded in the background and reduced to the size needed.
- **PDF pages** are rendered for the current zoom level. When zoomed far in, only the visible region is rendered sharply.
- **Idle:** no timers and no repeating animations. When nothing changes, no frames are drawn.

---

## 8. Input

### 8.1 Routing

`PointerRouter` is an event filter on the window. Each press is assigned once and keeps its target until release:

1. Press over a panel or button: passed to the interface, and the device is remembered (D7).
2. Tablet press on the canvas: accepted, so Qt creates no duplicate mouse event, and sent to the tablet's tool.
3. Mouse press on the canvas: ignored if Windows generated it from the pen, otherwise sent to the mouse's tool.

Priority of temporary modes: Space (pan), then eraser end, then pen button, then the device's own tool.

### 8.2 Tablet

- Mouse and tablet each have their own tool. Defaults: mouse selects, tablet draws.
- The tablet is recognized when it first comes near, with no setup.
- `PointerType::Eraser` starts the current eraser mode automatically.
- Each pen button can be set to: select while held (default for both), erase, pan, undo, or nothing.
- A "press the button now" control in Settings shows what the app receives, because the Wacom driver can remap buttons.
- **Input system:** Automatic, Windows Ink or WinTab. Automatic starts with Ink and switches to WinTab, with a message, if pen-generated mouse input arrives without tablet events.
- Windows' press-and-hold right-click gesture is turned off for the canvas window (`MicrosoftTabletPenServiceProperty`), because it would interfere with holding for shape detection.

### 8.3 Tools

| Tool | Behavior |
|---|---|
| Select | Click, Ctrl+click, drag a frame. Move, resize with 8 handles (Shift keeps proportions), rotate with a round handle (Shift snaps to 15 degrees) |
| Draw | Section 6, with shape detection and scribble to erase |
| Erase | Normal or object |
| Text, Note, Emoji | Click to place |
| Shape and arrow | Drag to place without needing detection |
| Pan | Space and drag, or middle button. Wheel zooms at the cursor. Two-finger touch pans and zooms |

**Rotation:** the handle sits above the selection and shows the angle while turning. Several selected objects turn around their shared centre. A rotated object keeps a rotated frame, and resizing follows its own axes. Rotated text is edited in place at its angle.

**Thickness when resizing (D6):** "Handwriting only" scales ink thickness with its size and keeps shapes at the pen's thickness. "Everything" scales both. "Never" keeps both.

### 8.4 Shape detection

**Trigger:** the pen stays within 3 screen pixels for 500 ms, after moving at least 24 pixels.

1. Resample to 64 points and find corners.
2. Fit candidates: line, arrow (one or two heads), circle and ellipse, triangle, rectangle and square (any angle), diamond, other four-sided shapes, pentagon, hexagon.
3. Score each by average distance relative to size, with a small penalty for complex shapes.
4. Accept the best one below 8% error. Otherwise the ink is left alone.
5. Tidy up: snap lines within 4 degrees of horizontal or vertical, and near-equal sides to equal.

An arrow can be drawn in one stroke, or as a line followed within 1.5 seconds by a head whose stroke ends in a hold.

**While still holding:** moving the pen moves the end of a line or arrow, or stretches a closed shape from its opposite corner. Shift keeps proportions.

**Result:** a `Shape` with the pen's exact thickness, whatever the pressure was. Undo first returns the hand-drawn stroke, then removes it.

### 8.5 Scribble to erase

All of these must be true:

- The setting is on, and the pen is not a highlighter.
- At least 5 direction reversals, with sweeps of similar length.
- The path is at least 4 times longer than the area's diagonal.
- At least 60% of an older object lies inside the scribbled area. Images and PDF pages are never counted.

Otherwise it stays as ink. The scribble is saved as a normal stroke first, then a second step removes it with the objects. **One undo therefore restores the objects and the scribble**, so mistaken shading is not lost.

---

## 9. Interface

Style: light, rounded, with a floating toolbar as in Microsoft Whiteboard. Animations last 120 to 180 ms and follow the Windows "reduce animations" setting.

### 9.1 Screens

- **Home:** grid of boards with thumbnails, New board (default presets, or choose a background and pens), rename in place, delete, sort by date or name, search, Settings.
- **Board:** bottom toolbar (select, pens, eraser, shapes, text, note, emoji, insert), back and title at top left, undo, redo and export at top right, zoom control at bottom right, saved status next to the title.
- **Emoji picker:** categories, search by name, and recently used. Pictures load only as they scroll into view.
- **Sticky notes:** a row of note colors. Text shrinks to fit the note, as in Microsoft Whiteboard, and can be formatted like any other text.
- **Pen popup:** thickness, texture, color, live preview, duplicate, delete. "+" adds pens up to 10.
- **Color picker:** 16 default colors, 8 recent colors, color field, hex code with copy and edit.
- **Selection bar:** color, duplicate, order, delete, and text formatting when text is selected.
- **Settings:** General (storage folder, thickness when resizing, scribble to erase), Presets, Mouse and tablet, Export, About.
- **Loading:** shown only if opening takes more than 150 ms.

### 9.2 Text

Editing uses a Qt Quick `TextEdit` placed over the canvas at the current zoom, with formatting applied through `QTextCursor`. Font, size, bold, italic, underline and color apply to the selected characters. Text is stored as plain runs with attributes, never as HTML, which is also safer for Part B. Empty text boxes are removed. Pasting keeps only supported formatting.

### 9.3 Images and PDFs

- Add from the Insert button, by drag and drop, or by paste.
- Images: PNG, JPG, WebP if available, BMP, GIF (first frame), SVG.
- PDFs: choose all pages or a range. Pages are placed in a column as separate objects. Password-protected files ask for the password. Damaged files show an error.

### 9.4 Shortcuts

| Shortcut | Action |
|---|---|
| Ctrl+Z / Ctrl+Y, Ctrl+Shift+Z | Undo / redo |
| Ctrl+C / Ctrl+X / Ctrl+V / Ctrl+D | Copy / cut / paste / duplicate |
| Ctrl+A, Esc, Delete | Select all, deselect, delete |
| Ctrl+B / I / U | Bold / italic / underline in text |
| Space and drag | Navigate |
| Alt+S, Alt+W, Alt+H, Alt+X | Select, last pen, highlighter, eraser |
| Alt+W then 1 to 9, 0 | Choose pen 1 to 10 |
| Alt+A / Alt+Shift+A | Arrow / double arrow |
| Alt+Plus / Alt+Minus, Ctrl+0 | Zoom in / out, 100% |
| Alt+Left / Alt+Right | Rotate the selection by 15 degrees |
| Arrow keys / Shift+arrow keys | With a selection: move / resize. Without: pan / zoom |
| Ctrl+Shift+] / Ctrl+Shift+[ | Bring to front / send to back |
| Ctrl+E | Export |

Space and the arrow keys behave normally while typing.

---

## 10. Export

**Area:** bounds of all content, plus a margin of 5% of the longer side, at least 48 units. An empty board disables export.

**Background:** the color is always included. The pattern follows the setting (off by default) and can be changed in the export dialog.

| Format | Method |
|---|---|
| PNG, JPG | Drawn by `BoardPainter` at 1x, 2x (default) or 4x. Limited to 16,384 pixels per side and 100 megapixels. If reduced, the dialog states the final size first |
| SVG | Own writer: paths, text, embedded images. Highlighter uses `mix-blend-mode`. Imported PDF pages are embedded as high-resolution images |
| PDF | One page the size of the content, fully vector, with real text. Images keep their original resolution |

Rotation applies in every format. Emojis stay vector in SVG and PDF.

**PDF assembly**

1. Walk the objects in z order and group them into layers. A new layer starts at each highlighter or PDF page.
2. Draw the normal and highlighter layers as pages of one temporary PDF using `QPdfWriter`, so fonts are shared.
3. Build the final page in PDFium, placing each layer and each original PDF page in order, with Darken or Lighten blending for highlighters.
4. With no highlighter and no PDF page, the `QPdfWriter` file is used directly.

Boards larger than 200 inches are scaled to fit the PDF page limit. Files are written to a temporary name and renamed when complete, so a failed export never leaves a broken file. Exports run in the background with progress and cancel.

---

## 11. Build order

| Step | Phases | How |
|---|---|---|
| 1 | P00 Foundation | one agent |
| 2 | P01 storage, P02 ink, P03 recognition, P04 canvas, P05 input and tablet, P06 selection and editing, P07 interface, P08 text and notes, P09 images, emojis and PDFs, P10 export, P11 installer | in parallel |
| 3 | P12 Integration and final check | one agent |

Details, rules and gates are in `phases/README.md` and the phase files.

---

## 12. Testing

### 12.1 How

| Kind | Method |
|---|---|
| Unit | Qt Test on `core`, `ink`, `recognize`, `storage`, `export` |
| Tablet | Simulated events through Qt's window system interface: pressure, eraser end, buttons, proximity |
| Real Windows Ink | One short run using Windows' synthetic pen device. It needs the app in front, so please leave the mouse alone while it runs |
| Visual | Render, compare with reference images, and inspect screenshots |
| Hostile files | Altered and truncated `.wboard`, image and PDF files. |

Tests are independent and run in parallel with `ctest -j`, each within about a minute. A failing test is fixed, never skipped or loosened without being reported.

### 12.2 Performance targets (Release build, this computer)

| Measure | Target |
|---|---|
| Cold start to home screen | under 1 second |
| Idle, board open | 0 frames drawn, about 0% CPU |
| Memory, empty board | under 200 MB |
| Pan and zoom with 10,000 strokes | at least 120 frames per second |
| App time from pen event to submitted frame | under 8 ms |
| Open a board with 10,000 strokes | under 1 second |
| Setup file size | under 80 MB |
| Installed size | under 150 MB |

These are goals, not measurements. Any that are missed will be reported with the real figure.

### 12.3 What only you can test

No automated test can judge these on the Intuos Pro:

- [ ] Writing feels smooth, with no visible lag
- [ ] Light and heavy pressure look right in all textures
- [ ] The eraser end erases
- [ ] Each side button works, in Windows Ink and in WinTab
- [ ] Mouse selects while the tablet draws
- [ ] The highlighter behaves like yours in OneNote when pressing lightly and hard (D4)
- [ ] Holding still snaps shapes at a comfortable moment
- [ ] Scribble to erase never triggers during your normal writing

The pressure curve is in `src/ink/InkTuning.h`; hold time and scribble limits are in `src/recognize/RecognizeTuning.h`. Adjusting them is quick.

---

## 13. Traceability

The table that links every feature to its phase is in `phases/P12-integration.md`, section 7.

---

## 14. Risks

| Risk | Response |
|---|---|
| Qt's private WinTab API changes | Qt version is pinned and the call is in one file |
| PDFium's page embedding is marked experimental | Version is pinned and the output is tested in P10 |
| Partial erasing creates complex polygons | Simplify after each gesture, and limit points per piece |
| Boards folder is synced by OneDrive | Exclusive lock while open, and one clean file after closing |
| Vector pencil grain makes large PDFs | Size budget with coarser grain |
| Emojis typed inside text use the Windows color font, which may export poorly | Tested in P10. Fallback: replace them with the bundled vector emojis on export |
| Wacom driver remaps or hides buttons | Button test in Settings, and WinTab option |

---

## 15. Execution rules

See `phases/README.md`, section 4. The most important ones: agents write only in their own folders, never run git commands that change anything, never touch real boards, and report honestly.
