#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../../.." && pwd)"
cd "$ROOT"

EVIDENCE_BASE="${INKPIXELS_EVIDENCE:-$ROOT/build/verification-evidence}"
RUN="$EVIDENCE_BASE/$(date +%Y%m%d-%H%M%S)-$$"
mkdir -p "$RUN"

echo "evidence=$RUN"
echo "step=build"
bin/build >"$RUN/build.log" 2>&1
bin/test >"$RUN/test.log" 2>&1

ARCH="$(uname -m)"
MACHINE="$(file -b "$ROOT/build/inknpixels")"
case "$ARCH" in
  aarch64) [[ "$MACHINE" == *"aarch64"* || "$MACHINE" == *"ARM aarch64"* ]] || { echo "wrong binary architecture: $MACHINE" >&2; exit 1; } ;;
  x86_64) [[ "$MACHINE" == *"x86-64"* ]] || { echo "wrong binary architecture: $MACHINE" >&2; exit 1; } ;;
esac
if ldd "$ROOT/build/inknpixels" 2>&1 | grep -q 'not found'; then
  ldd "$ROOT/build/inknpixels" >"$RUN/ldd.log" 2>&1
  echo "missing shared library" >&2
  exit 1
fi
ldd "$ROOT/build/inknpixels" >"$RUN/ldd.log" 2>&1

cat >"$RUN/source.md" <<'MD'
# Verification brief

Ink **and** pixels keep this document portable.

- first item
- second item
MD

echo "step=cli-check"
"$ROOT/build/inknpixels" check "$RUN/source.md" --json >"$RUN/check.json" 2>"$RUN/check.stderr"
python3 - "$RUN/check.json" <<'PY'
import json, sys
with open(sys.argv[1], encoding='utf-8') as handle:
    result = json.load(handle)
assert result['ok'] is True, result
assert result['words'] == 13, result
assert result['characters'] > 20, result
PY

echo "step=docx-convert"
"$ROOT/build/inknpixels" convert "$RUN/source.md" "$RUN/roundtrip.docx" --json >"$RUN/convert.json" 2>"$RUN/convert.stderr"
unzip -t "$RUN/roundtrip.docx" >"$RUN/unzip.log"
python3 - "$RUN/roundtrip.docx" <<'PY'
import posixpath
import sys
import xml.etree.ElementTree as ET
import zipfile

path = sys.argv[1]
required = {
    '[Content_Types].xml',
    '_rels/.rels',
    'docProps/app.xml',
    'docProps/core.xml',
    'word/_rels/document.xml.rels',
    'word/document.xml',
    'word/styles.xml',
}
with zipfile.ZipFile(path) as archive:
    names = set(archive.namelist())
    missing = required - names
    assert not missing, missing
    for name in names:
        if name.endswith(('.xml', '.rels')):
            ET.fromstring(archive.read(name))
    root = ET.fromstring(archive.read('word/_rels/document.xml.rels'))
    ids = set()
    for rel in root:
        rid = rel.attrib['Id']
        assert rid not in ids, rid
        ids.add(rid)
        target = rel.attrib['Target']
        if rel.attrib.get('TargetMode') == 'External':
            continue
        resolved = posixpath.normpath(posixpath.join('word', target))
        assert resolved in names, (rid, target, resolved)
    document = archive.read('word/document.xml').decode('utf-8')
    assert 'Verification brief' in document
    assert 'first item' in document
PY

echo "step=pdf-export"
"$ROOT/build/inknpixels" export "$RUN/roundtrip.docx" "$RUN/exported.pdf" --json >"$RUN/export.json" 2>"$RUN/export.stderr"
python3 - "$RUN/exported.pdf" <<'PY'
import sys
with open(sys.argv[1], 'rb') as handle:
    data = handle.read()
assert data.startswith(b'%PDF-'), data[:16]
assert len(data) > 1000, len(data)
PY

echo "step=libreoffice-interop"
mkdir -p "$RUN/lo-profile" "$RUN/lo-out"
timeout 60 libreoffice "-env:UserInstallation=file://$RUN/lo-profile" --headless --convert-to pdf --outdir "$RUN/lo-out" "$RUN/roundtrip.docx" >"$RUN/libreoffice.log" 2>&1
[[ -s "$RUN/lo-out/roundtrip.pdf" ]]

echo "step=gui-normal"
omarchy agent look app --after 1 --size 1100x760 --out "$RUN/normal.png" -- "$ROOT/build/inknpixels" "$RUN/roundtrip.docx" >"$RUN/look-normal.log" 2>&1

echo "step=gui-focused"
omarchy agent look app --keys "Ctrl+Shift+F" --after 1 --size 1100x760 --out "$RUN/focused.png" -- "$ROOT/build/inknpixels" "$RUN/roundtrip.docx" >"$RUN/look-focused.log" 2>&1
identify "$RUN/normal.png" >"$RUN/normal.identify"
identify "$RUN/focused.png" >"$RUN/focused.identify"
if cmp -s "$RUN/normal.png" "$RUN/focused.png"; then
  echo "focused screenshot is identical to normal screenshot" >&2
  exit 1
fi

cat >"$RUN/summary.txt" <<SUMMARY
Ink & Pixels verification passed.
Build and unit tests: build.log and test.log.
CLI input action: check.json counted the Markdown source.
DOCX proof: roundtrip.docx passed unzip.log and package XML/reference checks.
PDF proof: exported.pdf starts with the PDF magic bytes.
Interop proof: LibreOffice produced lo-out/roundtrip.pdf with an isolated profile.
GUI proof: normal.png is the document window. focused.png is after the real Ctrl+Shift+F shortcut.
Architecture: $ARCH. Binary: $MACHINE.
SUMMARY

echo "passed=$RUN"
