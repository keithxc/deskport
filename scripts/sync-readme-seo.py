#!/usr/bin/env python3
"""Sync multilingual website links and updated comparison tables across all 22 READMEs."""
import json
from pathlib import Path
import re

ROOT = Path(__file__).resolve().parents[1]
I18N_DIR = ROOT / 'scripts/seo_i18n'
BASE_URL = 'https://keithxc.github.io/deskport/'

README_FILES = {
    '': ROOT / 'README.md',
    'zh-CN': ROOT / 'docs/readme/README.zh-CN.md',
    'zh-TW': ROOT / 'docs/readme/README.zh-TW.md',
    'ja': ROOT / 'docs/readme/README.ja.md',
    'ko': ROOT / 'docs/readme/README.ko.md',
    'de': ROOT / 'docs/readme/README.de.md',
    'es': ROOT / 'docs/readme/README.es.md',
    'fr': ROOT / 'docs/readme/README.fr.md',
    'pt-BR': ROOT / 'docs/readme/README.pt-BR.md',
    'ru': ROOT / 'docs/readme/README.ru.md',
    'it': ROOT / 'docs/readme/README.it.md',
    'nl': ROOT / 'docs/readme/README.nl.md',
    'pl': ROOT / 'docs/readme/README.pl.md',
    'uk': ROOT / 'docs/readme/README.uk.md',
    'tr': ROOT / 'docs/readme/README.tr.md',
    'ar': ROOT / 'docs/readme/README.ar.md',
    'hi': ROOT / 'docs/readme/README.hi.md',
    'th': ROOT / 'docs/readme/README.th.md',
    'vi': ROOT / 'docs/readme/README.vi.md',
    'id': ROOT / 'docs/readme/README.id.md',
    'ms': ROOT / 'docs/readme/README.ms.md',
    'bo': ROOT / 'docs/readme/README.bo.md',
}

QUICK_START = '<!-- deskport-seo-links-start -->'
QUICK_END = '<!-- deskport-seo-links-end -->'


def site_url(directory, page=''):
    prefix = f'{directory}/' if directory else ''
    return BASE_URL + prefix + page


def render_quick_links(directory, d):
    rm = d['readme']
    line = (
        f'{QUICK_START}\n'
        f'<p align="center">\n'
        f'  <strong>{rm["quick_label"]}:</strong>\n'
        f'  <a href="{site_url(directory)}">{rm["site"]}</a> ·\n'
        f'  <a href="{site_url(directory, "vs-moonlight-sunshine.html")}">{rm["vs"]}</a> ·\n'
        f'  <a href="{site_url(directory, "virtual-display.html")}">{rm["vd"]}</a> ·\n'
        f'  <a href="{site_url(directory, "terminal-browser.html")}">{rm["tb"]}</a>\n'
        f'</p>\n'
        f'{QUICK_END}'
    )
    return line


def render_markdown_table(cols, rows):
    header = '| ' + ' | '.join(cols) + ' |'
    sep = '| ' + ' | '.join('---' for _ in cols) + ' |'
    body = ['| ' + ' | '.join(cell.replace('|', '\\|') for cell in row) + ' |' for row in rows]
    return '\n'.join([header, sep, *body])


def update_readme(path, directory, d):
    text = path.read_text(encoding='utf-8')
    rm = d['readme']
    vs = d['vs']

    # 1. Insert or update quick links bar right before the first horizontal rule '---'
    quick_block = render_quick_links(directory, d)
    quick_pat = re.compile(r'\n*' + re.escape(QUICK_START) + r'.*?' + re.escape(QUICK_END) + r'\n*', re.S)
    if quick_pat.search(text):
        text = quick_pat.sub(lambda _: '\n\n' + quick_block + '\n\n', text, count=1)
    else:
        hr = re.search(r'\n+---\n', text)
        assert hr, f'{path}: missing initial --- divider'
        text = text[:hr.start()] + '\n\n' + quick_block + '\n\n---\n' + text[hr.end():]

    # 2. Update the existing comparison section (matches the section with the 2026-09-20 or 2026-12-31 comparison table)
    table_pat = re.compile(
        r'(^## [^\n]+\n\n)(?:(?:[^\n]+\n)+?\n)(\|[^\n]*Moonlight \+ Sunshine[^\n]*\n\| ---[\s\S]*?\n)(\n)',
        re.M,
    )
    m = table_pat.search(text)
    assert m, f'{path}: could not locate comparison table block'

    new_table = render_markdown_table(vs['cols'], vs['rows'])
    replacement = f'{m.group(1)}{rm["cmp_intro"]}\n\n{new_table}\n\n'
    text = text[:m.start()] + replacement + text[m.end():]

    # 3. Ensure Apollo source link and website comparison link appear right after the table
    if 'ClassicOldSong/Apollo' not in text:
        text = text.replace(
            'https://docs.lizardbyte.dev/projects/sunshine/latest/md_docs_2getting__started.html)',
            'https://docs.lizardbyte.dev/projects/sunshine/latest/md_docs_2getting__started.html), '
            '[Apollo](https://github.com/ClassicOldSong/Apollo)',
            1,
        )

    more_marker = '<!-- deskport-seo-cmp-link -->'
    vs_url = site_url(directory, 'vs-moonlight-sunshine.html')
    more_line = f'{more_marker}\n{rm["cmp_more"]} [{vs["h1"]}]({vs_url}).'
    more_pat = re.compile(re.escape(more_marker) + r'\n[^\n]+')
    if more_pat.search(text):
        text = more_pat.sub(lambda _: more_line, text, count=1)
    else:
        # Insert right after the table we just wrote
        anchor = new_table + '\n\n'
        assert anchor in text, f'{path}: missing newly written table anchor'
        text = text.replace(anchor, anchor + more_line + '\n\n', 1)

    path.write_text(text, encoding='utf-8')


def main():
    updated = 0
    for directory, readme_path in README_FILES.items():
        code = directory or 'en'
        d = json.loads((I18N_DIR / f'{code}.json').read_text(encoding='utf-8'))
        update_readme(readme_path, directory, d)
        updated += 1
    print(f'PASS: updated {updated} localized README files')


if __name__ == '__main__':
    main()
