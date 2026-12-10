---
name: formally-verify-docx-package
description: Formally check the Ink & Pixels DOCX package invariant with bounded exhaustive generated inputs. Use whenever changing src/documentio.cpp, src/ziputils.cpp, DOCX conversion, numbering, tables, links, images, or package relationships.
---

# Formally verify the DOCX package invariant

## Property and harm

Every DOCX written by Ink & Pixels must be a structurally valid OOXML package. All XML must parse, package parts must have content types, relationship IDs must be unique, internal relationship targets must exist inside the package, document references must resolve to relationship IDs, and every list paragraph must resolve through a defined numbering level.

A break harms users in a direct way. Word, LibreOffice, or another editor can refuse the file, drop media, lose hyperlinks, or corrupt lists even when Ink & Pixels reports that saving succeeded.

## Why this checker

No practical proof assistant or SMT-backed verifier runs directly against this Qt/C++ XML-writing code. The lightest verifier that fits is bounded exhaustive generated-input verification against the real binary. The checker enumerates the full Cartesian product inside two stated input layers rather than sampling handpicked cases.

This is not a hand model of the writer. It generates real HTML input, runs `./build/inknpixels convert` through the production CLI and production `DocumentIO::writeDocx` path, and checks the real output package.

## Bounds

The generated corpus exhaustively covers these bounded domains.

- Block layer: 640 combinations from 4 paragraph styles, 4 alignments, 5 list states, 2 page-break states, 2 indentation states, and 2 paragraph-spacing states.
- Character layer: 2592 combinations from independent bold, italic, underline, strike, vertical-alignment, color, highlight, size, and font-family axes.
- Structure layer: representative nested lists, hyperlinks with escaped query text, sized images, and a table with a spanned cell.
- Text layer: ampersands, angle brackets, quotes, ASCII, digits, and non-ASCII letters are included in every generated payload.

The current proof exercised 3232 generated paragraphs or list items and 768 list paragraphs. The checker requires coverage markers for page breaks, tables, hyperlinks, images, superscript, subscript, indentation, spacing, lists, and escaped text. If the input generator stops reaching a writer path, the check fails instead of silently losing coverage.

## Exclusions

This check does not prove semantic layout equality with Microsoft Word. It does not cover comments, tracked changes, footnotes, fields, OLE objects, shapes, charts, custom XML, or playable embedded video. It does not prove every possible input string, every image size, every table-merge arrangement, or every integer range. It proves the stated structural invariant for every input in the bounded corpus.

## Coverage record

Covered production code.

- `src/documentio.cpp`: `DocumentIO::writeDocx`, `paragraphXml`, `tableXml`, `imageRun`, `textRun`, `runProperties`, `numberingXml`, `stylesXml`, `writeBytesAtomically`, and the HTML input path in `DocumentIO::readDocument`.
- `src/ziputils.cpp`: `ZipUtils::writeArchive`.
- `src/cli.cpp`: the production `convert` command path.

Last confirmed sync commit: `3de1dfa` (`Build the Ink & Pixels document editor`). If any covered file changes after that commit, rerun this checker and review whether the corpus or invariants need to change. Move the sync commit forward only after confirming that the verification still describes the code at the newer commit.

## Run

From the repository root.

```sh
bin/build
.devin/skills/formally-verify-docx-package/check_docx_package.py
```

A passing run prints JSON with `ok: true`, the evidence directory, the exhaustive bounds, and the coverage assertions. It also writes `report.json`, the generated HTML, the generated DOCX, and CLI stdout/stderr under `build/formal-verification/<timestamp>/`.

The check is cheap enough to run on every DOCX-related change. It normally completes in seconds after the binary is built.

## Negative control

The checker has been proved able to fail on the real guarded code. On 2026-12-10 the ampersand-escaping line in `xmlEscape` in `src/documentio.cpp` was removed temporarily, the production binary was rebuilt, and this command was run.

```sh
.devin/skills/formally-verify-docx-package/check_docx_package.py --expect-fail
```

The checker caught the break with this finding.

```text
expected failure observed: word/document.xml is not well-formed XML: not well-formed (invalid token): line 1, column 1320
```

The scratch mutation was then reverted, the binary was rebuilt, and the normal checker passed. Do not treat the checker as useful unless a deliberately broken writer still fails.

## Reading failures

Read failures in this order.

1. `convert.stderr` or `convert.stdout` means the production CLI did not convert the generated input.
2. `word/document.xml is not well-formed XML` means text or attribute escaping is broken before package-level checks matter.
3. A missing part or content type means `DocumentIO::writeDocx` no longer emits a complete OOXML package.
4. A missing relationship target or unknown relationship ID means the writer created a dangling reference. Check `imageRun` and hyperlink relationship allocation first.
5. A numbering failure means `paragraphXml` and `numberingXml` disagree about `numId`, `ilvl`, or abstract numbering definitions.
6. A coverage failure means the generator no longer reaches a required writer path. Fix the generator or importer path before treating package success as meaningful.

A failure is a product finding until proven otherwise. Do not weaken the invariant to make it pass. If the intended DOCX design changes, update the generator, invariant, coverage record, and negative-control expectation in the same change.

## Helper

- `.devin/skills/formally-verify-docx-package/check_docx_package.py` is executable and is the canonical checker.
