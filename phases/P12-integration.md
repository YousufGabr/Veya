# P12: Integration and final check

**Runs:** last in Part A, alone. **Needs:** P01 to P11 passed. **Owns:** everything

## Purpose

Join the separately built modules into one app, fix what only shows up when they work together, and check every requirement.

## Implementation

### 1. Before joining
1. Read every file in `phases/status/` and `phases/requests/`.
2. Decide on the requested interface changes together, so each module changes only once. Update `CONTRACTS.md`.
3. Check that no phase wrote outside its folders.

### 2. Joining
Turn stand-ins into real modules in this order, running all contract tests after each step. The order makes the cause of a problem easy to find:

`storage`, `ink`, `render`, `input`, `edit`, `recognize`, `text`, `content`, `export`, `ui`

Then build with `WB_REAL=all`. The stand-ins stay in the repository for tests.

### 3. Problems to look for
- Two modules measuring bounds or outlines differently (ink, canvas, export).
- A finished stroke flickering when the canvas takes it over.
- Undo steps when shape detection, scribble and autosave work together.
- Keyboard focus between text editing, shortcuts and Space.
- Text jumping when editing starts or ends.
- Order of closing: finish text, finish the stroke, `flush`, then release PDFium and the graphics.
- Pencil grain differing between screen and PDF.
- Highlighter on dark boards in all export formats.

### 4. Whole-app tests
In `tests/integration/`, side by side where possible:

1. A complete session: create a board, draw with the simulated pen, make shapes, erase, write text, add a note, emoji, image and PDF, rotate, undo everything, redo everything, export in four formats, close, reopen, compare.
2. End the process at 20 random moments of that session. Afterwards the board opens with everything up to the last finished action.
3. 30 minutes' worth of random actions, played quickly, without a crash, growing memory or a difference between document, file and canvas.
4. A board with 10,000 strokes, 100 images and 50 PDF pages.

### 5. Performance (Release, this computer)

| Measure | Target |
|---|---|
| Cold start to home screen | under 1 second |
| Idle, board open | 0 frames, about 0% processor use |
| Memory, empty board | under 200 MB |
| Pan and zoom with 10,000 strokes | at least 120 frames per second |
| Pen event to submitted frame | under 8 ms |
| Open a board with 10,000 strokes | under 1 second |
| Setup file | under 80 MB |

Measure, find the cause of any miss, fix it, measure again. Run performance tests alone, never beside others, or the figures are worthless. Report real figures, including targets that were missed.

### 6. Finish
- Review the complete code for errors, unclear parts, duplicate code and unused parts.
- Loading displays and animations feel the same everywhere.
- `README.md` (what it is, how to build), `THIRD_PARTY.md` from the notices, About page.
- Run P11's `package.ps1` and repeat its tests with the finished app.

### 7. Requirements

| Feature plan section | Built in | Check |
|---|---|---|
| 1 Canvas and navigation | P04, P05, P06 | session test |
| 1 Emojis and sticky notes | P08, P09 | session test |
| 2 Writing, pens, colors | P02, P05, P07 | session test, user |
| 3 Shape detection | P03, P05 | session test, user |
| 4 Graphic tablet | P05, P07 | simulation, **user** |
| 5 Erasing and scribble | P02, P03, P05, P06 | session test, user |
| 6 Text boxes | P08 | session test |
| 7 Images and PDFs | P09 | session test |
| 8 Keyboard shortcuts | P05, P06, P07 | shortcut test |
| 9 Main interface | P07 | screenshots |
| 10 Presets | P01, P07 | session test |
| 11 Storage and autosave | P01 | random ending test |
| 12 Export | P10 | comparison |
| 13 Performance and feel | P04, P12 | measurements |
| 14 Settings | P01, P07 | session test |
| Rotation, thickness setting, setup file | P06, P11 | session and setup tests |

## Gate
- [x] All tests pass with `WB_REAL=all`.
- [x] Every row above confirmed, except those marked "user".
- [x] `dist/Whiteboard-Setup.exe` works installed and portable.
- [x] The final report lists measured figures, known problems and open requests.

## For the user: testing on the Intuos Pro

Part A counts as complete only after these, because no automated test can judge them:

- [ ] Writing feels smooth, with no visible lag
- [ ] Light and heavy pressure look right in all textures
- [ ] The eraser end erases
- [ ] Each side button works, in Windows Ink and in WinTab
- [ ] The mouse selects while the tablet draws
- [ ] The highlighter behaves like yours in OneNote when pressing lightly and hard
- [ ] Holding still snaps shapes at a comfortable moment
- [ ] Scribble to erase never triggers during your normal writing

Values to adjust: `src/ink/InkTuning.h` and `src/recognize/RecognizeTuning.h`.
