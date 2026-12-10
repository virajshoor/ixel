# Insert and preview media

Users can paste, drop, or insert images and videos; images become document resources, and videos appear as embedded objects with an in-app preview player.

## Sub-features

- `image-insert`: insert PNG, JPEG, WebP, GIF, BMP, and SVG images.
- `image-persistence`: store inserted images inside HTML and DOCX output.
- `video-insert`: insert MP4, MOV, MKV, WebM, AVI, and M4V videos as document objects.
- `video-preview`: show a floating preview card and toggle play or pause by tapping it.
- `clipboard-drop`: paste or drop media files directly onto the page.

## How to get to it (user POV)

- Use `Insert → Image…` or `Insert → Video…`.
- Paste image data or media file URLs.
- Drag image, video, or document files onto the editor.
- Click an embedded video object, then use the preview card.

## Driving it with omarchy-look-and-cli

Preconditions: the app builds and the unit suite passes.

- **Action:** run `bin/test`. **Observe:** `backendSavesOpensMediaAndExportsPdf` passes, proving image insertion, video object insertion, save/open, and PDF export behavior.
- **Action:** create an image-backed document through the CLI or test fixture, then open it with `omarchy agent look app --after 1 --size 1100x760 --out <evidence>/media.png -- ./build/inknpixels <document.docx>`. **Observe:** the image appears on the page in the screenshot.
- **Action:** inspect the DOCX in the evidence directory. **Observe:** image bytes exist under `word/media/` and the drawing relationship resolves.

## Gotchas

- The screenshot harness cannot operate native file pickers or synthesize clipboard file promises.
- Video playback needs Qt Multimedia and FFmpeg codecs. Static insertion and PDF rendering do not prove codec playback.
- DOCX export writes a text placeholder for video; do not claim playable embedded video in Word output.
