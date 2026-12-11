# Edit and format a document

The editor behaves like a modern word processor for text entry, character and paragraph formatting, tables, links, find and replace, statistics, and keyboard-driven editing.

## Sub-features

- `typing`: enter, select, cut, copy, paste, undo, and redo rich text.
- `character-format`: bold, italic, underline, strikethrough, superscript, subscript, font family, font size, color, and highlight.
- `paragraph-format`: headings, alignment, line spacing, paragraph spacing, indentation, bullets, numbered lists, nested lists, and page breaks.
- `structures`: insert and edit tables, hyperlinks, dates, symbols, comments, footnotes, endnotes, citations, equations, images, and videos.
- `find-replace`: find next or previous, match case, replace one, and replace all.
- `review`: tracked inline insertions/deletions with continuation coalescing, independent adjacent revisions, cursor placement, and accept/reject actions.
- `statistics`: live word and character counts plus a statistics dialog.

## How to get to it (user POV)

- Start the app and type on the page.
- Use the formatting toolbar.
- Open the `Insert` and `Format` menus in the header; comments, notes, citations, and equations use dedicated `Insert` dialogs.
- Use shortcuts shown in the F1 help sheet.
- Click the word count in the status bar.

## Driving it with omarchy-look-and-cli

Preconditions: the repository builds with `bin/build`, and `bin/test` passes.

- **Action:** run `bin/test`. **Observe:** `windowLoadsAndAnswersTheKeyboard`, `backendTracksDocumentEdits`, `backendAcceptsAndRejectsRepresentativeChanges`, `backendInsertsCitationsAndEquations`, `backendInsertsSemanticCommentsAndFootnotes`, `backendFormatsSelections`, and `backendWordCoreToolsWork` pass; these cover real QML loading, shortcuts, tracked typing/deletion/replacement behavior, accept/reject outcomes, annotation/citation/equation dialogs and object properties, formatting operations, tables, links, nested-list indentation, symbols, and find/replace state.
- **Action:** run `omarchy agent look app --after 1 --size 1100x760 --out <evidence>/editing.png -- ./build/ixel`. **Observe:** the screenshot shows the toolbar, page, placeholder text, and status bar without QML errors in the look log.
- **Action:** run `omarchy agent look app --keys "F1" --after 1 --size 1100x760 --out <evidence>/help.png -- ./build/ixel`. **Observe:** the help sheet is visible and lists the editing shortcuts.

## Gotchas

- `omarchy agent look app --keys` activates application `Shortcut` items; it does not type arbitrary text into `TextArea`.
- File dialogs are native dialogs and are outside the offscreen QML scene. Do not treat their absence in a screenshot as app failure.
- Statistics update through a short timer, so immediate assertions can race. Use `QTRY` style waits in Qt tests.
