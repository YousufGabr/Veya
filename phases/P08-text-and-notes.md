# P08: Text boxes and sticky notes

**Runs:** in parallel. **Needs:** P00. **Module:** `text`. **Owns:** `src/text/`, `qml-modules/text/`, `tests/text/`

## Purpose

Text boxes with formatting for single characters, and sticky notes like those in Microsoft Whiteboard.

Implements `ITextLayout`, `ITextEditing`, the tools `Text` and `Note`, and `TextEditorOverlay.qml`.

## Implementation

### 1. One layout for everything
`ITextLayout::layout` builds a `QTextDocument` from the runs. Canvas, editor and export all use it, so text never moves when editing starts or in an exported file. Turn off font hinting and use design metrics, so line breaks do not change with zoom.

### 2. Runs
- Converting runs to a document and back must give the same runs. Neighbouring runs with the same format are joined.
- Stored as plain data, never as HTML.
- Fonts missing on this computer are shown with a replacement, and the original name is kept.
- Right-to-left text such as Arabic, and mixed directions, must work, because Qt supports them and users write in them.

### 3. Editing
- `TextEditorOverlay.qml` holds a Qt Quick `TextEdit`, placed over the object with the canvas zoom and the object's rotation. The canvas hides the original through `setHidden`.
- Formatting works on the selected characters through `QTextCursor`. Without a selection it applies to what is typed next.
- Font, size, bold, italic, underline and color. `currentFormat` reports mixed values so the toolbar can show them.
- While editing, Ctrl+Z undoes typing. When editing ends, everything becomes one command in the board's history.
- Commit on Esc, a click outside, or a tool change. An empty text box is removed.
- **Safety:** also commit after 2 seconds without typing and when the window loses focus, joined into one undo step, so autosave covers text being written.
- Pasting keeps only supported formatting and removes images, links and tables.

### 4. Text tool
Click places a box that grows with the text. Dragging sets a fixed width, and text wraps. The last used format is remembered.

### 5. Sticky notes
- Click places a note of 200 by 200 units with a soft shadow, and typing starts immediately.
- Colors: yellow, orange, pink, purple, blue, green, grey, white.
- Text is centred and shrinks to fit, down to 40% of its size. Below that the note grows in height. `textScale` returns the factor.
- Notes can be resized, rotated and recolored. Changing a note's color changes the paper; the text color is part of the text formatting.

## Gate
- [ ] Contract tests pass.
- [ ] Runs survive conversion both ways for 1,000 random formatted texts, including Arabic, emojis and line breaks.
- [ ] Bold on two letters in the middle of a word changes only those.
- [ ] Line breaks are identical in the editor, the layout and a `QPainter` drawing at 5%, 100% and 1000% zoom.
- [ ] Editing works on a box rotated by 30 degrees.
- [ ] Ending the process 3 seconds after the last key loses no text, tested with a recording session stand-in.
- [ ] Long text in a note never runs over its edge.
- [ ] Pasting from a web page or Word leaves only allowed formatting.
