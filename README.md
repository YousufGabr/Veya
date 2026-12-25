# Whiteboard

A lightweight, local-first whiteboard for Windows with pressure-sensitive ink, written in C++ with Qt 6. Free software under the GNU General Public License, version 3 (see `LICENSE`).

## What you need

- Windows 10 or 11, 64-bit
- Visual Studio 2022 Community, up to date, with the workload "Desktop development with C++". It includes CMake (3.29 or newer) and Ninja.
- Python 3.11 or newer, available as `python`

`tools\dev.cmd` expects Visual Studio in its default folder. For another edition or folder, change the line `set "VS=..."` there. Qt is installed to `C:\Qt`.

## Starting the app from source

Run these in PowerShell, in the project folder.

1. Download Qt, PDFium, Inno Setup and the other parts (about 300 MB). Needed once; running it again only fetches what is missing.

   ```powershell
   powershell -ExecutionPolicy Bypass -File tools\setup.ps1
   ```

2. Configure and build:

   ```powershell
   tools\dev.cmd cmake --preset release -DWB_REAL=all
   tools\dev.cmd cmake --build build\release --target Whiteboard
   ```

   CMake prints a few warnings about Qt modules. They can be ignored.

3. Start it:

   ```powershell
   tools\dev.cmd build\release\bin\Whiteboard.exe
   ```

After changing code, repeat the build command in step 2 and then step 3. Close the app before building, or the program file cannot be replaced.

- Start the program through `tools\dev.cmd`. With a double-click it does not find the Qt libraries.
- Leave `-DWB_REAL=all` in. Without it, the app is built from stand-ins that save nothing.
- The app uses your real settings and the boards in `Documents\Whiteboards`, the same as an installed copy.

## Building the installer

Do step 1 above first. Step 2 is not needed, because the script makes its own release build in `build\P11\release`.

```powershell
powershell -ExecutionPolicy Bypass -File packaging\package.ps1
```

This replaces the results of the last run in `dist`:

| Result | What it is |
|---|---|
| `dist\Whiteboard-Setup.exe` | the setup file, the only one to pass on |
| `dist\app\` | the finished program with everything it needs; `Whiteboard.exe` in it starts with a double-click |
| `dist\app-files.txt` | list of the files and their sizes |

Add `-Clean` to build from the beginning, or `-Jobs 8` to use more processor threads (the default is 3).

The setup file installs for one user or, with the portable option, into any folder without touching the rest of the computer. To update an installed copy, close Whiteboard and run the newer setup file. Boards and settings stay. The setup file is not signed, so Windows may show a warning on other computers.

For a new version, change `WB_APP_VERSION` in `cmake/Branding.cmake` before building. The app's name, file extension and icon are set there too.

## Tests

```powershell
tools\dev.cmd cmake --build build\release
tools\dev.cmd ctest --test-dir build\release -j 4 --output-on-failure
```

The first command also builds the test programs. Tests named `speed` only mean something when nothing else runs. Do not move the mouse or pen during `input_test_windows_pen`.

To test the setup file: `powershell -ExecutionPolicy Bypass -File tests\installer\run.ps1`. It installs and removes a real copy, and does nothing if Whiteboard is already installed for you.

## More

- Boards are single `.wboard` files in `Documents\Whiteboards` (can be changed in the settings), saved after every action.
- `THIRD_PARTY.md` lists the parts from others and their licences.
- `phases/README.md` describes how the project is divided, `phases/CONTRACTS.md` how the parts work together.
