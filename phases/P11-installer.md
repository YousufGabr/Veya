# P11: Installer and portable copy

**Runs:** in parallel. **Needs:** P00. **Owns:** `installer/`, `packaging/`, `tests/installer/`

## Purpose

Produce one setup file that needs no administrator rights and can either install the app or unpack a portable copy. It is built and tested with the stand-in app from P00. P12 runs it again with the finished one.

## Implementation

### 1. Collecting files
`packaging/package.ps1`:
1. Build the `release` preset into `build/P11`.
2. Run `windeployqt` with the QML folders. Leave out what the app does not use: translations, software OpenGL, unused styles and image formats, debug files.
3. Add `pdfium.dll`, the Visual C++ runtime files, `LICENSE` and all notices from `third_party/notices/`.
4. Write `dist/app/`, with a list of files and sizes, and stop if a debug file or an absolute path of this computer is found.

Make the script independent of which modules are real, so P12 can use it unchanged.

### 2. Setup file
`installer/whiteboard.iss`, built with Inno Setup 7.1.1 from `.tools/`, gives `dist/Whiteboard-Setup.exe`. App name, version and icon come from `cmake/Branding.cmake`.

- `PrivilegesRequired=lowest`, 64-bit, strong compression, a fixed app ID so updates replace the old version.
- The first page offers two choices:

| | Install for me | Portable |
|---|---|---|
| Place | the user's programs folder | any folder or USB drive |
| Start menu | yes | no |
| Desktop icon | optional | no |
| `.wboard` files open with the app | yes, for this user | no |
| Uninstaller | yes | no, delete the folder |
| Settings and boards | user's folders | `Data\` beside the program |
| Registry entries | only what the above needs | none |

- Portable writes `portable.ini` beside the program. This file is what switches the app to portable mode (P01).
- Updating: detect a running app and ask to close it. Never end it by force, because of unsaved work. Updating a portable folder keeps `Data\`.
- **Uninstalling never deletes boards.** It asks whether to remove settings; the default is no.
- Silent use: `/VERYSILENT`, and `/PORTABLE=1 /DIR=...` for the portable form, which the tests need.

### 3. Notes for users
A short text in `packaging/README-user.txt`: how to install, how to use the portable copy, where boards are. It mentions that the file is not digitally signed, so Windows may show a warning on other computers. Signing needs a paid certificate or an open-source signing programme, and is left to the user.

## Gate
- [ ] One command produces `dist/Whiteboard-Setup.exe` from a clean build.
- [ ] Installing, starting, updating and uninstalling work without administrator rights, and leave no files or registry entries except boards and, by choice, settings. Compare before and after.
- [ ] The portable copy starts from a folder with spaces and non-Latin letters in its name, works after being moved, and writes nothing outside its folder.
- [ ] Both start with Qt and Visual Studio removed from PATH.
- [ ] Uninstalling and updating leave test boards untouched.
- [ ] Setup file under 80 MB, installed size under 150 MB. If exceeded, report what takes the space.

The install test briefly installs the app for the current Windows user and removes it again. If a real installation of the app already exists, skip this test and report it instead of touching that installation.
