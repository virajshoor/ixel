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

def write_semantic_seed(directory):
    document_xml = '''<?xml version="1.0" encoding="UTF-8" standalone="yes"?>
<w:document xmlns:w="http://schemas.openxmlformats.org/wordprocessingml/2006/main" xmlns:m="http://schemas.openxmlformats.org/officeDocument/2006/math" xmlns:r="http://schemas.openxmlformats.org/officeDocument/2006/relationships"><w:body><w:p><w:r><w:t>Evidence </w:t></w:r><w:del w:id="41" w:author="Åsa" w:date="2024-02-03T04:05:06Z"><w:r><w:delText xml:space="preserve">removed &amp; old</w:delText></w:r></w:del><w:ins w:id="42" w:author="Åsa" w:date="2024-02-03T04:06:07Z"><w:r><w:t xml:space="preserve">added &lt;new&gt;</w:t></w:r></w:ins><w:hyperlink r:id="rId10"><w:ins w:id="43" w:author="Åsa" w:date="2024-02-03T04:07:08Z"><w:r><w:t xml:space="preserve">linked &lt;addition&gt;</w:t></w:r></w:ins></w:hyperlink><w:r><w:endnoteReference w:id="1"/></w:r><w:sdt><w:sdtPr><w:id w:val="100001"/><w:citation/></w:sdtPr><w:sdtContent><w:r><w:fldChar w:fldCharType="begin"/></w:r><w:r><w:instrText xml:space="preserve"> CITATION key-42 \\l 1033 </w:instrText></w:r><w:r><w:fldChar w:fldCharType="separate"/></w:r><w:r><w:t>(Åsa &amp; "Borg", 2024)</w:t></w:r><w:r><w:fldChar w:fldCharType="end"/></w:r></w:sdtContent></w:sdt><w:sdt><w:sdtPr><w:id w:val="100002"/><w:citation/></w:sdtPr><w:sdtContent><w:r><w:fldChar w:fldCharType="begin"/></w:r><w:r><w:instrText xml:space="preserve"> CITATION key-42 \\l 1033 </w:instrText></w:r><w:r><w:fldChar w:fldCharType="separate"/></w:r><w:r><w:t>(Åsa &amp; "Borg", 2024)</w:t></w:r><w:r><w:fldChar w:fldCharType="end"/></w:r></w:sdtContent></w:sdt><m:oMath><m:r><m:t xml:space="preserve">α² + β² = γ² &amp; x &lt; 3</m:t></m:r></m:oMath><m:oMath><m:r><m:t xml:space="preserve">α² + β² = γ² &amp; x &lt; 3</m:t></m:r></m:oMath></w:p><w:sectPr/></w:body></w:document>'''
    endnotes_xml = '''<?xml version="1.0" encoding="UTF-8" standalone="yes"?>
<w:endnotes xmlns:w="http://schemas.openxmlformats.org/wordprocessingml/2006/main"><w:endnote w:type="separator" w:id="-1"><w:p><w:r><w:separator/></w:r></w:p></w:endnote><w:endnote w:type="continuationSeparator" w:id="0"><w:p><w:r><w:continuationSeparator/></w:r></w:p></w:endnote><w:endnote w:id="1"><w:p><w:r><w:endnoteRef/></w:r><w:r><w:t xml:space="preserve">Endnote &lt;Ω&gt; &amp; "proof"</w:t></w:r></w:p></w:endnote></w:endnotes>'''
    sources_xml = '''<?xml version="1.0" encoding="UTF-8" standalone="yes"?>
<b:Sources SelectedStyle="\\APA.XSL" StyleName="APA" xmlns:b="http://schemas.openxmlformats.org/officeDocument/2006/bibliography" xmlns="http://schemas.openxmlformats.org/officeDocument/2006/bibliography"><b:Source><b:Tag>key-42</b:Tag><b:SourceType>Book</b:SourceType><b:Author><b:Author><b:NameList><b:Person><b:Last>"Borg"</b:Last><b:First>Åsa &amp;</b:First></b:Person></b:NameList></b:Author></b:Author><b:Title>Unicode &lt;Science&gt; &amp; "π"</b:Title><b:Year>2024</b:Year><b:RefOrder>1</b:RefOrder><b:LCID>0</b:LCID></b:Source></b:Sources>'''
    seed = directory / 'semantic-seed.docx'
    with zipfile.ZipFile(seed, 'w', zipfile.ZIP_DEFLATED) as archive:
        archive.writestr('word/document.xml', document_xml)
        archive.writestr('word/_rels/document.xml.rels', '''<?xml version="1.0" encoding="UTF-8" standalone="yes"?>
<Relationships xmlns="http://schemas.openxmlformats.org/package/2006/relationships"><Relationship Id="rId1" Type="http://schemas.openxmlformats.org/officeDocument/2006/relationships/customXml" Target="../customXml/item1.xml"/><Relationship Id="rId2" Type="http://schemas.openxmlformats.org/officeDocument/2006/relationships/endnotes" Target="endnotes.xml"/><Relationship Id="rId10" Type="http://schemas.openxmlformats.org/officeDocument/2006/relationships/hyperlink" Target="https://example.invalid/revision?a=1&amp;b=2" TargetMode="External"/></Relationships>''')
        archive.writestr('word/endnotes.xml', endnotes_xml)
        archive.writestr('customXml/item1.xml', sources_xml)
        archive.writestr('customXml/itemProps1.xml', '''<?xml version="1.0" encoding="UTF-8" standalone="yes"?>
<ds:datastoreItem ds:itemID="{6C3C8F83-6B69-4C93-8D8B-88E5D5C31801}" xmlns:ds="http://schemas.openxmlformats.org/officeDocument/2006/customXml"><ds:schemaRefs><ds:schemaRef ds:uri="http://schemas.openxmlformats.org/officeDocument/2006/bibliography"/></ds:schemaRefs></ds:datastoreItem>''')
        archive.writestr('customXml/_rels/item1.xml.rels', '''<?xml version="1.0" encoding="UTF-8" standalone="yes"?>
<Relationships xmlns="http://schemas.openxmlformats.org/package/2006/relationships"><Relationship Id="rId1" Type="http://schemas.openxmlformats.org/officeDocument/2006/relationships/customXmlProps" Target="itemProps1.xml"/></Relationships>''')
    return seed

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

def relationship_base(name):
    if name == '_rels/.rels':
        return ''
    if '/_rels/' not in name or not name.endswith('.rels'):
        return None
    parent, filename = name.split('/_rels/', 1)
    return parent

def check_package(path, *, semantic=False):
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

        document_rel_ids = []
        relationship_parts = 0
        for relationships_name in sorted(name for name in names if name.endswith('.rels')):
            base = relationship_base(relationships_name)
            assert base is not None, f'unrecognized relationships part {relationships_name}'
            if relationships_name != '_rels/.rels':
                parent, filename = relationships_name.split('/_rels/', 1)
                source_part = parent + '/' + filename[:-len('.rels')]
                assert source_part in name_set, f'{relationships_name} has no source part {source_part}'
            rel_ids = []
            for rel in roots[relationships_name]:
                rid = rel.attrib.get('Id', '')
                assert rid, f'{relationships_name} has a relationship without Id'
                assert rid not in rel_ids, f'duplicate relationship Id {rid} in {relationships_name}'
                rel_ids.append(rid)
                target = rel.attrib.get('Target', '')
                assert target, f'relationship {rid} has no target'
                if rel.attrib.get('TargetMode') != 'External':
                    resolved = posixpath.normpath(target.lstrip('/') if target.startswith('/') else posixpath.join(base, target))
                    assert not resolved.startswith('../'), f'relationship {rid} escapes package: {target}'
                    assert resolved in name_set, f'relationship {rid} target missing: {target}'
            if relationships_name == 'word/_rels/document.xml.rels':
                document_rel_ids = rel_ids
            relationship_parts += 1
        assertions.append(f'{relationship_parts} relationship parts have unique IDs and resolvable internal targets')

        document = roots['word/document.xml']
        used_relationships = set()
        for element in document.iter():
            for attribute, value in element.attrib.items():
                if attribute.startswith(R):
                    used_relationships.add(value)
        unknown = used_relationships - set(document_rel_ids)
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
        if semantic:
            assert 'customXml/itemProps1.xml' in overrides, 'citation custom XML properties part has no content type override'
            sources = archive.read('customXml/item1.xml').decode('utf-8') if 'customXml/item1.xml' in name_set else ''
            relationships = archive.read('word/_rels/document.xml.rels').decode('utf-8')
            revision_elements = []
            for tag in ('ins', 'del'):
                revision_elements.extend(document.iter(f'{W}{tag}'))
            revision_ids = []
            for element in revision_elements:
                revision_id = element.attrib.get(f'{W}id', '')
                assert revision_id, 'revision element without w:id'
                assert revision_id not in revision_ids, f'duplicate revision id {revision_id}'
                revision_ids.append(revision_id)
                assert element.attrib.get(f'{W}author'), f'revision {revision_id} without author'
                assert element.attrib.get(f'{W}date'), f'revision {revision_id} without date'
            settings = archive.read('word/settings.xml').decode('utf-8') if 'word/settings.xml' in name_set else ''
            endnotes = archive.read('word/endnotes.xml').decode('utf-8') if 'word/endnotes.xml' in name_set else ''
            revision_hyperlink = any(
                hyperlink.find(f'{W}ins') is not None and 'linked <addition>' in ''.join(hyperlink.itertext())
                for hyperlink in document.iter(f'{W}hyperlink')
            )
            coverage = {
                'equations': xml.count('<m:oMath>') == 2 and xml.count('α² + β² = γ² &amp; x &lt; 3') == 2,
                'citation_fields': xml.count('<w:citation/>') == 2 and xml.count(' CITATION key-42 \\l 1033 ') == 2,
                'bibliography_sources': '<b:Tag>key-42</b:Tag>' in sources and '<b:Year>2024</b:Year>' in sources,
                'customXml_relationships': 'relationships/customXml' in relationships and 'customXml/itemProps1.xml' in overrides,
                'endnote_references': '<w:endnoteReference w:id=' in xml,
                'endnote_parts': '<w:endnote w:id=' in endnotes and 'Endnote &lt;Ω&gt; &amp; &quot;proof&quot;' in endnotes,
                'endnote_relationships': 'relationships/endnotes' in relationships and 'word/endnotes.xml' in overrides,
                'semantic_unicode_escaping': 'Åsa' in xml and '&quot;Borg&quot;' in xml,
                'tracked_insertions': '<w:ins ' in xml and '<w:t xml:space="preserve">added &lt;new&gt;</w:t>' in xml,
                'tracked_deletions': '<w:del ' in xml and '<w:delText xml:space="preserve">removed &amp; old</w:delText>' in xml,
                'revision_hyperlink_nesting': revision_hyperlink and 'Target="https://example.invalid/revision?a=1&amp;b=2"' in relationships,
                'revision_metadata': len(revision_ids) == 3,
                'revision_settings': '<w:trackRevisions/>' in settings and 'Target="settings.xml"' in relationships,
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
    binary = root / 'build' / 'ixel'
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

        semantic_source = write_semantic_seed(work)
        semantic_output = work / 'semantic-roundtrip.docx'
        semantic_command = [str(binary), 'convert', str(semantic_source), str(semantic_output), '--json']
        semantic_completed = subprocess.run(semantic_command, cwd=root, text=True, capture_output=True)
        (work / 'semantic-convert.stdout').write_text(semantic_completed.stdout, encoding='utf-8')
        (work / 'semantic-convert.stderr').write_text(semantic_completed.stderr, encoding='utf-8')
        assert semantic_completed.returncode == 0, semantic_completed.stderr or semantic_completed.stdout
        semantic_result = json.loads(semantic_completed.stdout)
        assert semantic_result.get('ok') is True, semantic_result
        assertions.extend('semantic round trip: ' + assertion for assertion in check_package(semantic_output, semantic=True))
        counts['semantic_round_trips'] = 1
        report_semantic = {'input': str(semantic_source), 'output': str(semantic_output)}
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
        'semantic_roundtrip': report_semantic,
        'exhaustive_bounds': counts,
        'assertions': assertions,
    }
    (work / 'report.json').write_text(json.dumps(report, indent=2), encoding='utf-8')
    print(json.dumps(report, indent=2))

if __name__ == '__main__':
    sys.exit(main())
