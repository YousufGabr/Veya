# P00: Foundation

**Runs:** first, alone. **Needs:** nothing. **Owns:** root files, `cmake/`, `tools/`, `third_party/`, `src/contracts/`, `src/core/`, `src/fakes/`, `src/app/`, `tests/contracts/`, `tests/core/`

## Purpose

Make it possible for all other agents to work without waiting for each other. At the end there is a program that builds and starts, in which every module is a simple stand-in that a later phase replaces.

## Implementation

### 1. Toolchain
- `tools/setup.ps1` downloads in parallel, checks and extracts:

| Item | Source and check |
|---|---|
| Qt 6.12.1 `qtbase`, `qtdeclarative`, `qtsvg`, `qttools` | `https://download.qt.io/online/qtsdkrepository/windows_x86/desktop/qt6_6121/qt6_6121_msvc2022_64/qt.qt6.6121.win64_msvc2022_64/`, each with its `.sha1` |
| `qtshadertools` | same folder level, `qt.qt6.6121.addons.qtshadertools.win64_msvc2022_64/` |
| PDFium `chromium/8230`, `pdfium-win-x64.tgz` | GitHub `bblanchon/pdfium-binaries`, SHA-256 `87e9e231c61305fb571cd18e2fa19f9d95a2f3604bd2214a82153da9bfaebdfa` |
| Clipper2, earcut.hpp | pinned to an exact commit |
| Fluent emoji, flat style without skin tones | commit `1ffb34c752ecf5d402f04cfb4b392c77f57c54bc`, into `third_party/emoji/` |
| Inno Setup 7.1.1 x64 | SHA-256 `8a5a6711c3766a6e5fb74f280ba0e3551e719ce94538d901fdbd1f8f9920b3f0`, portable mode, into `.tools/` |

- Qt goes to `C:\Qt\6.12.1\msvc2022_64`, with a `qt.conf` if the archives do not contain one. `aqtinstall` 3.3.0 cannot find this version, so do not use it.
- Extract with `C:\Windows\System32\tar.exe`. If it cannot read an archive, use `py7zr` in a temporary Python environment.
- `tools/dev.cmd <command>` loads `vcvars64.bat`, then puts Visual Studio's CMake and Ninja first. **Strawberry Perl's `g++`, `cmake` and libraries are on PATH and must never be used:** force `cl` and set `CMAKE_IGNORE_PREFIX_PATH=C:/Strawberry/c`.
- `tools/with-screen.ps1 <command>` holds a named Windows mutex so only one agent uses the screen at a time.

### 2. Build system
- Presets: `phase` (RelWithDebInfo, 3 jobs), `release`, `debug`. Precompiled headers. Warnings are errors for own code.
- Implement `WB_REAL` as described in `CONTRACTS.md` section 12. A module's folder is only read when it is listed in `WB_REAL`.
- `cmake/Branding.cmake`: app name, version, file extension and icon path in one place. It generates `Branding.h` and a file for the installer, because the name may change later.
- `LICENSE` (GPLv3), `README.md`, `.gitignore` for the user's use (`build/`, `dist/`, `.tools/`, `third_party/` downloads).

### 3. Risk checks
Small programs in `tests/spikes/`. Record each answer in `phases/status/P00.md` and in the phase file concerned.

| Question | If not | Tell |
|---|---|---|
| Does PDFium keep the blend mode for a whole embedded page (`FPDF_NewXObjectFromPage`, `FPDFPageObj_SetBlendMode`)? | highlighter at 40% opacity | P10 |
| Does `BlendOp::Min` work in a `QSGMaterialShader`? | merge the outline, 40% opacity | P04 |
| Does a window event filter receive tablet events before Qt Quick? | override `QQuickWindow::tabletEvent` | P05 |

### 4. Core
- `Model`: everything in `CONTRACTS.md` section 1. The decoder treats input as hostile: limits on counts, finite numbers only, no allocation based on an unchecked size.
- `Document`: apply, undo, redo, `z` keys, and a grid index with cells of 1024 units plus a list for very large objects.
- UUIDv7 generator, so IDs sort by creation time.
- `Grain.h` and `grain.glsl`, `PdfiumThread`, `Selection`.

### 5. Stand-ins
Each is small but usable: an in-memory store, constant-width ink, no shape recognition, a canvas drawn with `QPainter`, mouse-only input, plain text, grey boxes for pictures, PNG-only export, and a one-button interface.

`src/app/main.cpp` creates `Services`, calls every `install` function and opens the window.

### 6. Shared test tools
In `tests/contracts/`: contract tests per interface, `TabletSim` (simulated pen events with pressure, eraser end, buttons and proximity through Qt's window system interface), `BoardFactory` (generates boards of any size), and image comparison with a tolerance.

## Gate
- [x] `tools/setup.ps1` works from a clean state, and running it again changes nothing.
- [x] The app starts with all stand-ins, using Direct3D 11. One can draw with the mouse and undo.
- [x] No Strawberry path in the configure log.
- [x] All contract tests pass against the stand-ins.
- [x] Random edits followed by full undo return the exact original document. Every object type survives encode and decode. Damaged data gives an error, never a crash.
- [x] Each module builds alone: an empty example folder can replace each stand-in through `WB_REAL`.
- [x] `CONTRACTS.md` refers to the headers, which are the contract.
