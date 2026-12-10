# Open and save office documents

The app opens and saves DOCX, legacy DOC, ODT, RTF, HTML, Markdown, and plain text, using its own DOCX implementation and headless LibreOffice conversion only for legacy Office formats.

## Sub-features

- `docx-native`: read and write OOXML text, runs, styles, lists, tables, links, images, spacing, indentation, and page breaks.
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

- **Action:** run `.devin/skills/verify-inknpixels/verify.sh`. **Observe:** `convert.json` reports success, `roundtrip.docx` exists, and `unzip.log` ends with no errors.
- **Action:** inspect the helper evidence with `python3` or `unzip -l <evidence>/roundtrip.docx`. **Observe:** required OOXML parts are present and relationship targets resolve.
- **Action:** run `./build/inknpixels convert <input.docx> <output.odt> --json`. **Observe:** JSON success and a nonzero ODT file. This path requires the headless LibreOffice fallback.
- **Action:** open a generated DOCX with `omarchy agent look app --after 1 --size 1100x760 --out <evidence>/opened.png -- ./build/inknpixels <input.docx>`. **Observe:** the document content is visible in the screenshot.

## Gotchas

- Saving and opening are asynchronous in the GUI. Tests must wait for file existence or content rather than assuming immediate completion.
- Legacy conversion depends on LibreOffice. A missing converter is an environment failure, not DOCX writer failure.
- Embedded videos are document-session objects and export to DOCX as placeholders, not playable Office media.
