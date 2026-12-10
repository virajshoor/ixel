# Ink & Pixels verification map

This directory is the maintained source for verifying user-facing behavior in Ink & Pixels. Read this index before driving the app, then use the matching feature file as the recipe.

## Baseline preconditions

- Build from the repository root with `bin/build`.
- Use `./build/inknpixels`, never an installed copy, unless the task is explicitly install verification.
- Run GUI checks through `omarchy agent look app`; do not drive the user's live desktop.
- Put mutable inputs and outputs in a fresh timestamped evidence directory.
- Run LibreOffice only headless and only with `-env:UserInstallation=file://<isolated-evidence-path>`.
- Run `.devin/skills/verify-inknpixels/verify.sh` for the baseline end-to-end journey before feature-specific exploration.

## Driving conventions

- Prefer the real CLI or the real GUI over direct C++ object manipulation.
- Use application shortcuts through `omarchy agent look app --keys` when proving keyboard behavior.
- Use `bin/test` for keystroke-level editor behavior because the screenshot harness does not type free text.
- Validate document mutations by opening or parsing the output file after the GUI or CLI action.
- Never weaken a journey because a precondition is missing. Record the missing precondition in the feature's `Gotchas`.

## Proof and skip reporting

- Capture the command or shortcut and the resulting visible or file state.
- GUI proof includes a screenshot and, when applicable, a baseline screenshot that differs in the expected way.
- CLI proof includes stdout or JSON, stderr, and exit status.
- Document proof includes a second reader. Use ZIP/XML validation for DOCX, PDF magic plus nonzero structure for PDF, or headless LibreOffice conversion for interop.
- Report an unreachable path with the attempted command and unmet precondition. Do not report a skipped entry point as verified through another path.

## Feature entry contract

Each feature file starts with an H1 title and one paragraph describing the user-visible behavior. It then uses exactly four H2 sections in this order.

1. `Sub-features` lists short IDs with one line for each behavior.
2. `How to get to it (user POV)` lists every user entry point.
3. `Driving it with omarchy-look-and-cli` starts with `Preconditions:` and uses labeled bullets that pair each user action with an exact command and observable result.
4. `Gotchas` lists traps that can waste or invalidate a verification run.

## Features

- [Edit and format a document](./edit-format.md) covers typing, styles, lists, tables, links, find and replace, statistics, and keyboard shortcuts.
- [Open and save office documents](./open-save.md) covers DOCX, legacy DOC, ODT, RTF, HTML, Markdown, text, images, and conversion behavior.
- [Insert and preview media](./media.md) covers pasted or inserted images and embedded video previews.
- [Export print and validate output](./export-print.md) covers PDF export, printing entry points, DOCX package integrity, and LibreOffice interoperability.
- [Focused mode and adaptive layout](./focused-mode.md) covers the proprietary focused mode, responsive toolbar behavior, and visual evidence.
