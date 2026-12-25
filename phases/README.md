# Phases for parallel agents

`implementation-plan.md` stays the overall specification. This folder splits it into phases that separate agents can build at the same time. Each phase file is self-contained: an agent needs only `CONTRACTS.md` and its own phase file.

## 1. Order

```
 P00 Foundation                      one agent, first
      |
      v
 P01 ... P11                         all independent, run in parallel
      |
      v
 P12 Integration and final check     one agent, last
```

P00 and P12 cannot be parallel. Eleven agents can only work apart if somebody first fixes the interfaces between them, and somebody finally joins the results. P00 is kept as small as possible for that reason.

## 2. Phases

| Phase | Builds | Needs | Owns |
|---|---|---|---|
| [P00](P00-foundation.md) | Toolchain, shared interfaces, object model, stand-in modules | nothing | root files, `cmake/`, `tools/`, `third_party/`, `src/contracts/`, `src/core/`, `src/fakes/`, `src/app/`, `tests/contracts/`, `tests/core/` |
| [P01](P01-storage.md) | Autosave, board files, library, settings, presets | P00 | `src/storage/`, `tests/storage/` |
| [P02](P02-ink.md) | Ink feel, textures, partial erasing geometry | P00 | `src/ink/`, `tests/ink/` |
| [P03](P03-recognition.md) | Shape detection, scribble to erase | P00 | `src/recognize/`, `tests/recognize/` |
| [P04](P04-canvas.md) | GPU canvas, zoom and pan | P00 | `src/render/`, `tests/render/` |
| [P05](P05-input-and-tablet.md) | Mouse and tablet routing, drawing tool | P00 | `src/input/`, `tests/input/` |
| [P06](P06-selection-and-editing.md) | Selection, move, resize, rotate, erasers, clipboard | P00 | `src/edit/`, `tests/edit/` |
| [P07](P07-interface.md) | Home, toolbar, pens, colors, settings screens | P00 | `src/ui/`, `qml/`, `assets/icons/`, `tests/ui/` |
| [P08](P08-text-and-notes.md) | Text boxes and sticky notes | P00 | `src/text/`, `qml-modules/text/`, `tests/text/` |
| [P09](P09-images-emoji-pdf.md) | Images, emojis, PDF import | P00 | `src/content/`, `qml-modules/content/`, `assets/emoji/`, `tests/content/` |
| [P10](P10-export.md) | PNG, JPG, SVG, PDF export | P00 | `src/export/`, `tests/export/` |
| [P11](P11-installer.md) | Setup file, portable copy | P00 | `installer/`, `packaging/`, `tests/installer/` |
| [P12](P12-integration.md) | Joining, performance, final check | P01 to P11 | everything |

The app works offline only. Online groups (Part B of `whiteboard-app-plan.md`) are not built.

## 4. Rules for every agent

1. Read `CONTRACTS.md`, the headers in `src/contracts/` and your phase file completely before writing code.
2. **Create and edit files only in the folders your phase owns,** plus your own files in `phases/status/`, `phases/requests/` and `third_party/notices/`. Read anything you like.
3. Do not change `src/contracts/`. If an interface is wrong or incomplete, work around it inside your module and describe the needed change in `phases/requests/<phase>.md`. P12 resolves it.
4. Build only your own module as real, with every other module as its stand-in: `sh tools/build.sh <phase> <module>` (see `CONTRACTS.md`, section 6). Unfinished code from another agent can then never break your build.
5. Use your own build folder, `build/<phase>`, and at most 3 parallel compile jobs. Eleven agents share 24 processor threads.
6. Tests that need keyboard focus or a fully visible window run through `tools/with-screen.ps1`. It lets one agent at a time use the screen. Prefer tests without a window.
7. Tests use temporary folders. Never touch `Documents\Whiteboards` or real app settings.
8. **Never run git commands that change anything.** The user manages version control. Agents share one folder, so do not use worktrees either.
9. Never delete or rewrite files wholesale. There may be no commit to return to.
10. Do not download or install anything. P00 fetches everything.
11. Put licence texts for third-party code you use in `third_party/notices/<module>.txt`. Use only your own file name there.
12. Keep `phases/status/<phase>.md` current: done, remaining, test results, problems. An interrupted phase resumes from it.
13. Split tests so they run side by side, each within about a minute. Fix failing tests; never skip or loosen one without reporting it.
14. Finish only when your gate passes. Report anything missed plainly.

## 5. Launching

Say this to start everything for Part A:

> Run phase P00 from `phases/P00-foundation.md`. When its gate passes, launch P01 to P11 as parallel agents. Give each one this instruction: "Read `phases/README.md` section 4, `phases/CONTRACTS.md` and your phase file, then complete the phase until its gate passes." When all have passed, run P12.

**Usage:** each agent uses its own share of your plan's limit, so eleven at once can reach the 5-hour limit quickly. P01 to P11 have no order between them, so groups of three or four work just as well. A good first group is P02, P04, P05 and P01, because together they give you something to try with the pen.

**Commit points for you:** after P00, after P01 to P11, and after P12. Avoid switching branches while agents are running, because they all work in the same folder.
