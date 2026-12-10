#!/usr/bin/env python3
import argparse
import base64
import itertools
import json
import posixpath
import subprocess
import sys
import time
import xml.etree.ElementTree as ET
import zipfile
from html import escape
from pathlib import Path

W = '{http://schemas.openxmlformats.org/wordprocessingml/2006/main}'
R = '{http://schemas.openxmlformats.org/officeDocument/2006/relationships}'
REL = '{http://schemas.openxmlformats.org/package/2006/relationships}'
PIXEL_PNG = base64.b64decode(
    'iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAYAAAAfFcSJAAAADUlEQVR42mP8z8BQDwAEhQGAhKmMIQAAAABJRU5ErkJggg=='
)

def paragraph(tag, text, *, align='', indent=0, pagebreak=False, spacing='', line=0):
    styles = []
    if align:
        styles.append(f'text-align:{align}')
    if indent:
        styles.append(f'-qt-block-indent:{indent}')
    if pagebreak:
        styles.append('page-break-before:always')
    if spacing == 'open':
        styles.append('margin-top:12px; margin-bottom:18px')
    elif spacing == 'compact':
        styles.append('margin-top:0px; margin-bottom:2px')
    if line:
        styles.append(f'line-height:{line}%')
    style = f' style="{"; ".join(styles)}"' if styles else ''
    return f'<{tag}{style}>{text}</{tag}>'

def list_block(kind, text, *, align='', indent=0, pagebreak=False, spacing=''):
    item = paragraph('li', text, align=align, indent=indent, pagebreak=pagebreak, spacing=spacing)
    return ('<ol>' if kind.startswith('number') else '<ul>') + item + ('</ol>' if kind.startswith('number') else '</ul>')

def generated_corpus(directory):
    blocks = []
    payload = escape('A&B <angle> "quote" uppercase æøå 0123456789')
    headings = ['p', 'h1', 'h2', 'h3']
    alignments = ['', 'center', 'right', 'justify']
    lists = ['none', 'bullet1', 'bullet2', 'number1', 'number2']
    pagebreaks = [False, True]
    indents = [0, 2]
    spacings = ['', 'open']
    index = 0
    for heading, align, list_kind, pagebreak, indent, spacing in itertools.product(
        headings, alignments, lists, pagebreaks, indents, spacings
    ):
        index += 1
        text = payload + f' block{index}'
        if list_kind == 'none':
            blocks.append(paragraph(heading, text, align=align, indent=indent, pagebreak=pagebreak, spacing=spacing, line=150 if spacing else 0))
        else:
            nested = 2 if list_kind.endswith('2') else 1
            item_text = text
            if nested == 2:
                inner = list_block(list_kind, item_text, align=align, indent=indent, pagebreak=pagebreak, spacing=spacing)
                blocks.append(('<ol>' if list_kind.startswith('number') else '<ul>') + '<li>parent' + inner + '</li>' + ('</ol>' if list_kind.startswith('number') else '</ul>'))
            else:
                blocks.append(list_block(list_kind, item_text, align=align, indent=indent, pagebreak=pagebreak, spacing=spacing))

    bolds = [False, True]
    italics = [False, True]
    underlines = [False, True]
    strikes = [False, True]
    verticals = ['', 'sup', 'sub']
    colors = ['', '#a61234', '#1255aa']
    highlights = ['', '#fff2a8', '#b7f7c8']
    sizes = ['', '9pt', '18pt']
    families = ['', 'serif']
    run_index = 0
    for bold, italic, underline, strike, vertical, color, highlight, size, family in itertools.product(
        bolds, italics, underlines, strikes, verticals, colors, highlights, sizes, families
    ):
        run_index += 1
        text = payload + f' run{run_index}'
        if bold:
            text = f'<b>{text}</b>'
        if italic:
            text = f'<i>{text}</i>'
        if underline:
            text = f'<u>{text}</u>'
        if strike:
            text = f'<s>{text}</s>'
        if vertical:
            text = f'<{vertical}>{text}</{vertical}>'
        styles = []
        if color:
            styles.append(f'color:{color}')
        if highlight:
            styles.append(f'background-color:{highlight}')
        if size:
            styles.append(f'font-size:{size}')
        if family:
            styles.append(f'font-family:{family}')
        if styles:
            text = f'<span style="{"; ".join(styles)}">{text}</span>'
        blocks.append(f'<p>{text}</p>')

    blocks.append('<p><a href="https://example.com/?a=1&amp;b=%22quoted%22">link &amp; target</a></p>')
    blocks.append('<p><img src="pixel.png" width="12" height="9"/></p>')
    blocks.append('<table><tr><td>top left</td><td>top right</td></tr><tr><td colspan="2">wide bottom</td></tr></table>')
    (directory / 'pixel.png').write_bytes(PIXEL_PNG)
    html = '<!doctype html><html><head><meta charset="utf-8"></head><body>' + ''.join(blocks) + '</body></html>'
    source = directory / 'formal-corpus.html'
    source.write_text(html, encoding='utf-8')
    return source, {
        'block_combinations': 4 * 4 * 5 * 2 * 2 * 2,
        'character_combinations': 2 * 2 * 2 * 2 * 3 * 3 * 3 * 3 * 2,
        'paragraphs_and_list_items': index + run_index,
    }

def parse_xml(data, name):
    try:
        return ET.fromstring(data)
    except ET.ParseError as exc:
        raise AssertionError(f'{name} is not well-formed XML: {exc}') from exc

def child_text(element, name):
    child = element.find(f'{W}{name}')
    return child.attrib.get(f'{W}val') if child is not None else None

def check_package(path):
    assertions = []
    with zipfile.ZipFile(path) as archive:
        names = archive.namelist()
        assert len(names) == len(set(names)), 'ZIP contains duplicate entry names'
        name_set = set(names)
        required = {
            '[Content_Types].xml',
            '_rels/.rels',
            'docProps/app.xml',
            'docProps/core.xml',
            'word/_rels/document.xml.rels',
            'word/document.xml',
            'word/styles.xml',
        }
        missing = required - name_set
        assert not missing, f'missing package parts: {sorted(missing)}'

        roots = {}
        for name in names:
            if name.endswith(('.xml', '.rels')):
                roots[name] = parse_xml(archive.read(name), name)

        content_types = roots['[Content_Types].xml']
        defaults = {item.attrib['Extension'].lower() for item in content_types if item.tag.endswith('Default')}
        overrides = {item.attrib['PartName'].lstrip('/') for item in content_types if item.tag.endswith('Override')}
        for part in required - {'[Content_Types].xml'}:
            if part.endswith('.xml'):
                assert part in overrides or part.rsplit('.', 1)[-1].lower() in defaults, f'no content type for {part}'
        for name in names:
            if name.startswith('word/media/'):
                extension = name.rsplit('.', 1)[-1].lower()
                assert extension in defaults, f'no default content type for media extension {extension}'

        document_rels = roots['word/_rels/document.xml.rels']
        rel_ids = []
        rel_targets = {}
        for rel in document_rels:
            rid = rel.attrib.get('Id', '')
            assert rid, 'relationship without Id'
            assert rid not in rel_ids, f'duplicate relationship Id {rid}'
            rel_ids.append(rid)
            target = rel.attrib.get('Target', '')
            assert target, f'relationship {rid} has no target'
            rel_targets[rid] = target
            if rel.attrib.get('TargetMode') != 'External':
                resolved = posixpath.normpath(posixpath.join('word', target))
                assert not resolved.startswith('../'), f'relationship {rid} escapes package: {target}'
                assert resolved in name_set, f'relationship {rid} target missing: {target}'

        document = roots['word/document.xml']
        used_relationships = set()
        for element in document.iter():
            for attribute, value in element.attrib.items():
                if attribute.startswith(R):
                    used_relationships.add(value)
        unknown = used_relationships - set(rel_ids)
        assert not unknown, f'document references unknown relationship IDs: {sorted(unknown)}'

        numbering_used = []
        for num_pr in document.iter(f'{W}numPr'):
            num_id = child_text(num_pr, 'numId')
            level = child_text(num_pr, 'ilvl') or '0'
            numbering_used.append((num_id, level))
        if numbering_used:
            assert 'word/numbering.xml' in roots, 'numPr used without numbering.xml'
            numbering = roots['word/numbering.xml']
            abstract_levels = {}
            for abstract in numbering.iter(f'{W}abstractNum'):
                abstract_id = abstract.attrib.get(f'{W}abstractNumId')
                levels = {level.attrib.get(f'{W}ilvl', '0') for level in abstract.iter(f'{W}lvl')}
                abstract_levels[abstract_id] = levels
            nums = {}
            for num in numbering.iter(f'{W}num'):
                num_id = num.attrib.get(f'{W}numId')
                abstract_ref = child_text(num, 'abstractNumId')
                nums[num_id] = abstract_ref
                assert abstract_ref in abstract_levels, f'numId {num_id} references missing abstractNum {abstract_ref}'
            for num_id, level in numbering_used:
                assert num_id in nums, f'numId {num_id} used but not defined'
                assert level in abstract_levels[nums[num_id]], f'list level {level} missing for numId {num_id}'
            assertions.append(f'{len(numbering_used)} list paragraphs resolve through numbering.xml')

        body = next((element for element in document.iter(f'{W}body')), None)
        assert body is not None, 'document has no body'
        section_count = sum(1 for element in body.iter(f'{W}sectPr'))
        assert section_count == 1, f'expected exactly one section properties element, got {section_count}'

        xml = archive.read('word/document.xml').decode('utf-8')
        coverage = {
            'pageBreakBefore': '<w:pageBreakBefore/>' in xml,
            'tables': '<w:tbl>' in xml,
            'hyperlinks': '<w:hyperlink ' in xml,
            'images': '<w:drawing>' in xml,
            'superscript': 'w:val="superscript"' in xml,
            'subscript': 'w:val="subscript"' in xml,
            'indentation': '<w:ind ' in xml,
            'spacing': '<w:spacing ' in xml,
            'lists': '<w:numPr>' in xml,
            'escaped_text': 'A&amp;B' in xml and '&lt;angle&gt;' in xml,
        }
        missing_coverage = sorted(name for name, present in coverage.items() if not present)
        assert not missing_coverage, f'corpus did not exercise required writer paths: {missing_coverage}'
        assertions.extend(f'covered {name}' for name, present in coverage.items() if present)
    return assertions

def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--expect-fail', action='store_true')
    parser.add_argument('--keep-work', action='store_true')
    args = parser.parse_args()

    root = Path(__file__).resolve().parents[3]
    binary = root / 'build' / 'inknpixels'
    if not binary.exists():
        subprocess.run([str(root / 'bin' / 'build')], cwd=root, check=True)

    stamp = time.strftime('%Y%m%d-%H%M%S')
    work = root / 'build' / 'formal-verification' / f'{stamp}-{int(time.time() * 1000) % 1000}'
    work.mkdir(parents=True, exist_ok=True)
    source, counts = generated_corpus(work)
    output = work / 'formal-corpus.docx'
    command = [str(binary), 'convert', str(source), str(output), '--json']
    completed = subprocess.run(command, cwd=root, text=True, capture_output=True)
    (work / 'convert.stdout').write_text(completed.stdout, encoding='utf-8')
    (work / 'convert.stderr').write_text(completed.stderr, encoding='utf-8')
    try:
        assert completed.returncode == 0, completed.stderr or completed.stdout
        result = json.loads(completed.stdout)
        assert result.get('ok') is True, result
        assertions = check_package(output)
    except Exception as exc:
        if args.expect_fail:
            print(f'expected failure observed: {exc}')
            print(f'evidence={work}')
            return 0
        raise

    if args.expect_fail:
        print('expected failure, but the DOCX package invariant passed', file=sys.stderr)
        return 1

    report = {
        'ok': True,
        'evidence': str(work),
        'input': str(source),
        'output': str(output),
        'exhaustive_bounds': counts,
        'assertions': assertions,
    }
    (work / 'report.json').write_text(json.dumps(report, indent=2), encoding='utf-8')
    print(json.dumps(report, indent=2))

if __name__ == '__main__':
    sys.exit(main())
