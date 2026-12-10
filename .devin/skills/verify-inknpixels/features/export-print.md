# Export print and validate output

Users can export static PDFs, print through the native print dialog, and produce DOCX files that independent office software can open.

## Sub-features

- `pdf-export`: export paginated A4 PDF output.
- `print`: open the native print dialog with `Ctrl+P` or the Format menu.
- `docx-package`: produce valid ZIP and XML parts with resolvable relationships.
- `interop`: convert generated DOCX through headless LibreOffice.
- `cli`: run check, convert, export, version, and help without a display.

## How to get to it (user POV)

- Click `PDF` or press `Ctrl+Shift+P` to export a PDF.
- Choose `Format → Print…` or press `Ctrl+P` to print.
- Use `./build/inknpixels export input.docx output.pdf --json` from a terminal.

## Driving it with omarchy-look-and-cli

Preconditions: the baseline helper has generated a DOCX in its evidence directory.

- **Action:** run `.devin/skills/verify-inknpixels/verify.sh`. **Observe:** `exported.pdf` starts with `%PDF-`, has nontrivial size, and `lo-out/roundtrip.pdf` exists.
- **Action:** run `./build/inknpixels --version`. **Observe:** the output is `inknpixels 0.1.0` and exit status is zero.
- **Action:** run `./build/inknpixels check <document> --json`. **Observe:** JSON includes `ok`, `words`, `characters`, and `images`.
- **Action:** in Qt tests, inspect `backendSavesOpensMediaAndExportsPdf`. **Observe:** it waits for asynchronous PDF output and requires a real file.

## Gotchas

- Do not automate the native print dialog on the user's live desktop. Prove the backend wiring in unit tests or code review and use PDF export for file evidence.
- PDF export is static. Videos become drawn placeholders, not playable PDF media.
- Headless LibreOffice must use an isolated `UserInstallation` path.
