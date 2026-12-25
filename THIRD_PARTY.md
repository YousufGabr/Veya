# Third-party parts

Whiteboard is free software under the GNU General Public License, version 3 (`LICENSE`). It contains:

| Part | Used for | Licence |
|---|---|---|
| [Qt](https://www.qt.io) 6.12.1 | window, interface, graphics, text, pictures | LGPL 3 / GPL 3; its own parts in `third_party/notices/qt.txt` |
| [PDFium](https://pdfium.googlesource.com) | reading and writing PDF | BSD 3-Clause, Apache 2.0 |
| [SQLite](https://sqlite.org) (part of Qt) | board files | public domain |
| [Clipper2](https://github.com/AngusJohnson/Clipper2) | outlines and erasing | Boost 1.0 |
| [earcut.hpp](https://github.com/mapbox/earcut.hpp) | areas on the canvas | ISC |
| [Fluent UI Emoji](https://github.com/microsoft/fluentui-emoji) | emojis | MIT |
| Microsoft Visual C++ runtime | needed by the program | Visual Studio 2022 licence terms, redistributable |
| [Inno Setup](https://jrsoftware.org) | setup file and uninstaller | Inno Setup License |

The full texts are in `third_party/notices/` and `third_party/pdfium/`, in the app under Settings, About, and in the folder `licenses` of an installed copy. After an update of Qt, run `python tools/qt_notice.py <Qt folder>`.
