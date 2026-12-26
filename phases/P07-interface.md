# P07: Interface

**Runs:** in parallel. **Needs:** P00. **Module:** `ui`. **Owns:** `src/ui/`, `qml/`, `assets/icons/`, `tests/ui/`

## Purpose

All screens and controls: simple, similar to Microsoft Whiteboard, and smooth without being heavy. Works against the stand-ins, so it needs no other phase to be finished.

## Implementation

### 1. Structure
- `src/ui/AppController`: list of boards, navigation, settings. `src/ui/BoardController`: the open board, pens, tools, undo state, save state. They connect QML to `Services`. QML contains no logic beyond display.
- `qml/Theme.qml`: all colors, sizes, spacing and durations in one place. App name and icon come from the generated `Branding.h`, because the name may change.
- `qml/components/`: own buttons, popups, sliders, text fields and messages, based on Qt Quick Controls Basic.
- Every panel sets `blocksCanvas: true`.
- Style: light, rounded corners, soft shadows, animations of 120 to 180 ms that follow the Windows setting for reduced animations. No animation may repeat endlessly, because the app must use no resources when idle.

### 2. Home
Grid of boards with thumbnail, title and date. New board (default presets, or a menu to choose a background and pens). Rename in place, delete with an Undo message, search, sort by date or name, Settings. A friendly empty state. Only visible thumbnails are loaded.

### 3. Board
- **Bottom toolbar:** select, up to 10 pens and "+", eraser, shapes, text, note, emoji, insert. Pens show their color and texture. On a small window, extra items move into a menu.
- Once a tablet has been seen, small marks show which tool the mouse has and which the pen has. A tool button sets the tool for `lastUiDevice()`. The chosen pen is shared by both.
- **Top left:** back, title (click to rename), save state. **Top right:** undo, redo, export. **Bottom right:** zoom out, percentage, zoom in, fit to content.
- **Pen popup:** name, thickness slider, four textures, color, live preview, duplicate, delete.
- **Eraser popup:** normal or object, size.
- **Color picker:** 16 default colors, the last 8 used, a color field, hex code that can be edited, copied and pasted.
- **Selection bar:** near the selection, inside the window. Color, duplicate, to front, to back, delete. For text: font, size, bold, italic, underline, color, through `ITextEditing`.
- **Board background:** color, pattern, spacing.
- Places to fill by other modules, each loaded only if present: `qrc:/wb/text/TextEditorOverlay.qml`, `qrc:/wb/content/EmojiPicker.qml`, `qrc:/wb/content/PdfImportDialog.qml`.

### 4. Settings
| Page | Content |
|---|---|
| General | Storage folder with the choice to move boards, thickness when resizing, scribble to erase |
| Presets | Two lists, backgrounds and pens. Create, edit, duplicate, delete, choose the default. The board itself has a menu to use another one |
| Mouse and tablet | Mode of each device, input system, action of each pen button, a "press the button now" display, and a note that WinTab is better for two separate buttons |
| Export | Include background pattern |
| About | Version, GPLv3, third-party notices |

### 5. Export dialog
Format, scale, pattern, result of `IExporter::plan` (including a note if the size is reduced), progress and cancel, then "Open folder".

### 6. Shortcuts

| Shortcut | Action |
|---|---|
| Ctrl+Z / Ctrl+Y, Ctrl+Shift+Z | Undo / redo |
| Ctrl+C / X / V / D | Copy / cut / paste / duplicate |
| Ctrl+A, Esc, Delete | Select all, deselect, delete |
| Ctrl+B / I / U | Bold / italic / underline |
| Alt+S, Alt+W, Alt+H, Alt+X | Select, last pen, highlighter, eraser |
| Alt+W then 1 to 9, 0 | Pen 1 to 10 |
| Alt+A / Alt+Shift+A | Arrow / double arrow |
| Alt+Plus / Alt+Minus, Ctrl+0 | Zoom in / out, 100% |
| Alt+Left / Alt+Right | Rotate by 15 degrees |
| Arrow keys / Shift+arrow keys | With a selection: move / resize. Without: pan / zoom |
| Ctrl+Shift+] / Ctrl+Shift+[ | To front / to back |
| Ctrl+E | Export |

None of the single-key shortcuts work while typing. Space is handled in P05.

### 7. Messages and problems
- Short messages at the bottom, at most one at a time.
- Save state `Failing`: a red bar that stays until solved, with the reason and "Save a copy elsewhere".
- Damaged board: offer the backup. Board already open elsewhere: say so.
- A loading display appears only after 150 ms.
- Closing the app calls `flush`. If that fails, ask before closing.

### 8. Accessibility
Everything can be reached by keyboard, has a visible focus mark and a name for screen readers, and has enough contrast. The interface works at 100% to 200% Windows scaling.

## Gate
- [ ] Contract tests pass.
- [ ] Automated run: create, rename, draw, change pen, close, reopen, delete, undo delete.
- [ ] Screenshots of every screen and popup at 100% and 150% scaling were looked at, with nothing cut off or overlapping. They are saved in `tests/ui/screens/`.
- [ ] Every shortcut is tested, and none fires while typing.
- [ ] An 11th pen and deleting the last pen or the default preset are not possible.
- [ ] The save failure bar appears and disappears with the state.
- [ ] No QML warnings in the log. Idle for 10 seconds: 0 frames drawn.
