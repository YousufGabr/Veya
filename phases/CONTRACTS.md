# Contracts

**The headers in `src/contracts/` are the contract.** They are commented and short; read all of them before starting. This file explains what the headers cannot. Both were frozen from P00 to P11. P12 then made the changes requested in `phases/requests/`; they are in the headers and in this text. Part A is finished with all modules real; the stand-ins remain for tests of single modules.

| Header | Content | Implemented by |
|---|---|---|
| `Model.h` | objects, pens, presets, geometry helpers, encoding | P00, done |
| `Document.h` | the open board, undo, selection | P00, done |
| `Storage.h` | saving, library, settings | P01 |
| `Ink.h` | strokes, outlines, erasing geometry | P02 |
| `Recognize.h` | holding, shapes, scribbles | P03 |
| `Canvas.h` | the canvas | P04 |
| `Tools.h` | pointer events, tools, router | P05, tools see section 4 |
| `Edit.h` | actions on the selection | P06 |
| `Text.h` | text layout and editing | P08 |
| `Content.h` | pictures, emojis, PDF pages, import | P09 |
| `Export.h` | export | P10 |
| `Services.h` | how modules find each other | P00, done |
| `Grain.h`, `grain.glsl` | pencil grain, one text compiled for processor and graphics card | P00, done |
| `PdfiumThread.h` | the only thread that may call PDFium | P00, done |

Conventions: C++20, namespace `wb`, no exceptions across modules. Positions and sizes are board units (one pixel at 100% zoom). Angles are degrees, clockwise. Times in events are microseconds.

---

## 1. Model

- Everything inside `Object::data` is **relative to `origin` and unrotated**, and `origin` is the middle of the unrotated bounds. Use `recentred()` after building or changing geometry, so this stays true.
- Objects are immutable once shared. To change one: copy it (`Object n = *old;`), change the copy, and pass it to `Document::apply` with the same id.
- There is no scale field. `resized` changes the data itself:
  - Thickness is multiplied by `sqrt(sx*sy)` when the policy says so. Fragments have no separate thickness, so they always scale.
  - The minimum size is 4 units, and flipping is not possible.
  - Text boxes: `sy == 1` changes only the width; otherwise the font size follows `sy`. Changing only the height does nothing.
  - Emojis always stay square. For images and PDF pages, the caller keeps the proportions unless Shift is held.
  - A selection of several objects with a rotated one among them may only be resized in proportion (the caller's job).
- Shapes: `Line` has 2 vertices, `Polygon` 3 or more, `Ellipse` one entry with the radii. Arrows are lines with `headStart` or `headEnd`; use `arrowHeads()` for their open, V-shaped heads (first point = tip), so that canvas, export and erasing agree. The line runs to the tip. Dashes and dots (`ShapeData::style`) are made in `IInkGeometry::outline` only.
- Pencil grain is `grain(local + grainOffset, pressure)`. `recentred()` keeps `grainOffset` right, so the grain never moves. Fragments have one `grainPressure`, the average of their stroke; for shapes pressure is 0.5.
- Highlighters use `highlighterOn(color, darkBoard)`: they darken a light board and lighten a dark one with a toned-down color. The canvas, thumbnails, clipboard and all exports use the same function (`cover.glsl` repeats it).
- `decodeObject` checks everything and may be used on data from strangers.

## 2. Document

- One user gesture is one `apply`. `Change.before` may be left out for changed objects.
- An empty `z` puts the object on top. Pieces of an erased object keep the original's `z`.
- For steps that belong together over time (arrow keys, text being typed), give the same `mergeKey`, and a new one when a new step should start.
- `changed` is sent for `apply`, `undo` and `redo` alike, always with `before` and `after` as they took effect.

## 3. Life of an open board

`ui` does this, in this order. The stand-in `src/fakes/ui/FakeUi.cpp` and `tests/testkit/TestBoard.h` show it.

1. `library->open(id)` gives a session. The last `shared_ptr` closes it.
2. Create the `ToolContext`; `canvas->setSession`; then `setContext` on `edit`, `textEditing` and `import`; then `router->attach`.
3. Closing: `textEditing->setContext(nullptr)` (this commits text), `router->attach(nullptr, nullptr)`, `import`, `edit`, clear the selection, `canvas->setSession(nullptr)`, stop the exporter if it is busy, `content->release(assets)`, `flush`, release the session.

`Services::openFile` (set by `ui`) opens a board file given on the command line; `IBoardLibrary::openFile` turns its path into an id. `installUi` must run after `installInput`, because the event filter installed last is asked first. `text` filters events at the application for the same reason: it must see presses before the router keeps them.

`BoardInfo::thumbnail` is a PNG, not a picture, so that long lists stay small in memory.

`QML`: the canvas is `WhiteboardCanvas` from `import Whiteboard.Canvas`. The interface starts with `qrc:/wb/ui/Main.qml`. Items that take presses away from the canvas set `property bool blocksCanvas: true`. Other fixed addresses, each loaded only if it exists:

| Address | From |
|---|---|
| `qrc:/wb/text/TextEditorOverlay.qml` | P08. Fills the canvas, visible only while editing |
| `qrc:/wb/content/EmojiPicker.qml`, signal `picked(string code)` | P09 |
| `qrc:/wb/content/PdfImportDialog.qml`, function `ask(string path, int pages, bool needsPassword)` | P09. Calls the import itself |

Modules give their QML files what they need themselves, for example with `qmlRegisterSingletonInstance("Whiteboard.Text", 1, 0, ...)` in their `install` function.

## 4. Tools

| Tool | Provided by |
|---|---|
| Draw, Pan | P05 |
| Select, Erase, Shape, Arrow | P06 |
| Text, Note | P08 |
| Emoji | P09 |

Each module adds its tools to `Services::tools`. The router creates one of each per device, sets `ToolContext::options` before each event, and sends `Hover` events between gestures. A tool that shows something while hovering (eraser circle) also gets `cancel` when another tool takes over.

Selection handles are at fixed places so that P06 can test for clicks: 8 squares on the frame and a round one `RotateHandleOffsetPx` above the top edge. P04 draws them, P06 decides what they do. P06 also keeps the selection frame on the canvas current when the selection or the document changes.

## 5. Results of the risk checks

| Question | Answer |
|---|---|
| Does PDFium keep a blend mode for a whole embedded page? | **Yes.** `Darken` works, overlaps do not darken, no pictures appear, text stays text. Example: `tests/spikes/spike_pdf.cpp` |
| Does `BlendOp::Min` work in a `QSGMaterialShader`? | **Yes**, on Direct3D 11. Example: `tests/spikes/spike_blend.cpp`. Shaders need `BATCHABLE` in `qt_add_shaders`, or drawing fails |
| Does a window event filter get tablet events first? | **Yes.** Accepting them stops Qt's mouse events; ignoring them (`e->ignore(); return true;`) makes Qt send mouse events instead. Example: `tests/spikes/spike_tablet.cpp` |
| Do processor and graphics card agree on the grain? | **Yes**, within 0.6 of 255 |

## 6. Building and testing a module

Module names: `storage`, `ink`, `recognize`, `text`, `content`, `render`, `edit`, `export`, `input`, `ui`.

1. Create `src/<module>/CMakeLists.txt`. Start from the stand-in in `src/fakes/<module>/`:
   ```cmake
   wb_add_module(ink SOURCES A.cpp A.h LIBS clipper2)
   ```
   Available libraries: `clipper2`, `earcut`, `pdfium` (already in `wb_core`), and Qt's Quick, QuickControls2, Sql, Svg, Concurrent, Network, `Qt6::GuiPrivate`, `Qt6::QuickPrivate`.
2. Implement `void wb::install<Module>(Services&)`.
3. From Git Bash:
   ```sh
   sh tools/build.sh P02 ink              # build with only "ink" real, run all tests
   sh tools/build.sh P02 ink -L ink       # only tests with the label "ink"
   sh tools/build.sh P02 ink none         # build only
   sh tools/run.sh P02 Whiteboard         # start a program with Qt on PATH
   ```
   The full output is in `build/<phase>/configure.log` and `build.log`. Stop only programs you started yourself, by their process id, because other agents run programs with the same names.
4. Tests go to `tests/<module>/test_*.cpp`; each file becomes a program. For anything special, write `tests/<module>/CMakeLists.txt` and use `wb_add_test(name SOURCES ... LIBS ... [SCREEN])`. `SCREEN` is for tests that need keyboard focus.
   Single tests of an existing build, also with patterns such as `"a|b"`: `sh tools/test.sh P02 -R "ink|text"`.
5. For speed measurements in a Release build: `cmake --preset release -B build/<phase>-release`, through `tools/dev.cmd`.

Test tools in `tests/testkit/`: `TestMain.h` (program with temporary folders, `Modules`), `TestBoard.h` (window with canvas and open board, mouse and tool helpers), `TabletSim.h` (simulated pen), `BoardFactory.h` (objects and boards), `ImageCompare.h` (reference pictures; those in `tests/render/reference` belong to a build with all modules real, renew them with `WB_UPDATE_REFERENCES=1` and look at them). `tests/integration/Whole.h` starts the complete app in the test program, and `RandomUse.h` uses it at random; both need `WB_REAL=all`.

- `tests/contracts/<module>/` must pass with your real module. Parts inside `#ifdef WB_REAL_<MODULE>` only apply to real modules. If a contract test seems wrong, do not change it; describe it in `phases/requests/`.
- **Look at pictures of what you draw.** In P00 a stand-in drew dashed strokes while every test passed.
- Test windows show 2 pixels in the corner of the screen, because Windows does not draw windows that are completely outside.

| CMake setting | Meaning |
|---|---|
| `WB_REAL=ink;render` | These modules are real; the others use `src/fakes/<module>` |
| `WB_REAL=all` | Everything real (P12) |
| `WB_SPIKES=ON` | Also build the risk checks |
