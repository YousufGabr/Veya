# P09: Images, emojis and PDFs

**Runs:** in parallel. **Needs:** P00. **Module:** `content`. **Owns:** `src/content/`, `qml-modules/content/`, `assets/emoji/`, `tests/content/`

## Purpose

Add pictures, PDF pages and emojis to a board, and deliver them sharp at every zoom level.

Implements `IContentSource`, `IContentImport`, the tool `Emoji`, `EmojiPicker.qml` and `PdfImportDialog.qml`.

## Implementation

### 1. Images
- PNG, JPG, BMP, GIF (first frame), SVG, and WebP if Qt's installed plugins can read it.
- The original file is stored unchanged through `IAssetStore`, so nothing loses quality and the same picture is stored once.
- Respect the rotation stored in photos.
- Placed at its natural size, or reduced to 60% of the visible area if larger. Several files are placed side by side.
- Limits: 100 MB per file and 200 megapixels. Beyond that, a clear message.
- SVG files with scripts or links to outside files are drawn without them. Nothing is ever loaded from the internet.

### 2. PDFs
- PDFium through `PdfiumThread` only.
- `PdfImportDialog.qml`: number of pages, all or a range such as "1-3, 7", and a password if needed. The password is not stored; a PDF that needs one is saved as an unlocked copy on the board, and the dialog says so.
- Pages are placed in a column with 24 units between them, each as its own object. The file is stored once.
- Limit: 500 pages per import, with a message. A damaged file gives an error.

### 3. Delivering pictures
- `picture` answers at once with the best version in memory, starts better work on a worker thread, then emits `ready`.
- Sizes in steps of a factor of two. Only one version per object is being made at a time; outdated requests are dropped.
- When a region is requested, a PDF page is drawn only there, so extreme zoom stays sharp without huge pictures.
- Memory limit: 256 MB, oldest first.
- Animated pictures show one frame, so an idle board uses no resources.

### 4. Emojis
- Copy the 1,595 flat SVG files from `third_party/emoji/` into `assets/emoji/`, named by code, and build `index.json` with name, category, search words and order from their metadata.
- The object stores only the code, so boards stay small. An unknown code shows a neutral placeholder and is kept.
- **Picker:** categories like in Windows, search by name, the last 24 used. Pictures are made only for visible rows. Opens in under 100 ms.
- Click places the emoji at 64 units. The tool stays active until another is chosen or Esc is pressed. Dragging an emoji from the picker onto the board also works.
- Check that Qt's SVG module draws every file correctly. For the few that fail, convert them to simpler SVG and keep a list.

### 5. Painting for export
`paint` draws into any `QPainter`: emojis and SVG as vector, images at their original resolution. PDF pages are drawn at 300 dots per inch here; P10 embeds the original page itself in PDF exports.

## Gate
- [ ] Contract tests pass.
- [ ] All 1,595 emojis draw, checked automatically against empty and one-color results. An overview picture was looked at.
- [ ] The same image added twice is stored once. The stored file is identical to the original, byte for byte.
- [ ] A page range, a PDF with a password and a rotated PDF page are placed correctly.
- [ ] 300 damaged images and PDFs give errors without a crash or freeze.
- [ ] A board with 200 photos stays within the memory limit.
- [ ] At 1000% zoom, PDF text is sharp.
- [ ] The interface is never blocked for more than 8 ms while importing.
