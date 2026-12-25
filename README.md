# Whiteboard

A lightweight, local-first whiteboard for Windows with pressure-sensitive ink, written in C++ with Qt 6. Free software under the GNU General Public License, version 3 (see `LICENSE`).

## Building

Needs Windows 10 or 11, Visual Studio 2022 with C++, and Python 3.11 or newer.

```powershell
powershell -ExecutionPolicy Bypass -File tools\setup.ps1     # Qt, PDFium and other parts; about 300 MB
tools\dev.cmd cmake --preset release -DWB_REAL=all
tools\dev.cmd cmake --build build\release
tools\dev.cmd build\release\bin\Whiteboard.exe
```

The setup file: `powershell -ExecutionPolicy Bypass -File packaging\package.ps1`, result `dist\Whiteboard-Setup.exe`. It installs for one user or, with the portable option, into any folder without touching the rest of the computer.

Tests: `tools\dev.cmd ctest --test-dir build\release -j 4`. Those named `speed` only mean something when nothing else runs. Do not move the mouse or pen during `input_test_windows_pen`.

## More

- Boards are single `.wboard` files in `Documents\Whiteboards` (can be changed in the settings), saved after every action.
- `THIRD_PARTY.md` lists the parts from others and their licences.
- `phases/README.md` describes how the project is divided, `phases/CONTRACTS.md` how the parts work together.
