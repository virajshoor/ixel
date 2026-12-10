---
name: verify-ixel
description: Verify the Ixel Qt desktop editor and CLI with real builds, screenshots, document files, and format evidence. Use before shipping changes that affect editing, file conversion, PDF export, shortcuts, or app startup.
---

# Verify Ixel

Ixel has two user surfaces. The primary surface is the native Qt Quick document editor. The secondary surface is the display-free CLI embedded in the same binary.

## Launch

Build once from the repository root.

```sh
bin/build
```

Run the GUI offscreen through Omarchy's harness.

```sh
omarchy agent look app --after 1 --size 1100x760 --out /tmp/ixel.png -- ./build/ixel
```

Open a document by passing its path as the first positional argument.

```sh
omarchy agent look app --after 1 --size 1100x760 --out /tmp/ixel.png -- ./build/ixel /path/to/file.docx
```

The harness sends application shortcuts with `--keys`. Example.

```sh
omarchy agent look app --keys "Ctrl+Shift+F" --after 1 --size 1100x760 --out /tmp/ixel-focused.png -- ./build/ixel
```

The harness closes the app after each screenshot. No persistent server or instance remains. CLI invocations are short-lived.

```sh
./build/ixel check input.docx --json
./build/ixel convert input.md output.docx --json
./build/ixel export input.docx output.pdf --json
```

Record a real headless MP4 clip when screenshots are not enough. This uses the same offscreen window and writes through the local `ffmpeg` executable.

```sh
QT_QPA_PLATFORM=offscreen QT_QUICK_BACKEND=software \
OMARCHY_LOOK_SIZE=1920x1080 OMARCHY_LOOK_KEYS="Ctrl+Shift+F" \
IXEL_RECORD_MP4=/tmp/ixel.mp4 IXEL_RECORD_MS=5000 IXEL_RECORD_FPS=30 \
./build/ixel /path/to/file.docx
```

`IXEL_RECORD_TYPE` can insert scripted text while recording; `IXEL_RECORD_TYPE_MS` sets the per-character interval and `IXEL_RECORD_TYPE_DELAY_MS` delays its start.

## Doctor

Run this first when a result looks wrong.

```sh
file ./build/ixel
ldd ./build/ixel
./build/ixel --version
bin/test
```

The binary architecture must match `uname -m`. `ldd` must not print `not found`. The unit test executable must pass under `QT_QPA_PLATFORM=offscreen`; `bin/test` arranges that through CTest.

## Drive

Use `.devin/skills/verify-ixel/verify.sh` for the proved end-to-end journey.

```sh
.devin/skills/verify-ixel/verify.sh
```

The helper performs the real user paths in order.

1. Builds the app and runs the unit suite.
2. Checks a Markdown document through the CLI and validates the JSON result.
3. Converts it to DOCX through the CLI.
4. Validates the ZIP package, XML well-formedness, required parts, relationship IDs, and internal relationship targets.
5. Exports a PDF and validates the PDF magic bytes and nontrivial size.
6. Opens the DOCX in LibreOffice headless with an isolated user profile and requires a PDF conversion.
7. Opens the DOCX in the real GUI offscreen and captures `normal.png`.
8. Sends the real `Ctrl+Shift+F` shortcut and captures `focused.png`, then requires the screenshots to differ.

The feature map in `features/` names additional user paths. For manual GUI driving, prefer object names already exposed in `src/Main.qml` such as `editor`, `boldButton`, `page`, `wordCount`, `statisticsDialog`, `tableDialog`, and `linkDialog`. The Omarchy key harness can activate application `Shortcut` items, but it does not type free text into the editor. Use the Qt unit test harness for keystroke-level editing behavior.

## Evidence

The helper writes a new timestamped directory under `build/verification-evidence/`. It prints the exact directory as `passed=<path>`. Important artifacts are these.

- `build.log` and `test.log` are the compile and test transcripts.
- `check.json`, `convert.json`, and `export.json` are CLI action results.
- `roundtrip.docx` is the real generated document.
- `unzip.log` is the ZIP integrity transcript.
- `exported.pdf` is the application PDF output.
- `lo-out/roundtrip.pdf` is the independent LibreOffice interop output.
- `normal.png` and `focused.png` are the before-and-after GUI evidence.
- `summary.txt` states what each artifact proves.

Proof standards. Exercise the real binary rather than a library-only substitute. Capture both the action and the resulting state. Validate side effects as files, not merely exit codes. Treat a screenshot identical to its baseline as failure for visual-mode changes. Do not use the user's live LibreOffice profile; the helper uses an isolated profile inside the evidence directory.

## Cleanup

The Omarchy harness exits the offscreen app itself. CLI commands exit by themselves. LibreOffice exits after conversion. No process cleanup is normally required. Evidence must remain in the timestamped directory. Scratch data lives inside that same evidence directory, so do not delete it when reporting a proof.

If a manual run leaves a process behind, identify only the exact process started for verification and terminate that PID. Never kill by the generic process name `ixel`, because the user may have the real editor open.

## Helpers

- `.devin/skills/verify-ixel/verify.sh` is executable and is the canonical end-to-end proof.
