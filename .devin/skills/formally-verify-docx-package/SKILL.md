---
name: formally-verify-docx-package
description: Formally check the Ixel DOCX package invariant with bounded exhaustive generated inputs and semantic endnote/citation/equation/tracked-change round trips. Use whenever changing src/documentio.cpp, src/revisiondata.cpp, src/ziputils.cpp, DOCX conversion, numbering, tables, links, images, annotations, citations, equations, tracked changes, custom XML, or package relationships.
---

# Formally verify the DOCX package invariant

## Property and harm

Every DOCX written by Ixel must be a structurally valid OOXML package. All XML must parse, package parts must have content types, relationship IDs must be unique, internal relationship targets must exist inside the package, document references must resolve to relationship IDs, and every list paragraph must resolve through a defined numbering level.

A break harms users in a direct way. Word, LibreOffice, or another editor can refuse the file, drop media, lose hyperlinks, or corrupt lists even when Ixel reports that saving succeeded.

## Why this checker

No practical proof assistant or SMT-backed verifier runs directly against this Qt/C++ XML-writing code. The lightest verifier that fits is bounded generated-input verification against the real binary. The checker enumerates the full Cartesian product inside two stated input layers rather than sampling handpicked cases, then adds one independently constructed semantic DOCX input layer for endnotes, citations, equations, and tracked insertions/deletions.

This is not a hand model of the writer. It generates real HTML input and a real semantic OOXML input package, runs `./build/ixel convert` through the production CLI and production `DocumentIO` read/write paths, and checks the real output packages.

## Bounds

The generated corpus exhaustively covers these bounded domains.

- Block layer: 640 combinations from 4 paragraph styles, 4 alignments, 5 list states, 2 page-break states, 2 indentation states, and 2 paragraph-spacing states.
- Character layer: 2592 combinations from independent bold, italic, underline, strike, vertical-alignment, color, highlight, size, and font-family axes.
- Structure layer: representative nested lists, hyperlinks with escaped query text, sized images, and a table with a spanned cell.
- Text layer: ampersands, angle brackets, quotes, ASCII, digits, and non-ASCII letters are included in every generated payload.
- Semantic layer: one independently constructed DOCX containing an endnote reference and endnotes part, two adjacent citation SDTs with repeated `CITATION` fields for the same source, bibliography custom XML, escaped Unicode author/title text, two adjacent `m:oMath` linear equations, one `w:ins`/`w:del` revision pair with escaped text and metadata, and a schema-ordered hyperlink containing a tracked insertion are read and written through the production CLI.

The current proof exercised 3232 generated paragraphs or list items, 768 list paragraphs, and one semantic endnote/citation/equation/tracked-change round trip. The checker requires coverage markers for page breaks, tables, hyperlinks, images, superscript, subscript, indentation, spacing, lists, escaped text, endnote references/parts/relationships, repeated adjacent equations, repeated adjacent citation fields, bibliography sources, custom XML relationships, semantic Unicode escaping, tracked insertions, tracked deletions, hyperlinked revision nesting, revision metadata, and revision-tracking settings. If the input generator stops reaching a writer path, the check fails instead of silently losing coverage.

## Exclusions

This check does not prove semantic layout equality with Microsoft Word. It does not cover comments, footnotes, tracked-change cases beyond the represented insertion/deletion pair and hyperlinked insertion (such as paragraph-mark revisions, format-only changes, moves, or overlapping/nested revisions), fields other than the represented `CITATION` form, OLE objects, shapes, charts, custom XML vocabularies other than the represented bibliography source list, or playable embedded video. It does not prove every possible input string, every image size, every table-merge arrangement, every mathematical layout form, or every integer range. It proves the stated structural invariant for every input in the bounded corpus and for the represented semantic input.

## Coverage record

Covered production code.

- `src/documentio.cpp`: `DocumentIO::writeDocx`, `paragraphXml` including grouped revision-run emission and hyperlink/revision ordering, `tableXml`, `imageRun`, `textRun`, `runProperties`, `numberingXml`, `stylesXml`, `endnotesXml`, `endnoteReferenceXml`, `equationMath`, `citationSdt`, `sourcesXml`, `readAnnotations`, `bibliographySources`, `readCitation`, `revisionWrapper`, the recursive revision/hyperlink read path in `readParagraph`, `writeBytesAtomically`, and the HTML/DOCX input paths in `DocumentIO::readDocument`.
- `src/annotationdata.cpp`: annotation marker encode/decode and `MediaFormat::restoreAnnotationObjects`.
- `src/revisiondata.cpp`: `RevisionFormat::restoreRevisionRanges` and revision marker encode/decode.
- `src/ziputils.cpp`: `ZipUtils::writeArchive`.
- `src/cli.cpp`: the production `convert` command path.

Last confirmed sync commit: `1ea06f0` (`Harden repeated citation and equation round trips`). If any covered file changes after that commit, rerun this checker and review whether the corpus or invariants need to change. Move the sync commit forward only after confirming that the verification still describes the code at the newer commit.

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

The semantic layer has also been proved able to fail. On 2026-12-11 the `<w:citation/>` marker emission in `citationSdt` was removed temporarily, the production binary was rebuilt, and the command above was run. The checker caught the break with this finding.

```text
expected failure observed: corpus did not exercise required writer paths: ['citation_fields']
```

That scratch mutation was reverted exactly, the binary was rebuilt, and the normal checker passed again with one semantic endnote/citation/equation round trip.

The tracked-change layer has also been proved able to fail. On 2026-12-11 the revision type extraction in `revisionWrapper` was replaced with a constant zero temporarily, the production binary was rebuilt, and the command above was run. The checker caught the break with this finding.

```text
expected failure observed: corpus did not exercise required writer paths: ['revision_metadata', 'tracked_deletions', 'tracked_insertions']
```

That scratch mutation was reverted exactly, the binary was rebuilt, and the normal checker passed again with tracked insertion, tracked deletion, and revision metadata coverage.

The endnote layer has also been proved able to fail. On 2026-12-11 writing `word/endnotes.xml` was suppressed temporarily while the document relationship remained, the production binary was rebuilt, and the command above was run. The checker caught the break with this finding.

```text
expected failure observed: relationship rId7 target missing: endnotes.xml
```

That scratch mutation was reverted exactly, the binary was rebuilt, and the normal checker passed again with endnote reference, endnote part, and endnote relationship coverage.

The repeated-object layer has also been proved able to fail. On 2026-12-11 the repeated-object count in `paragraphXml` was forced to one temporarily, the production binary was rebuilt, and the command above was run. The checker caught the break with this finding.

```text
expected failure observed: corpus did not exercise required writer paths: ['citation_fields', 'equations']
```

That scratch mutation was reverted exactly, the binary was rebuilt, and the normal checker passed again with two adjacent citation fields, one shared bibliography source, and two adjacent equations.

The revisioned-hyperlink layer has also been proved able to fail. On 2026-12-11 the writer nesting in `paragraphXml` was inverted temporarily so the revision wrapper enclosed the hyperlink, the production binary was rebuilt, and the command above was run. The checker caught the break with this finding.

```text
expected failure observed: corpus did not exercise required writer paths: ['revision_hyperlink_nesting']
```

That scratch mutation was reverted exactly, the binary was rebuilt, and the normal checker passed again with the hyperlink outside the tracked insertion, the external hyperlink relationship intact, and unique revision metadata.

## Reading failures

Read failures in this order.

1. `convert.stderr` or `convert.stdout` means the production CLI did not convert the generated input.
2. `word/document.xml is not well-formed XML` means text or attribute escaping is broken before package-level checks matter.
3. A missing part or content type means `DocumentIO::writeDocx` no longer emits a complete OOXML package.
4. A missing relationship target or unknown relationship ID means the writer created a dangling reference. Check `imageRun` and hyperlink relationship allocation first.
5. A numbering failure means `paragraphXml` and `numberingXml` disagree about `numId`, `ilvl`, or abstract numbering definitions.
6. `semantic-convert.stderr` or a semantic coverage failure means the endnote/citation/equation/tracked-change read-write round trip regressed. Check `readAnnotations`, `endnotesXml`, `endnoteReferenceXml`, `bibliographySources`, `readCitation`, `MediaFormat::restoreAnnotationObjects`, `equationMath`, `citationSdt`, grouped revision emission and hyperlink ordering in `paragraphXml`, `revisionWrapper`, `RevisionFormat::restoreRevisionRanges`, the custom XML relationship parts, and the recursive revision/hyperlink branch in `readParagraph`.
7. A coverage failure means the generator no longer reaches a required writer path. Fix the generator or importer path before treating package success as meaningful.

A failure is a product finding until proven otherwise. Do not weaken the invariant to make it pass. If the intended DOCX design changes, update the generator, invariant, coverage record, and negative-control expectation in the same change.

## Helper

- `.devin/skills/formally-verify-docx-package/check_docx_package.py` is executable and is the canonical checker.
