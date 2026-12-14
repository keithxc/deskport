#!/usr/bin/env python3
"""Synchronize DeskPort desktop Qt/QML and Browser UI SVGs from deskport-core/portable/icons.json."""

import argparse
from pathlib import Path
import json
import re
import sys

ROOT = Path(__file__).resolve().parents[1]

# Mapping from app/res/<relpath> -> canonical Lucide icon name in portable/icons.json.
DESKTOP_ICON_MAP = {
    # A. Top bar & global navigation (#01-#10)
    'devices-grid.svg': 'layout-grid',
    'edit-square.svg': 'square-pen',
    'done.svg': 'check',
    'refresh.svg': 'refresh-cw',
    'data-saver.svg': 'leaf',
    'game-mode.svg': 'gamepad-2',
    'share-screen.svg': 'screen-share',
    'manual.svg': 'circle-question-mark',
    'settings.svg': 'settings',
    'fullscreen-exit.svg': 'minimize-2',
    'ui/plus.svg': 'plus',
    # B. Common chrome & dialogs (#11-#19)
    'ui/close.svg': 'x',
    'ui/chevron.svg': 'chevron-right',
    'ui/info.svg': 'info',
    'ui/check.svg': 'check',
    # C. Device status & panel actions (#21-#34)
    'ui/reconnect.svg': 'refresh-cw',
    'ui/fullscreen.svg': 'maximize-2',
    'ui/disconnect.svg': 'power',
    'ui/address.svg': 'map-pin',
    'ui/edit.svg': 'pencil',
    'ui/tag.svg': 'tag',
    'ui/group.svg': 'folder',
    'ui/move-out.svg': 'folder-output',
    'ui/trash.svg': 'trash',
    'ui/pin.svg': 'lock',
    'ui/screen.svg': 'monitor',
    'ui/play.svg': 'play',
    'ui/stop.svg': 'square',
    # D. Device settings & advanced streaming (#35-#52)
    'ui/tuning.svg': 'sliders-horizontal',
    'ui/fit.svg': 'maximize',
    'ui/virtual-screen.svg': 'monitor-smartphone',
    'ui/picture.svg': 'image',
    'ui/window.svg': 'app-window',
    'ui/rate.svg': 'gauge',
    'ui/bandwidth.svg': 'trending-up',
    'ui/stats.svg': 'chart-column',
    'ui/diagnostics.svg': 'activity',
    'ui/pointer.svg': 'mouse-pointer-2',
    'ui/scroll.svg': 'mouse',
    'ui/input.svg': 'keyboard',
    'ui/shortcuts.svg': 'command',
    'ui/clipboard.svg': 'clipboard',
    'ui/sound.svg': 'volume-2',
    'ui/legacy.svg': 'settings-2',
    'ui/folder-output.svg': 'folder-output',
    'ui/report.svg': 'flag',
    # E. App settings, appearance, traffic & manual (#53-#67)
    'ui/theme.svg': 'contrast',
    'ui/accent.svg': 'palette',
    'ui/language.svg': 'globe',
    'ui/traffic.svg': 'arrow-up-down',
    'ui/privacy.svg': 'shield-check',
    'ui/licenses.svg': 'file-code',
    'ui/guide.svg': 'book-open',
    'ui/link.svg': 'link',
    'ui/wrench.svg': 'wrench',
}

BROWSER_INLINE_MARKERS = {
    'connect-arrow': ('arrow-up-right', 16),
    'controls-ellipsis': ('ellipsis', 16),
    'notice-close': ('x', 14),
}


def resolve_source(explicit: str | None) -> Path | None:
    if explicit:
        p = Path(explicit).resolve()
        if not p.is_file():
            raise SystemExit(f'Icons source not found: {p}')
        return p
    for candidate in (
        ROOT / 'shared/deskport-core/portable/icons.json',
        ROOT.parent / 'deskport-core/portable/icons.json',
    ):
        if candidate.is_file():
            return candidate
    return None


def render_qt_svg(icon_name: str, inner_svg: str, stroke_width: float) -> str:
    # QSvgRenderer does not reliably resolve CSS currentColor without an explicit
    # color attribute; Qt IconImage tints monochrome #000 artwork dynamically.
    body = inner_svg.replace('fill="currentColor"', 'fill="#000"')
    sw = f'{stroke_width:g}'
    return (
        f'<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 24 24" '
        f'fill="none" stroke="#000" stroke-width="{sw}" stroke-linecap="round" stroke-linejoin="round">'
        f'<!-- Lucide Icons ({icon_name}), ISC/MIT -->{body}</svg>\n'
    )


def render_browser_svg(inner_svg: str, size: int, stroke_width: float) -> str:
    sw = f'{stroke_width:g}'
    return (
        f'<svg viewBox="0 0 24 24" width="{size}" height="{size}" fill="none" stroke="currentColor" '
        f'stroke-width="{sw}" stroke-linecap="round" stroke-linejoin="round" aria-hidden="true" focusable="false">'
        f'{inner_svg}</svg>'
    )


def check_local_only() -> None:
    """Validate committed Qt SVGs and license notice when icons.json is not yet in the pinned core."""
    lic = ROOT / 'app/res/ui/LUCIDE-LICENSE.txt'
    if not lic.is_file() or 'ISC License' not in lic.read_text():
        raise SystemExit(f'Missing or invalid Lucide license notice: {lic}')
    for rel, lucide_name in sorted(DESKTOP_ICON_MAP.items()):
        path = ROOT / 'app/res' / rel
        if not path.is_file():
            raise SystemExit(f'Missing generated desktop icon: {path}')
        text = path.read_text()
        if f'<!-- Lucide Icons ({lucide_name}), ISC/MIT -->' not in text:
            raise SystemExit(f'Desktop icon is not synchronized from Lucide ({lucide_name}): {path}')
    print(f'PASS: {len(DESKTOP_ICON_MAP)} desktop Lucide SVGs and license notice verified (local check)')


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--check', action='store_true', help='Verify generated icons match portable/icons.json without modifying files')
    parser.add_argument('--source', help='Explicit path to deskport-core/portable/icons.json')
    args = parser.parse_args()

    src = resolve_source(args.source)
    if src is None:
        if args.check:
            check_local_only()
            return
        raise SystemExit('Could not find deskport-core/portable/icons.json; pass --source PATH')

    data = json.loads(src.read_text())
    stroke = float(data['upstream'].get('defaultStrokeWidth', 1.75))
    by_name = {entry['name']: entry['svg'] for entry in data['icons']}

    # 1. License notice
    lic_src = src.parent / 'icons/LICENSE'
    lic_dst = ROOT / 'app/res/ui/LUCIDE-LICENSE.txt'
    lic_bytes = lic_src.read_bytes()
    if args.check:
        if not lic_dst.is_file() or lic_dst.read_bytes() != lic_bytes:
            raise SystemExit(f'Stale Lucide license notice: {lic_dst}')
    else:
        lic_dst.parent.mkdir(parents=True, exist_ok=True)
        lic_dst.write_bytes(lic_bytes)

    # 2. Desktop Qt/QML SVGs
    for rel, lucide_name in sorted(DESKTOP_ICON_MAP.items()):
        if lucide_name not in by_name:
            raise SystemExit(f'Icon {lucide_name!r} missing from {src}')
        expected = render_qt_svg(lucide_name, by_name[lucide_name], stroke)
        target = ROOT / 'app/res' / rel
        if args.check:
            if not target.is_file() or target.read_text() != expected:
                raise SystemExit(f'Stale desktop icon: {target} (expected Lucide {lucide_name})')
        else:
            target.parent.mkdir(parents=True, exist_ok=True)
            target.write_text(expected)

    # 3. Browser inline SVGs in app/browser/index.html
    html_path = ROOT / 'app/browser/index.html'
    html = html_path.read_text()
    for marker, (lucide_name, size) in BROWSER_INLINE_MARKERS.items():
        svg = render_browser_svg(by_name[lucide_name], size, stroke)
        pattern = re.compile(rf'(<!-- icon:{re.escape(marker)} -->)<svg\b[^>]*>.*?</svg>(<!-- /icon:{re.escape(marker)} -->)')
        if pattern.search(html):
            new_html = pattern.sub(rf'\1{svg}\2', html)
            if args.check and new_html != html:
                raise SystemExit(f'Stale browser inline icon ({marker}) in {html_path}')
            html = new_html
        elif args.check:
            raise SystemExit(f'Missing browser icon marker ({marker}) in {html_path}')
    if not args.check and html != html_path.read_text():
        html_path.write_text(html)

    mode = 'verified' if args.check else 'synchronized'
    print(f'PASS: {len(DESKTOP_ICON_MAP)} desktop SVGs + {len(BROWSER_INLINE_MARKERS)} browser SVGs {mode} from {src}')


if __name__ == '__main__':
    main()
