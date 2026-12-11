<div align="center">
  <img src="share/ixel.svg" alt="Ixel icon" width="112" height="112">
  <h1>Ixel</h1>
  <p><strong>A calm, native, Word-compatible document editor for Linux.</strong></p>
  <p>Write with the tools close at hand, then make them disappear when the sentence matters more than the interface.</p>
  <a href="media/launch/ixel-launch.mp4"><img src="media/screenshots/normal.png" alt="Watch the launch video" width="900"></a>
  <p><strong><a href="media/launch/ixel-launch.mp4">Watch the 20-second launch video</a></strong></p>
</div>

## Why Ixel

LibreOffice is powerful but visually dated, and Microsoft Word does not run natively on Linux. Ixel is a native Qt Quick word processor built around a simple idea: the page is the product, not the chrome around it.

- **Normal mode** keeps formatting, insertion, document statistics, and file actions one glance away.
- **Focused mode** removes the interface around the page with `Ctrl+Shift+F`.
- **Portable documents** use real DOCX OOXML read/write code rather than a LibreOffice wrapper.
- **Native performance** comes from C++ and Qt 6, with no Electron shell.

## A look at the two modes

| Normal mode | Focused mode |
| --- | --- |
| ![Ixel normal mode](media/screenshots/normal.png) | ![Ixel focused mode](media/screenshots/focused.png) |

## Editing features

- New, open, save, save-as, dirty-document prompts, printing, and PDF export
- Undo and redo
- Body text and heading styles
- Bold, italic, underline, strikethrough, superscript, and subscript
- Font family, font size, text color, and highlight color
- Left, center, right, and justified alignment
- Bulleted and numbered lists, including nested list indentation
- Indent increase and decrease
- Line-spacing and paragraph-spacing presets
- Uppercase and lowercase transformation
- Clear formatting
- Tables, including row and column insertion and deletion
- Hyperlink insertion and removal
- Find, replace, and replace-all
- CSV-driven mail merge with `{{field}}` template placeholders
- Semantic comments with anchored ranges plus footnote and endnote references
- Basic citation fields with bibliography source metadata
- Linear equation objects stored as OOXML math
- Basic tracked insertions and deletions with accept/reject controls and DOCX round-trip metadata
- Page breaks
- Date and date-time insertion
- Embedded images pasted or inserted into the document
- Embedded video objects in the editor, written into DOCX as movie package data with poster images and painted as static PDF placeholders
- Word, character, character-without-spaces, and paragraph counts
- Keyboard shortcut help
- RTL-aware layout, Omarchy theme colors, and English/Danish translation catalogs

## Document formats

| Format | Read | Write | Notes |
| --- | --- | --- | --- |
| `.docx` | Yes | Yes | Direct OOXML package implementation |
| `.pdf` | No | Yes | Export through Qt PDF output |
| `.html` | Yes | Yes | Standalone HTML output embeds raster images |
| `.md` | Yes | Yes | Markdown text conversion |
| `.txt` | Yes | Yes | Plain text |
| `.doc` | Yes | No | Native plain-text extraction fallback; formatted conversion can use optional headless LibreOffice |
| `.rtf`, `.odt` | Yes | No | Read through optional headless LibreOffice conversion |

The DOCX writer covers formatted runs, headings, alignment, indentation, spacing, page breaks, nested numbering, tables, hyperlinks, images, comments, footnotes, endnotes, basic citations, linear equations, tracked insertions/deletions, embedded-movie package data, core metadata, package relationships, and content types. The formal checker proves a bounded structural package invariant; it does not claim pixel-perfect Microsoft Word layout compatibility.

## Build and run

Ixel is a CMake/Qt 6 application. On Arch Linux and Omarchy, install the build dependencies:

```sh
sudo pacman -S --needed cmake qt6-base qt6-declarative qt6-multimedia qt6-svg zlib
```

Build and test:

```sh
bin/build
bin/test
```

Run from the build directory:

```sh
./build/ixel
./build/ixel path/to/document.docx
```

Install into the user-local launcher and `PATH`:

```sh
cmake --install build --prefix ~/.local
```

The install places the executable, desktop entry, icon, and license under `~/.local`.

## Command line

The same binary includes display-free document commands:

```sh
ixel check document.docx --json
ixel convert input.md output.docx --json
ixel export document.docx output.pdf --json
ixel merge template.docx data.csv merged-output --format docx --json
ixel --version
```

`check` reports basic document statistics, `convert` writes another document format, `export` writes PDF output, and `merge` writes one output document per CSV row. The GUI exposes the same mail-merge flow through **Insert → Mail merge…**. Template fields use double braces, such as `{{name}}`.

## Focused mode

Press `Ctrl+Shift+F` to enter or leave focused mode. The toolbar and menus recede, the page narrows, and the current line receives a subtle writing guide. The shortcut was chosen to avoid conflicts with the default Omarchy bindings.

## Verification

Run the unit suite:

```sh
bin/test
```

Run the end-to-end application proof:

```sh
.devin/skills/verify-ixel/verify.sh
```

That proof builds the real binary, exercises the CLI, creates and inspects a real DOCX package, exports a PDF, checks LibreOffice interoperability, captures normal and focused-mode screenshots, and keeps the artifacts under `build/verification-evidence/`.

Run the bounded exhaustive DOCX package checker:

```sh
.devin/skills/formally-verify-docx-package/check_docx_package.py
```

The checker generates thousands of formatting combinations, writes real DOCX files through the production conversion path, parses the package, checks XML well-formedness, relationships, content types, media references, hyperlinks, numbering definitions, and required coverage markers. Its bounds and exclusions are documented in `.devin/skills/formally-verify-docx-package/SKILL.md`.

## Headless clips and screenshots

The editor can be captured without driving a live desktop. Screenshots work through Omarchy's harness:

```sh
omarchy agent look app --after 1 --size 1100x760 --out /tmp/ixel.png -- ./build/ixel
```

MP4 recording uses the built-in offscreen frame recorder and local `ffmpeg`:

```sh
QT_QPA_PLATFORM=offscreen QT_QUICK_BACKEND=software \
OMARCHY_LOOK_SIZE=1920x1080 OMARCHY_LOOK_KEYS="Ctrl+Shift+F" \
IXEL_RECORD_MP4=/tmp/ixel.mp4 IXEL_RECORD_MS=5000 IXEL_RECORD_FPS=30 \
./build/ixel path/to/document.docx
```

## Honest limitations

Ixel implements a practical Word-core editing surface, not every Microsoft Word feature.

- x86_64 is compile- and unit-test-validated in GitHub Actions; local GUI/runtime validation was performed on ARM64.
- Legacy `.doc` support is plain-text extraction when LibreOffice is unavailable. Formatted binary `.doc` conversion still depends on headless LibreOffice, and `.doc` writing is unsupported.
- Embedded videos are static editor previews. DOCX output contains real movie package data and a poster image, but playback depends on the receiving application; exported PDFs remain static.
- Comments, footnotes, endnotes, citations, equations, and tracked changes are basic implementations rather than Word's full review and reference systems. Tracked changes cover inline insertions and deletions, not paragraph-mark revisions, formatting changes, or moves; replace-all is applied directly rather than as tracked revisions, and undo of tracked editing remains coarser than Word's. Because OOXML revision IDs are document-unique, replacement halves and revisions split around hyperlinks or objects can round-trip as independent review items. Equations are linear text objects rather than a full mathematical structure editor; citations use simple source metadata; comments do not yet support threaded replies or resolution.
- Macros, exact Word layout fidelity, and many advanced Word features remain absent or limited.
- The DOCX checker proves bounded structural package integrity and represented semantic round trips, not pixel-perfect Microsoft Word compatibility.
- Complex documents may round-trip with simplified formatting.

## Project layout

```text
src/       Qt Quick interface, document model, OOXML I/O, ZIP support, CLI, media objects
tests/     QtTest suite
share/     Desktop entry and application icon
bin/       Build and test entry points
media/     Launch video, headless clips, screenshots, and music attribution
.devin/    Project-local verification playbooks and checkers
```

## License and credits

Application code is available under the [MIT license](LICENSE). Starter files from the Omarchy app templates retain their original copyright notice in `LICENSE`.

Launch-video music: **“Maybe By Next Fall” by Matthew C. Wright** (www.matthewcwright.com), licensed under [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/). See `media/launch/MUSIC-CREDITS.txt`.
