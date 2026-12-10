# Focused mode and adaptive layout

Focused mode hides chrome and status UI so the page remains centered for writing, and the responsive layout keeps controls usable at narrow widths.

## Sub-features

- `toggle`: enter and leave focused mode with `Ctrl+Shift+F`.
- `visual-quiet`: hide the header, toolbar, video card, and status bar while keeping the page centered.
- `hint`: show a small escape hint in focused mode.
- `responsive`: wrap toolbar groups instead of clipping them at narrow widths.
- `no-global-conflict`: use a shortcut not assigned by Omarchy.

## How to get to it (user POV)

- Press `Ctrl+Shift+F` in the editor.
- Press `Ctrl+Shift+F` again or use the hint's shortcut to leave.
- Resize the window narrower than the full toolbar.

## Driving it with omarchy-look-and-cli

Preconditions: Omarchy's offscreen app harness is available.

- **Action:** run `omarchy agent look app --after 1 --size 1100x760 --out <evidence>/normal.png -- ./build/inknpixels`. **Observe:** normal chrome and toolbar are visible.
- **Action:** run `omarchy agent look app --keys "Ctrl+Shift+F" --after 1 --size 1100x760 --out <evidence>/focused.png -- ./build/inknpixels`. **Observe:** chrome is hidden, the page remains centered, and the focused-mode hint is visible.
- **Action:** compare the two files with `cmp -s`. **Observe:** they differ; identical screenshots mean the shortcut did not reach the application.
- **Action:** capture `--size 820x620`. **Observe:** toolbar groups wrap rather than overflowing horizontally.

## Gotchas

- `Ctrl+Shift+F` was checked against active Omarchy bindings when implemented. Recheck with `hyprland bindings` if the desktop configuration changes.
- A screenshot taken before the shortcut timer fires can look unchanged. Keep `--after 1` or longer.
