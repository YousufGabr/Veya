# Whiteboard App: Feature Plan

A lightweight, local-first whiteboard app to replace the retired Microsoft Whiteboard desktop app, with improvements inspired by OneNote and similar apps.

> **Scope note:** Online groups (Part B) will only be started after the full application (Part A) is completely done. Part A must work fully without an account or internet connection.

**Confirmed decisions:** open source under GPLv3, C++ with Qt 6, and a 2017 Wacom Intuos Pro (Pro Pen 2) as the test tablet.

Items marked **(proposed)** are suggestions that have not been confirmed yet. Everything else in the feature sections is a requirement.

---

# Part A: The main application

## 1. Canvas and navigation

- Every whiteboard has an infinite canvas.
- Users can draw, write text, and add stickers, arrows and shapes.
- Holding the space bar lets the user navigate around the canvas.
- Every object can be moved and resized.
- The color of drawn or written objects can be changed by selecting them and picking a new color.

## 2. Writing and pens

### Writing feel
- Smooth writing experience like OneNote.
- Line thickness varies with pen pressure on a graphic tablet.

### Pen set
- Three pens by default: 1 normal pen, 1 pencil, 1 highlighter.
- Users can have up to 10 pens, with the same or different textures.
- Each pen has its own:
  - thickness
  - color
  - texture: normal pen, ink, pencil or highlighter

### Colors
- A set of default colors to choose from.
- A small section for recently used colors.
- The color's hex code can be copied or changed.

## 3. Shape detection

- Holding the pen still at the end of a stroke converts a hand-drawn shape into a clean one.
- Straight lines and arrows are detected too.
- Dimensions can be adjusted while still holding, and later by selecting and resizing the shape.
- Detected shapes always use the selected pen's thickness, regardless of pen pressure.

## 4. Graphic tablet support

- Graphic tablets are recognized automatically.
- The mouse and the tablet can be in different modes at the same time.
  - Mouse default: selection mode
  - Tablet default: draw mode
- The other end of the tablet pen is detected as an eraser.
- Holding the pen button temporarily switches to selection mode.
- **(proposed)** On pens with several buttons, users can choose what each button does, including erasing.
- **(proposed)** Support both Windows Ink and WinTab, with a manual switch in settings in case automatic detection fails.

## 5. Erasing

- **Normal eraser:** a round circle that erases only what it touches.
- **Object eraser:** deletes the entire line, shape or object it is clicked on.
- Users can switch between the two modes.
- **Scribble to erase:** scribbling over an object deletes both the object and the scribble.
  - Optional, on by default.
  - **(proposed)** One undo restores everything the scribble removed.

## 6. Text boxes

- Text is added in text boxes on the canvas.
- Formatting options: font style, size, bold, italic, underline and color.
- Formatting can be applied to individual characters, so one text box can contain mixed styles.

## 7. Images and PDFs

- Images can be added to a whiteboard.
- PDFs can be added to a whiteboard.

## 8. Keyboard shortcuts

- Shortcuts similar to Microsoft Whiteboard, including undo, redo and Ctrl+D to duplicate.

**Proposed starting set, to be confirmed:**

| Shortcut | Action |
|---|---|
| Ctrl+Z | Undo |
| Ctrl+Y or Ctrl+Shift+Z | Redo |
| Ctrl+D | Duplicate |
| Ctrl+C / Ctrl+X / Ctrl+V | Copy / cut / paste |
| Ctrl+A | Select all |
| Delete | Delete selection |
| Ctrl+B / Ctrl+I / Ctrl+U | Bold / italic / underline in text |
| Space (hold) | Navigate the canvas |

## 9. Main interface

- Simple main screen, similar to Microsoft Whiteboard.
- Boards can be added, deleted and renamed.
- Settings are reachable from the main screen, to adjust presets and other options.

## 10. Whiteboard presets

- Backgrounds and pens have separate presets: a background preset saves the background color and pattern, a pen preset saves the number of pens and each pen's settings.
- Users can have multiple presets of each kind, but only one of each can be the default.

## 11. Storage and autosave

- Whiteboards save automatically so that no work is lost. **This is a top priority.**
- All whiteboards are stored locally, in the default path set in the app's settings.

## 12. Export

- Formats: JPG, PNG, SVG and PDF.
- PDF export is vector, so it does not pixelate when zoomed.
- The export area is detected automatically from the board's content, with a good margin around it.
- The background color is always included.
- The background pattern is not included by default. A setting lets the user include it.

## 13. Performance and feel

- The app must be lightweight and use as few computing resources as possible. **This is a top priority.**
- Subtle animations, and loading screens if needed, so the app feels smooth and interactive rather than blocky.

## 14. Settings summary

| Setting | Default |
|---|---|
| Storage path for whiteboards | App default folder |
| Default whiteboard presets | One background preset and one pen preset |
| Mouse mode | Selection |
| Tablet mode | Draw |
| Scribble to erase | On |
| Include background pattern in exports | Off |
| Tablet input system (proposed) | Automatic |

## 15. Possible future version

- A version for Android and iOS tablets.

---

# Part B: Online groups

> **Do not start this part until the full application in Part A is completely done.**

## 16. Group features

- Users can create online groups.
- The group admin can create invites for other people.
- Each member can add their personal whiteboards to the group.
- Other members can copy a shared whiteboard and edit the copy in their own private space.
- Changes to a shared board reach the group only when its owner presses "Update shared version".

## 17. Proposed group behavior

All items in this section are **(proposed)**:

- Boards stay local. Adding one to a group uploads a copy.
- Copies are independent, so edits never affect the original.
- Existing copies are not changed by updates, and cannot be recalled after a board or member is removed.
- Invites can expire and can be cancelled.
- Admins can remove members and boards.
- Users can delete their account and uploads.

## 18. What groups will need

- An online service for accounts, groups, permissions and file storage, preferably a ready-made backend.
- A budget for running costs, and a size limit for shared boards.
- Encrypted transfer and private storage.
- Strict checking of every board, image and PDF received from other people.

---

# Part C: Technical plan

## 19. Technology

The language, framework, licence and test tablet are confirmed. The other rows are **(proposed)**.

| Area | Choice |
|---|---|
| Language | C++ |
| Framework | Qt 6, with Qt Quick for the interface |
| Licence | Open source, GPLv3 |
| Test tablet | Wacom Intuos Pro (2017) with Pro Pen 2: two side buttons and an eraser end |
| Canvas | Custom GPU-drawn renderer |
| Board storage | One SQLite file per board, written as changes happen |
| First platform | Windows |

**Performance approach (proposed):** draw only what is visible, cache finished strokes, and redraw only when something changes.

## 20. Preparations for groups during Part A (proposed)

Only these foundations are included early, so the app does not need reworking later. No online features are built in Part A.

- Permanent unique IDs for every board and object
- A version number in the file format
- A self-contained format for sharing, separate from the live database file
- Images and PDFs stored once and referenced

## 21. Known challenges (proposed)

| Challenge | Planned approach |
|---|---|
| Realistic pencil grain is normally an image, which blurs in a vector PDF | Use a vector-based grain, or accept pencil strokes as an exception |
| Qt displays imported PDFs as images | Use an extra library to embed the original pages when exporting |
| Tablet drivers behave differently | Support Windows Ink and WinTab, and test on the Wacom Intuos Pro first |
| Some users' pens have no eraser end (the test tablet's Pro Pen 2 has one) | Let users assign any pen button to the eraser |
| GPL can complicate publishing on Apple's App Store | Review licensing before starting an iOS version, and before accepting code from other contributors |
| Scribble to erase may mistake shading or messy writing for erasing | Strict detection, and a single undo |
| Very large boards may exceed practical JPG and PNG sizes | Limit the resolution and tell the user |

## 22. Build order (proposed)

### Part A
- [ ] **Phase 1:** Pen input, smooth ink, navigation and zoom, tested on the Wacom Intuos Pro
- [ ] **Phase 2:** Autosave, undo and redo, selection, and both erasers
- [ ] **Phase 3:** Shape detection and scribble to erase
- [ ] **Phase 4:** Main interface, pens, colors, presets and settings
- [ ] **Phase 5:** Text boxes, stickers, images and PDFs
- [ ] **Phase 6:** Export, remaining shortcuts, animations and performance polish
- [ ] **Checkpoint:** Every Part A feature is finished and tested

### Part B (only after the checkpoint)
- [ ] **Phase 7:** Accounts, groups and invites
- [ ] **Phase 8:** Sharing and copying whiteboards
- [ ] **Phase 9:** Security testing and release of online groups

The Android and iOS version is not scheduled yet.

## 23. Decisions

### Settled
- [x] The app will be open source under GPLv3.
- [x] The 2017 Wacom Intuos Pro with Pro Pen 2 will be used for testing.
- [x] Shared boards update only through an "Update shared version" button.
- [x] The app will be built with C++ and Qt 6.

### Still open

Nothing is blocking Phase 1. Items marked **(proposed)** can be confirmed or changed when their phase begins.
