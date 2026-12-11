# Open and save office documents

The app opens and saves DOCX, legacy DOC, ODT, RTF, HTML, Markdown, and plain text, using its own DOCX implementation and headless LibreOffice conversion only for legacy Office formats.

## Sub-features

- `docx-native`: read and write OOXML text, runs, styles, lists, tables, links, images, spacing, indentation, page breaks, comments, footnotes, endnotes, basic citation fields/sources, linear equations, tracked insertions/deletions, and embedded-movie package data.
- `legacy-import`: convert DOC, ODT, and RTF to DOCX headlessly before loading.
- `legacy-export`: write DOC, ODT, and RTF through a DOCX intermediate and headless conversion.
- `plain-formats`: read and write TXT, Markdown, and HTML.
- `atomic-save`: write output through a temporary file that is committed only when complete.

## How to get to it (user POV)

- Open a document from the `Open` button, drag it onto the editor, or pass it as a positional argument.
- Save with `Ctrl+S` or the `Save` button.
- Save a copy with `Ctrl+Shift+S` and a document extension.
- Use the CLI `check` and `convert` commands without opening the GUI.

## Driving it with omarchy-look-and-cli

Preconditions: LibreOffice is installed for legacy formats, and the baseline verification helper has built the binary.

- **Action:** run `.devin/skills/verify-ixel/verify.sh`. **Observe:** `convert.json` reports success, `roundtrip.docx` exists, and `unzip.log` ends with no errors.
- **Action:** inspect the helper evidence with `python3` or `unzip -l <evidence>/roundtrip.docx`. **Observe:** required OOXML parts are present and relationship targets resolve.
- **Action:** run `.devin/skills/formally-verify-docx-package/check_docx_package.py`. **Observe:** JSON is `ok: true` and includes repeated citation field, bibliography custom XML, repeated equation, endnote, tracked-change, hyperlinked-revision nesting, relationship, Unicode, and escaping assertions.
- **Action:** run `QT_QPA_PLATFORM=offscreen ./build/ixel_tests docxWritesAndReadsCitationsAndEquations docxRoundTripsSemanticCommentsAndFootnotes docxWritesTrackedChangesAndPdfExports`. **Observe:** the tests pass, proving object properties, OOXML output, semantic round-trips, backend materialization, and PDF export for citations/equations, comments/notes, and tracked changes.
- **Action:** run `./build/ixel convert <input.docx> <output.odt> --json`. **Observe:** JSON success and a nonzero ODT file. This path requires the headless LibreOffice fallback.
- **Action:** open a generated DOCX with `omarchy agent look app --after 1 --size 1100x760 --out <evidence>/opened.png -- ./build/ixel <input.docx>`. **Observe:** the document content is visible in the screenshot.

## Gotchas

- Saving and opening are asynchronous in the GUI. Tests must wait for file existence or content rather than assuming immediate completion.
- Legacy conversion depends on LibreOffice. A missing converter is an environment failure, not DOCX writer failure.
- Embedded videos are document-session previews. DOCX output contains real movie package data and poster images, but playback depends on the receiving application; PDF output remains static.
- DOCX equations are linear `m:oMath` runs, not a full mathematical layout engine. DOCX citations use real `CITATION` fields and bibliography custom XML for basic author/title/year metadata; they are not a complete reference-manager implementation. Tracked changes cover inline insertions/deletions, not paragraph-mark revisions, formatting-only changes, or moves; replace-all is deliberately direct rather than tracked. OOXML revision IDs are document-unique, so replacement halves and revisions split around hyperlinks or objects can round-trip as independent review items.
