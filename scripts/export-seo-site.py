#!/usr/bin/env python3
"""Generate multilingual SEO landing pages, structured data, sitemap, robots.txt and llms.txt.

Reads per-language content from scripts/seo_i18n/<lang>.json for all 22 site
languages, updates home/navigation metadata, emits three dedicated guide pages
per language (vs-moonlight-sunshine.html, virtual-display.html,
terminal-browser.html), and writes sitemap.xml, robots.txt and llms.txt.
"""
import argparse
import html
import json
from pathlib import Path
import re

ROOT = Path(__file__).resolve().parents[1]
I18N_DIR = ROOT / 'scripts/seo_i18n'
BASE_URL = 'https://keithxc.github.io/deskport/'
LASTMOD = '2026-12-31'

LANGUAGE_INFO = {
    '': ('en', 'en_US', 'English'),
    'zh-CN': ('zh-CN', 'zh_CN', '简体中文'),
    'zh-TW': ('zh-TW', 'zh_TW', '繁體中文'),
    'ja': ('ja', 'ja_JP', '日本語'),
    'ko': ('ko', 'ko_KR', '한국어'),
    'de': ('de', 'de_DE', 'Deutsch'),
    'es': ('es', 'es_ES', 'Español'),
    'fr': ('fr', 'fr_FR', 'Français'),
    'pt-BR': ('pt-BR', 'pt_BR', 'Português (Brasil)'),
    'ru': ('ru', 'ru_RU', 'Русский'),
    'it': ('it', 'it_IT', 'Italiano'),
    'nl': ('nl', 'nl_NL', 'Nederlands'),
    'pl': ('pl', 'pl_PL', 'Polski'),
    'uk': ('uk', 'uk_UA', 'Українська'),
    'tr': ('tr', 'tr_TR', 'Türkçe'),
    'ar': ('ar', 'ar_AR', 'العربية'),
    'hi': ('hi', 'hi_IN', 'हिन्दी'),
    'th': ('th', 'th_TH', 'ไทย'),
    'vi': ('vi', 'vi_VN', 'Tiếng Việt'),
    'id': ('id', 'id_ID', 'Bahasa Indonesia'),
    'ms': ('ms', 'ms_MY', 'Bahasa Melayu'),
    'bo': ('bo', 'bo_CN', 'བོད་ཡིག'),
}
RTL = {'ar'}
GUIDE_PAGES = (
    'vs-moonlight-sunshine.html',
    'virtual-display.html',
    'terminal-browser.html',
)
ALL_PAGES = (
    'index.html',
    'vs-moonlight-sunshine.html',
    'virtual-display.html',
    'terminal-browser.html',
    'support.html',
    'manual.html',
    'privacy.html',
)

AUTO_DETECT = (
    "<script>(function(){try{var q=location.search;if(/[?&]lang=/.test(q)||"
    "localStorage.getItem('deskport-lang')||/bot|crawl|spider|slurp/i.test(navigator.userAgent))return;"
    "var S=%s,L=navigator.languages&&navigator.languages.length?navigator.languages:"
    "[navigator.language||''];for(var i=0;i<L.length;i++){var l=String(L[i]).toLowerCase(),"
    "b=l.split('-')[0],t=null;if(b==='en')return;if(b==='zh')t=/hant|-tw|-hk|-mo/.test(l)?'zh-TW':'zh-CN';"
    "else if(b==='pt')t='pt-BR';else if(S.indexOf(b)>=0)t=b;if(t){location.replace(t+'/'+"
    "(location.pathname.split('/').pop()||'')+location.hash);return}}}catch(e){}})();</script>"
)

SEO_CSS_START = '/* === DESKPORT-SEO-START === */'
SEO_CSS_END = '/* === DESKPORT-SEO-END === */'
SEO_CSS = f"""{SEO_CSS_START}
/* Self-hosted SIL OFL 1.1 Editorial Typography (zero third-party font requests)
 * Display: Newsreader (variable optical size 6..72, weight 200..800)
 * Body/UI: Plus Jakarta Sans (variable weight 200..800)
 * Code:    JetBrains Mono (variable weight 100..800)
 */
@font-face {{
  font-family: "Newsreader";
  font-style: normal;
  font-weight: 200 800;
  font-display: swap;
  src: url("assets/fonts/newsreader-latin-ext.woff2") format("woff2");
  unicode-range: U+0100-02BA, U+02BD-02C5, U+02C7-02CC, U+02CE-02D7, U+02DD-02FF, U+0304, U+0308, U+0329, U+1D00-1DBF, U+1E00-1E9F, U+1EF2-1EFF, U+2020, U+20A0-20AB, U+20AD-20C4, U+2113, U+2C60-2C7F, U+A720-A7FF;
}}
@font-face {{
  font-family: "Newsreader";
  font-style: normal;
  font-weight: 200 800;
  font-display: swap;
  src: url("assets/fonts/newsreader-vietnamese.woff2") format("woff2");
  unicode-range: U+0102-0103, U+0110-0111, U+0128-0129, U+0168-0169, U+01A0-01A1, U+01AF-01B0, U+0300-0301, U+0303-0304, U+0308-0309, U+0323, U+0329, U+1EA0-1EF9, U+20AB;
}}
@font-face {{
  font-family: "Newsreader";
  font-style: normal;
  font-weight: 200 800;
  font-display: swap;
  src: url("assets/fonts/newsreader-latin.woff2") format("woff2");
  unicode-range: U+0000-00FF, U+0131, U+0152-0153, U+02BB-02BC, U+02C6, U+02DA, U+02DC, U+0304, U+0308, U+0329, U+2000-206F, U+20AC, U+2122, U+2191, U+2193, U+2212, U+2215, U+FEFF, U+FFFD;
}}
@font-face {{
  font-family: "Newsreader";
  font-style: italic;
  font-weight: 200 800;
  font-display: swap;
  src: url("assets/fonts/newsreader-latin-italic.woff2") format("woff2");
  unicode-range: U+0000-00FF, U+0131, U+0152-0153, U+02BB-02BC, U+02C6, U+02DA, U+02DC, U+0304, U+0308, U+0329, U+2000-206F, U+20AC, U+2122, U+2191, U+2193, U+2212, U+2215, U+FEFF, U+FFFD;
}}
@font-face {{
  font-family: "Plus Jakarta Sans";
  font-style: normal;
  font-weight: 200 800;
  font-display: swap;
  src: url("assets/fonts/plus-jakarta-sans-latin-ext.woff2") format("woff2");
  unicode-range: U+0100-02BA, U+02BD-02C5, U+02C7-02CC, U+02CE-02D7, U+02DD-02FF, U+0304, U+0308, U+0329, U+1D00-1DBF, U+1E00-1E9F, U+1EF2-1EFF, U+2020, U+20A0-20AB, U+20AD-20C4, U+2113, U+2C60-2C7F, U+A720-A7FF;
}}
@font-face {{
  font-family: "Plus Jakarta Sans";
  font-style: normal;
  font-weight: 200 800;
  font-display: swap;
  src: url("assets/fonts/plus-jakarta-sans-vietnamese.woff2") format("woff2");
  unicode-range: U+0102-0103, U+0110-0111, U+0128-0129, U+0168-0169, U+01A0-01A1, U+01AF-01B0, U+0300-0301, U+0303-0304, U+0308-0309, U+0323, U+0329, U+1EA0-1EF9, U+20AB;
}}
@font-face {{
  font-family: "Plus Jakarta Sans";
  font-style: normal;
  font-weight: 200 800;
  font-display: swap;
  src: url("assets/fonts/plus-jakarta-sans-latin.woff2") format("woff2");
  unicode-range: U+0000-00FF, U+0131, U+0152-0153, U+02BB-02BC, U+02C6, U+02DA, U+02DC, U+0304, U+0308, U+0329, U+2000-206F, U+20AC, U+2122, U+2191, U+2193, U+2212, U+2215, U+FEFF, U+FFFD;
}}
@font-face {{
  font-family: "JetBrains Mono";
  font-style: normal;
  font-weight: 100 800;
  font-display: swap;
  src: url("assets/fonts/jetbrains-mono-latin.woff2") format("woff2");
  unicode-range: U+0000-00FF, U+0131, U+0152-0153, U+02BB-02BC, U+02C6, U+02DA, U+02DC, U+0304, U+0308, U+0329, U+2000-206F, U+20AC, U+2122, U+2191, U+2193, U+2212, U+2215, U+FEFF, U+FFFD;
}}

:root {{
  --font-display: "Newsreader", "Iowan Old Style", "Palatino Linotype", Georgia, serif;
  --font-sans: "Plus Jakarta Sans", -apple-system, BlinkMacSystemFont, "SF Pro Text", "PingFang SC", "Hiragino Sans", "Segoe UI", system-ui, sans-serif;
  --font-mono: "JetBrains Mono", ui-monospace, "SF Mono", "Cascadia Code", Menlo, Consolas, monospace;
}}
:lang(zh-CN) {{
  --font-display: "Newsreader", "Songti SC", "Noto Serif CJK SC", "Source Han Serif SC", "STSong", "PingFang SC", serif;
}}
:lang(zh-TW) {{
  --font-display: "Newsreader", "Songti TC", "Noto Serif CJK TC", "Source Han Serif TC", "PingFang TC", serif;
}}
:lang(ja) {{
  --font-display: "Newsreader", "Hiragino Mincho ProN", "Yu Mincho", "Noto Serif CJK JP", serif;
}}
:lang(ko) {{
  --font-display: "Newsreader", "AppleMyungjo", "Noto Serif CJK KR", "Batang", serif;
}}
:lang(ar) {{
  --font-display: "Newsreader", "Geeza Pro", "Amiri", "Noto Naskh Arabic", serif;
}}
:lang(ru), :lang(uk) {{
  --font-display: "Newsreader", "Iowan Old Style", Georgia, "PT Serif", serif;
}}

body {{
  font-family: var(--font-sans);
  font-size: 1rem;
  line-height: 1.65;
  font-kerning: normal;
  font-feature-settings: "kern" 1, "liga" 1;
  font-size-adjust: from-font;
  overflow-wrap: break-word;
}}
code, pre, kbd {{
  font-family: var(--font-mono);
  font-feature-settings: "liga" 0;
}}
.hero h1,
.section-title,
body.page-doc h1,
body.page-doc h2,
.honest-box h2,
.faq-header h2 {{
  font-family: var(--font-display);
  font-optical-sizing: auto;
  font-size-adjust: cap-height from-font;
  text-wrap: balance;
}}
.hero h1 {{
  font-size: clamp(2.25rem, 1.4rem + 3.1vw, 3.65rem);
  font-weight: 450;
  line-height: 1.07;
  letter-spacing: -0.028em;
}}
.section-title {{
  font-size: clamp(1.65rem, 1.15rem + 1.8vw, 2.55rem);
  font-weight: 450;
  line-height: 1.15;
  letter-spacing: -0.022em;
}}
.os-showcase-head .section-title {{
  font-size: clamp(1.5rem, 1.1rem + 1.4vw, 2.15rem);
}}
body.page-doc h1 {{
  font-size: clamp(1.9rem, 1.25rem + 2.4vw, 2.95rem);
  font-weight: 450;
  line-height: 1.12;
  letter-spacing: -0.024em;
}}
body.page-doc h2,
.honest-box h2,
.faq-header h2 {{
  font-size: clamp(1.3rem, 1.05rem + 0.8vw, 1.7rem);
  font-weight: 500;
  line-height: 1.22;
  letter-spacing: -0.015em;
}}
.site-header nav > a:first-child {{
  font-family: var(--font-display);
  font-weight: 500;
  font-size: 1.18rem;
  letter-spacing: -0.01em;
}}
.section-eyebrow,
.guide-card-eyebrow {{
  letter-spacing: 0.11em;
}}
.hero-sub,
.section-lead,
.guide-lead,
.faq-answer,
body.page-doc p {{
  text-wrap: pretty;
}}
.metric strong,
.cmp-table,
.platform-table {{
  font-variant-numeric: tabular-nums;
}}
.cmp-table th,
.platform-table th {{
  text-wrap: balance;
}}
/* Script-aware tracking & weight so CJK / Arabic / Indic / Thai / Tibetan breathe cleanly */
:is(:lang(zh-CN), :lang(zh-TW), :lang(ja), :lang(ko), :lang(ar), :lang(hi), :lang(th), :lang(bo)) .hero h1,
:is(:lang(zh-CN), :lang(zh-TW), :lang(ja), :lang(ko), :lang(ar), :lang(hi), :lang(th), :lang(bo)) .section-title,
:is(:lang(zh-CN), :lang(zh-TW), :lang(ja), :lang(ko), :lang(ar), :lang(hi), :lang(th), :lang(bo)) body.page-doc h1,
:is(:lang(zh-CN), :lang(zh-TW), :lang(ja), :lang(ko), :lang(ar), :lang(hi), :lang(th), :lang(bo)) body.page-doc h2 {{
  letter-spacing: 0;
  line-height: 1.22;
  font-weight: 500;
}}
:is(:lang(zh-CN), :lang(zh-TW), :lang(ja), :lang(ko), :lang(ar), :lang(hi), :lang(th), :lang(bo)) .hero h1 {{
  font-size: clamp(1.95rem, 1.25rem + 2.5vw, 3.1rem);
}}

body.page-guide main,
body.page-guide footer {{
  max-width: 1080px;
}}

/* Breadcrumbs */
.breadcrumb {{
  margin: 0 0 18px;
  font-size: 14px;
  color: var(--muted);
}}
.breadcrumb > ol {{
  display: flex;
  flex-wrap: wrap;
  align-items: center;
  gap: 0.45rem;
  list-style: none;
  margin: 0;
  padding: 0;
}}
.breadcrumb > ol > li {{
  display: inline-flex;
  align-items: center;
  gap: 0.45rem;
  margin: 0;
}}
.breadcrumb > ol > li + li::before {{
  content: "/" / "";
  color: var(--muted);
  opacity: 0.7;
}}
.breadcrumb > ol > li > a {{
  color: var(--accent);
  text-decoration: underline;
  text-underline-offset: 3px;
  border-radius: 4px;
}}
.breadcrumb > ol > li > a[aria-current="page"] {{
  color: var(--text);
  font-weight: 600;
  text-decoration: none;
}}
.breadcrumb > ol > li > a:focus-visible {{
  position: relative;
  z-index: 1;
  outline: 2px solid var(--accent);
  outline-offset: 2px;
}}
@media (forced-colors: active) {{
  .breadcrumb > ol > li > a[aria-current="page"] {{
    text-decoration: underline;
  }}
}}

/* Guide Cards Grid */
.guide-cards {{
  display: grid;
  grid-template-columns: repeat(auto-fit, minmax(260px, 1fr));
  gap: 18px;
}}
.guide-card {{
  display: flex;
  flex-direction: column;
  gap: 10px;
  padding: 22px;
  border-radius: var(--radius-md);
  background: var(--surface);
  border: 1px solid var(--border);
  box-shadow: var(--shadow-sm);
  transition: border-color 0.15s, transform 0.15s;
}}
.guide-card:hover {{
  border-color: var(--border-strong);
  transform: translateY(-2px);
}}
@media (prefers-reduced-motion: reduce) {{
  .guide-card {{ transition: border-color 0.15s; }}
  .guide-card:hover {{ transform: none; }}
}}
.guide-card-eyebrow {{
  font-size: 11.5px;
  font-weight: 700;
  letter-spacing: 0.08em;
  text-transform: uppercase;
  color: var(--accent);
  margin: 0;
}}
.guide-card h3 {{
  margin: 0;
  font-size: 18px;
  line-height: 1.3;
}}
.guide-card p {{
  margin: 0;
  font-size: 14.5px;
  color: var(--muted);
  flex: 1;
}}
.guide-card-link {{
  font-size: 14px;
  font-weight: 600;
  color: var(--accent);
  align-self: flex-start;
}}

/* Guide Lead & CTAs */
.guide-lead {{
  font-size: 17.5px;
  line-height: 1.6;
  color: var(--muted);
  margin: 0 0 22px;
  max-width: 72ch;
}}
.guide-cta-row {{
  display: flex;
  flex-wrap: wrap;
  gap: 10px;
  margin: 18px 0 28px;
}}
.guide-note {{
  font-size: 13.5px;
  color: var(--muted);
  margin-top: 12px;
}}

/* Responsive Data Table (@container stacked cards + sticky headers) */
.cmp-table-wrap {{
  overflow: auto;
  max-inline-size: 100%;
  max-block-size: min(680px, 78vh);
  container-type: inline-size;
  border: 1px solid var(--border);
  border-radius: var(--radius-md);
  background: var(--surface);
  box-shadow: var(--shadow-sm);
  margin: 18px 0;
}}
.cmp-table-wrap:focus-visible {{
  outline: 2px solid var(--accent);
  outline-offset: 2px;
}}
.cmp-table {{
  width: 100%;
  border-collapse: separate;
  border-spacing: 0;
  font-size: 14px;
  line-height: 1.5;
  text-align: start;
}}
.cmp-table caption {{
  caption-side: top;
  text-align: start;
  padding: 14px 16px 10px;
  font-size: 13.5px;
  font-weight: 600;
  color: var(--muted);
  border-bottom: 1px solid var(--border);
  background: var(--surface-raised);
}}
.cmp-table thead {{
  position: sticky;
  inset-block-start: 0;
  z-index: 2;
}}
.cmp-table thead th {{
  background: var(--bg-subtle);
  color: var(--text);
  font-weight: 700;
  padding: 12px 14px;
  border-bottom: 1px solid var(--border-strong);
  white-space: nowrap;
  text-align: start;
}}
.cmp-table thead th:nth-child(2) {{
  background: var(--accent-soft);
  color: var(--accent);
}}
.cmp-table tbody th {{
  position: sticky;
  inset-inline-start: 0;
  z-index: 1;
  background: var(--surface-raised);
  color: var(--text);
  font-weight: 600;
  padding: 12px 14px;
  border-bottom: 1px solid var(--border);
  border-inline-end: 1px solid var(--border);
  vertical-align: top;
  min-width: 145px;
  text-align: start;
}}
.cmp-table tbody td {{
  padding: 12px 14px;
  border-bottom: 1px solid var(--border);
  vertical-align: top;
  color: var(--text);
  min-width: 170px;
}}
.cmp-table tbody td:nth-child(2) {{
  background: light-dark(rgba(79, 70, 229, 0.045), rgba(129, 140, 248, 0.07));
  font-weight: 500;
}}
.cmp-table tbody tr:last-child th,
.cmp-table tbody tr:last-child td {{
  border-bottom: 0;
}}
@container (width < 680px) {{
  .cmp-table-wrap {{
    max-block-size: none;
    overflow: visible;
    border: 0;
    background: transparent;
    box-shadow: none;
  }}
  .cmp-table,
  .cmp-table thead,
  .cmp-table tbody,
  .cmp-table tr,
  .cmp-table th,
  .cmp-table td {{
    display: block;
    min-width: 0;
  }}
  .cmp-table caption {{
    border: 1px solid var(--border);
    border-radius: var(--radius-sm);
    margin-bottom: 12px;
  }}
  .cmp-table thead {{
    display: none;
  }}
  .cmp-table tbody tr {{
    margin-block-end: 14px;
    border: 1px solid var(--border);
    border-radius: var(--radius-md);
    overflow: hidden;
    background: var(--surface);
    box-shadow: var(--shadow-sm);
  }}
  .cmp-table tbody th {{
    position: sticky;
    inset-block-start: 0;
    z-index: 2;
    border-inline-end: 0;
    border-bottom: 1px solid var(--border);
    background: var(--bg-subtle);
  }}
  .cmp-table tbody td {{
    border-bottom: 1px solid var(--border);
  }}
  .cmp-table tbody td::before {{
    display: block;
    font-size: 12px;
    font-weight: 700;
    color: var(--muted);
    margin-bottom: 3px;
  }}
  .cmp-table tbody td:nth-child(2)::before {{
    content: var(--col-2);
    color: var(--accent);
  }}
  .cmp-table tbody td:nth-child(3)::before {{ content: var(--col-3); }}
  .cmp-table tbody td:nth-child(4)::before {{ content: var(--col-4); }}
  .cmp-table tbody td:nth-child(5)::before {{ content: var(--col-5); }}
  .cmp-table tbody td:nth-child(6)::before {{ content: var(--col-6); }}
}}

/* Accessible Native FAQ Accordion */
.faq-header {{
  display: flex;
  flex-wrap: wrap;
  align-items: center;
  justify-content: space-between;
  gap: 12px;
  margin-bottom: 16px;
}}
.faq-header h2 {{
  margin: 0 !important;
}}
.faq-toggle-all {{
  display: inline-flex;
  align-items: center;
  padding: 6px 12px;
  min-block-size: 32px;
  border-radius: 999px;
  border: 1px solid var(--border-strong);
  background: var(--surface);
  color: var(--text);
  font-size: 13px;
  font-weight: 600;
  cursor: pointer;
}}
.faq-toggle-all:hover {{
  background: var(--bg-subtle);
}}
.faq-toggle-all[aria-expanded="true"] .label-expand,
.faq-toggle-all[aria-expanded="false"] .label-collapse {{
  display: none;
}}
.faq-accordion details {{
  background: var(--surface);
  border: 1px solid var(--border);
  border-radius: var(--radius-sm);
  margin-bottom: 10px;
  overflow: hidden;
}}
.faq-accordion details > summary {{
  list-style: none;
  display: flex;
  align-items: center;
  gap: 0.65rem;
  padding: 14px 16px;
  font-weight: 600;
  font-size: 15.5px;
  cursor: pointer;
  user-select: none;
}}
.faq-accordion details > summary::-webkit-details-marker {{
  display: none;
}}
.faq-accordion details > summary::before {{
  content: "";
  inline-size: 1em;
  block-size: 1em;
  flex-shrink: 0;
  background-color: var(--accent);
  mask: url("data:image/svg+xml,%3Csvg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 24 24' fill='none' stroke='%23000' stroke-width='2.5' stroke-linecap='round' stroke-linejoin='round'%3E%3Cpath d='M6 9l6 6 6-6'/%3E%3C/svg%3E") no-repeat center / contain;
  -webkit-mask: url("data:image/svg+xml,%3Csvg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 24 24' fill='none' stroke='%23000' stroke-width='2.5' stroke-linecap='round' stroke-linejoin='round'%3E%3Cpath d='M6 9l6 6 6-6'/%3E%3C/svg%3E") no-repeat center / contain;
  rotate: -90deg;
}}
.faq-accordion details > summary:dir(rtl)::before {{
  rotate: 90deg;
}}
.faq-accordion details[open] > summary::before {{
  rotate: 0deg;
}}
.faq-accordion details > summary:hover {{
  background: var(--bg-subtle);
}}
.faq-accordion details::details-content {{
  interpolate-size: allow-keywords;
  overflow: clip;
  contain: layout;
}}
.faq-accordion details:not([open])::details-content {{
  block-size: 0;
}}
.faq-accordion .faq-answer {{
  margin: 0;
  padding: 0 16px 15px 40px;
  color: var(--muted);
  font-size: 15px;
  line-height: 1.65;
}}
.faq-accordion .faq-answer:dir(rtl) {{
  padding: 0 40px 15px 16px;
}}
@media (prefers-reduced-motion: no-preference) {{
  .faq-accordion details > summary::before {{
    transition: rotate 0.2s ease;
  }}
  .faq-accordion details::details-content {{
    transition: block-size 0.25s ease, content-visibility 0.25s ease, display 0.25s ease;
    transition-behavior: allow-discrete;
  }}
}}
@media (forced-colors: active) {{
  .faq-accordion details > summary::before {{
    forced-color-adjust: none;
    background-color: CanvasText;
  }}
}}

/* Guide Code Blocks (with accessible region + copyable reuse) */
.guide-cmds {{
  display: grid;
  gap: 14px;
  margin-top: 16px;
}}
.guide-cmd-label {{
  margin: 0 0 6px;
  font-size: 13.5px;
  font-weight: 600;
  color: var(--muted);
}}

/* Above-the-Fold All-Platform Visual Showcase */
body.page-home .hero {{
  padding: 10px 0 8px;
}}
.os-showcase {{
  margin-top: 26px;
  scroll-margin-top: 84px;
}}
.os-showcase-head {{
  display: flex;
  flex-wrap: wrap;
  align-items: flex-end;
  justify-content: space-between;
  gap: 8px 20px;
  margin-bottom: 18px;
}}
.os-showcase-head .section-title {{
  margin: 0;
}}
.os-showcase-head .section-lead {{
  font-size: 15.5px;
  margin: 4px 0 0;
  max-width: 68ch;
}}
.os-grid {{
  display: grid;
  grid-template-columns: repeat(3, minmax(0, 1fr));
  gap: 16px;
}}
@media (max-width: 960px) {{
  .os-grid {{ grid-template-columns: repeat(2, minmax(0, 1fr)); }}
}}
@media (max-width: 600px) {{
  .os-grid {{ grid-template-columns: minmax(0, 1fr); }}
}}
.os-card-link {{
  display: grid;
  text-decoration: none;
  color: inherit;
  border-radius: var(--radius-md);
}}
.os-card-link:hover {{
  text-decoration: none;
}}
.os-card-link:focus-visible {{
  outline: 2px solid var(--accent);
  outline-offset: 3px;
}}
.os-card {{
  container-type: inline-size;
  display: grid;
  grid-template-rows: auto auto 1fr;
  background: var(--surface);
  border: 1px solid var(--border);
  border-radius: var(--radius-md);
  overflow: hidden;
  box-shadow: var(--shadow-sm);
  transition: transform 0.16s ease, border-color 0.16s ease, box-shadow 0.16s ease;
}}
@supports (grid-template-rows: subgrid) {{
  .os-card-link {{
    grid-template-rows: subgrid;
    grid-row: span 3;
  }}
  .os-card {{
    grid-template-rows: subgrid;
    grid-row: span 3;
  }}
}}
.os-card-link:hover .os-card {{
  transform: translateY(-3px);
  border-color: var(--os-accent, var(--accent));
  box-shadow: var(--shadow-md);
}}
@media (prefers-reduced-motion: reduce) {{
  .os-card {{ transition: border-color 0.15s ease; }}
  .os-card-link:hover .os-card {{ transform: none; }}
}}
.os-card > img {{
  width: 100%;
  aspect-ratio: 16 / 10;
  object-fit: cover;
  object-position: top center;
  background: #0b111a;
  border-bottom: 1px solid var(--border);
}}
.os-card > header {{
  display: flex;
  flex-wrap: wrap;
  align-items: center;
  gap: 8px 10px;
  padding: 14px 16px 6px;
}}
.os-icon {{
  display: inline-flex;
  align-items: center;
  justify-content: center;
  width: 32px;
  height: 32px;
  flex: none;
  border-radius: 9px;
  background: var(--os-soft, var(--accent-soft));
  color: var(--os-accent, var(--accent));
}}
.os-icon svg {{
  width: 18px;
  height: 18px;
  flex: none;
}}
.os-card > header h3 {{
  margin: 0;
  font-size: 16.5px;
  line-height: 1.25;
  color: var(--text);
}}
.os-badge {{
  margin-inline-start: auto;
  padding: 3px 9px;
  border-radius: 999px;
  font-size: 11.5px;
  font-weight: 700;
  white-space: nowrap;
  background: var(--os-soft, var(--accent-soft));
  color: var(--os-accent, var(--accent));
}}
.os-card > p {{
  margin: 0;
  padding: 4px 16px 15px;
  font-size: 13.5px;
  line-height: 1.5;
  color: var(--muted);
}}
@container (width < 270px) {{
  .os-badge {{
    margin-inline-start: 0;
  }}
}}

/* Platform Accent Palettes (>= 3:1 contrast in light & dark) */
.os-macos {{
  --os-accent: light-dark(#3730a3, #a5b4fc);
  --os-soft: light-dark(rgba(79, 70, 229, 0.12), rgba(129, 140, 248, 0.18));
}}
.os-linux {{
  --os-accent: light-dark(#b45309, #fbbf24);
  --os-soft: light-dark(rgba(217, 119, 6, 0.12), rgba(251, 191, 36, 0.16));
}}
.os-windows {{
  --os-accent: light-dark(#0369a1, #38bdf8);
  --os-soft: light-dark(rgba(2, 132, 199, 0.12), rgba(56, 189, 248, 0.16));
}}
.os-terminal {{
  --os-accent: light-dark(#15803d, #4ade80);
  --os-soft: light-dark(rgba(21, 128, 61, 0.12), rgba(74, 222, 128, 0.16));
}}
.os-web {{
  --os-accent: light-dark(#0e7490, #22d3ee);
  --os-soft: light-dark(rgba(8, 145, 178, 0.12), rgba(34, 211, 238, 0.16));
}}
.os-mobile {{
  --os-accent: light-dark(#6d28d9, #c4b5fd);
  --os-soft: light-dark(rgba(124, 58, 237, 0.12), rgba(196, 181, 253, 0.16));
}}

/* Compact All-Platform Pill Strip on Guide Pages */
.os-pill-strip {{
  display: flex;
  flex-wrap: wrap;
  gap: 8px;
  list-style: none;
  margin: 0 0 18px;
  padding: 0;
}}
.os-pill-strip li {{
  margin: 0;
}}
.os-pill {{
  display: inline-flex;
  align-items: center;
  gap: 7px;
  padding: 6px 12px;
  border-radius: 999px;
  font-size: 13px;
  font-weight: 600;
  background: var(--os-soft, var(--surface));
  color: var(--os-accent, var(--text));
  border: 1px solid var(--border);
  text-decoration: none;
}}
.os-pill:hover {{
  text-decoration: none;
  border-color: var(--os-accent, var(--accent));
}}
.os-pill svg {{
  width: 15px;
  height: 15px;
  flex: none;
}}
@media (forced-colors: active) {{
  .os-card, .os-pill {{ border: 1px solid CanvasText; }}
}}
{SEO_CSS_END}
"""

SEO_JS_START = '// === DESKPORT-SEO-ACCORDION-START ==='
SEO_JS_END = '// === DESKPORT-SEO-ACCORDION-END ==='
SEO_JS = f"""{SEO_JS_START}
  // Accordion Expand/Collapse All via Invoker Commands (--toggle-all) with click fallback
  function toggleAccordionAll(button, accordion) {{
    if (!button || !accordion) return;
    const expand = button.getAttribute('aria-expanded') !== 'true';
    accordion.querySelectorAll(':scope > details').forEach((d) => {{ d.open = expand; }});
    button.setAttribute('aria-expanded', String(expand));
  }}

  if (Object.hasOwn(HTMLButtonElement.prototype, 'commandForElement')) {{
    document.addEventListener('command', (event) => {{
      if (event.command !== '--toggle-all') return;
      toggleAccordionAll(event.source, event.target);
    }}, true);
  }} else {{
    document.addEventListener('click', (event) => {{
      const btn = event.target.closest('button[command="--toggle-all"]');
      if (!btn) return;
      const accordion = document.getElementById(btn.getAttribute('commandfor'));
      toggleAccordionAll(btn, accordion);
    }});
  }}

  document.addEventListener('toggle', (event) => {{
    if (!(event.target instanceof HTMLDetailsElement)) return;
    if (!event.target.matches('.faq-accordion > details')) return;
    const accordion = event.target.parentElement;
    const btn = accordion?.querySelector('button[command="--toggle-all"]');
    if (!btn) return;
    const items = accordion.querySelectorAll(':scope > details');
    const allOpen = Array.prototype.every.call(items, (d) => d.open);
    btn.setAttribute('aria-expanded', String(allOpen));
  }}, true);
{SEO_JS_END}"""


def hreflang(directory):
    return directory or 'en'


def page_url(directory, name):
    folder = f'{directory}/' if directory else ''
    return BASE_URL + folder + ('' if name == 'index.html' else name)


def relative(source, target, name):
    if source == target:
        return name
    return ('../' if source else '') + (f'{target}/' if target else '') + name


def load_i18n():
    data = {}
    for directory, (code, _, _) in LANGUAGE_INFO.items():
        path = I18N_DIR / f'{code}.json'
        if not path.is_file():
            raise SystemExit(f'Missing translation file: {path}')
        data[directory] = json.loads(path.read_text(encoding='utf-8'))
    return data


def upsert_block(text, start_marker, end_marker, block, insert_before=None):
    pattern = re.compile(re.escape(start_marker) + r'.*?' + re.escape(end_marker), re.S)
    if pattern.search(text):
        return pattern.sub(lambda _: block, text, count=1)
    if insert_before:
        idx = text.rfind(insert_before)
        if idx != -1:
            return text[:idx] + block + '\n' + text[idx:]
    return text.rstrip() + '\n\n' + block + '\n'


def switch_item(directory, other, name):
    code = hreflang(other)
    current = ' aria-current="true"' if other == directory else ''
    remember = f"try{{localStorage.setItem('deskport-lang','{code}')}}catch(e){{}}"
    return (f'<li><a href="{relative(directory, other, name)}" hreflang="{code}" lang="{code}"'
            f'{current} onclick="{remember}">{LANGUAGE_INFO[other][2]}</a></li>')


def sync_languages(page, directory, name):
    direction = ' dir="rtl"' if directory in RTL else ''
    page = re.sub(r'<html[^>]*>', f'<html lang="{hreflang(directory)}"{direction}>', page, count=1)
    url = page_url(directory, name)
    page = re.sub(r'(<meta property="og:url" content=")[^"]*', rf'\g<1>{url}', page, count=1)
    page = re.sub(r'(<link rel="canonical" href=")[^"]*', rf'\g<1>{url}', page, count=1)
    page = re.sub(r'<meta property="og:locale:alternate" content="[^"]*">', '', page)
    others = ''.join(f'<meta property="og:locale:alternate" content="{info[1]}">'
                     for other, info in LANGUAGE_INFO.items() if other != directory)
    page = re.sub(r'(<meta property="og:locale" content=")[^"]*(">)',
                  lambda m: m.group(1) + LANGUAGE_INFO[directory][1] + m.group(2) + others,
                  page, count=1)
    page = re.sub(r'<link rel="alternate" hreflang="[^"]*" href="[^"]*">', '', page)
    alternates = ''.join(f'<link rel="alternate" hreflang="{hreflang(other)}" href="{page_url(other, name)}">'
                         for other in LANGUAGE_INFO)
    alternates += f'<link rel="alternate" hreflang="x-default" href="{page_url("", name)}">'
    page = re.sub(r'<link rel="canonical" href="[^"]*">', lambda m: m.group(0) + alternates,
                  page, count=1)
    detected = '[' + ','.join(f"'{other}'" for other in LANGUAGE_INFO if other) + ']'
    page = re.sub(r'<script>\(function\(\)\{try\{var q=location\.search.*?</script>',
                  lambda _: AUTO_DETECT % detected, page, count=1, flags=re.S)
    items = ''.join(switch_item(directory, other, name) for other in LANGUAGE_INFO)
    page = re.sub(r'(<details class="lang-switch">.*?<span>)[^<]*(</span></summary>)<ul>.*?</ul>',
                  lambda m: m.group(1) + LANGUAGE_INFO[directory][2] + m.group(2) + f'<ul>{items}</ul>',
                  page, count=1, flags=re.S)
    prefix = '../' if directory else ''
    preload = (
        f'<link rel="preload" data-deskport-font="1" href="{prefix}assets/fonts/newsreader-latin.woff2" as="font" type="font/woff2" crossorigin>'
        f'<link rel="preload" data-deskport-font="1" href="{prefix}assets/fonts/plus-jakarta-sans-latin.woff2" as="font" type="font/woff2" crossorigin>'
    )
    page = re.sub(r'<link rel="preload" data-deskport-font="1"[^>]*>', '', page)
    page = re.sub(r'(<link rel="stylesheet" href="[^"]*style\.css">)', lambda m: preload + m.group(1), page, count=1)
    return page


def upsert_compare_nav(page, label, current=False):
    nav = re.search(r'<nav[^>]*>.*?</nav>', page, re.S)
    assert nav, 'page has no main navigation'
    nav_html = nav.group(0)
    nav_html = re.sub(r'<a href="vs-moonlight-sunshine\.html"[^>]*>[^<]*</a>', '', nav_html)
    attr = ' aria-current="page"' if current else ''
    link = f'<a href="vs-moonlight-sunshine.html"{attr}>{html.escape(label)}</a>'
    # Insert right after the DeskPort home link
    nav_html, count = re.subn(
        r'(<a href="index\.html"[^>]*>[^<]*</a>)',
        lambda m: m.group(1) + link,
        nav_html,
        count=1,
    )
    assert count == 1, 'nav missing index.html link'
    return page[:nav.start()] + nav_html + page[nav.end():]


def json_ld_script(objects):
    payload = json.dumps(objects, ensure_ascii=False, separators=(',', ':')).replace('</', '<\\/')
    return f'<script type="application/ld+json" data-deskport-seo="ld">{payload}</script>'


def upsert_json_ld(page, objects):
    script = json_ld_script(objects)
    pattern = re.compile(r'<script type="application/ld\+json" data-deskport-seo="ld">.*?</script>', re.S)
    if pattern.search(page):
        return pattern.sub(lambda _: script, page, count=1)
    return page.replace('</head>', script + '</head>', 1)


def software_app_ld(url, desc, lang_code):
    return {
        '@context': 'https://schema.org',
        '@type': 'SoftwareApplication',
        'name': 'DeskPort',
        'alternateName': 'DeskPort Remote Desktop',
        'applicationCategory': 'UtilitiesApplication',
        'operatingSystem': 'macOS, Linux, Windows, iOS, iPadOS, Android',
        'softwareVersion': '2.9.8',
        'url': url,
        'downloadUrl': 'https://github.com/keithxc/deskport/releases/latest',
        'codeRepository': 'https://github.com/keithxc/deskport',
        'license': 'https://github.com/keithxc/deskport/blob/main/LICENSE',
        'inLanguage': lang_code,
        'description': desc,
        'offers': {
            '@type': 'Offer',
            'price': '0',
            'priceCurrency': 'USD',
            'description': 'Free open-source desktop app, terminal TUI and HTTPS browser access; native mobile apps sold separately.',
        },
        'featureList': [
            'Bundled remote desktop viewer and patched Sunshine host in one app',
            'Native adaptive virtual displays up to 5K HiDPI on macOS Apple Silicon, Linux Wayland (KWin, Mutter, Hyprland) and Windows',
            'Zero-install terminal TUI over SSH (Kitty Graphics, Sixel, 24-bit half-blocks)',
            'Built-in HTTPS WebRTC browser access on port 48992 with Tailscale zero-code login and TOTP',
            'Direct LAN and private VPN connections with zero cloud accounts or relay servers',
        ],
    }


def faq_ld(faqs):
    return {
        '@context': 'https://schema.org',
        '@type': 'FAQPage',
        'mainEntity': [
            {
                '@type': 'Question',
                'name': item['q'],
                'acceptedAnswer': {
                    '@type': 'Answer',
                    'text': item['a'],
                },
            }
            for item in faqs
        ],
    }


def breadcrumb_ld(home_url, home_name, current_url, current_name):
    return {
        '@context': 'https://schema.org',
        '@type': 'BreadcrumbList',
        'itemListElement': [
            {'@type': 'ListItem', 'position': 1, 'name': home_name, 'item': home_url},
            {'@type': 'ListItem', 'position': 2, 'name': current_name, 'item': current_url},
        ],
    }


def render_faq_section(section_id, heading_id, ui, faqs, wrapper_class='section-block'):
    items = '\n'.join(
        f'  <details>\n'
        f'    <summary>{html.escape(f["q"])}</summary>\n'
        f'    <p class="faq-answer">{html.escape(f["a"])}</p>\n'
        f'  </details>'
        for f in faqs
    )
    classes = f'{wrapper_class} faq-accordion'.strip()
    return (
        f'<section id="{section_id}" class="{classes}" aria-labelledby="{heading_id}">\n'
        f'  <div class="faq-header">\n'
        f'    <h2 id="{heading_id}">{html.escape(ui["faq_heading"])}</h2>\n'
        f'    <button type="button" class="faq-toggle-all" commandfor="{section_id}" command="--toggle-all" aria-expanded="false">'
        f'<span class="label-expand">{html.escape(ui["expand_all"])}</span>'
        f'<span class="label-collapse">{html.escape(ui["collapse_all"])}</span></button>\n'
        f'  </div>\n'
        f'{items}\n'
        f'</section>'
    )


def render_responsive_table(cap_id, caption, cols, rows):
    col_vars = ';'.join(
        f"--col-{idx}:'{html.escape(c, quote=True).replace(chr(39), '')}'"
        for idx, c in enumerate(cols, start=1)
    )
    head_cells = ''.join(f'<th scope="col">{html.escape(c)}</th>' for c in cols)
    body_rows = []
    for row in rows:
        first = f'<th scope="row">{html.escape(row[0])}</th>'
        rest = ''.join(f'<td>{html.escape(cell)}</td>' for cell in row[1:])
        body_rows.append(f'<tr>{first}{rest}</tr>')
    return (
        f'<div class="cmp-table-wrap" tabindex="0" role="region" aria-labelledby="{cap_id}">\n'
        f'  <table class="cmp-table" style="{col_vars}">\n'
        f'    <caption id="{cap_id}">{html.escape(caption)}</caption>\n'
        f'    <thead><tr>{head_cells}</tr></thead>\n'
        f'    <tbody>\n      ' + '\n      '.join(body_rows) + '\n    </tbody>\n'
        f'  </table>\n'
        f'</div>'
    )


def render_breadcrumb(ui, current_href, current_label):
    return (
        f'<nav class="breadcrumb" aria-label="{html.escape(ui["breadcrumb_aria"], quote=True)}">'
        f'<ol>'
        f'<li><a href="index.html">{html.escape(ui["home"])}</a></li>'
        f'<li><a href="{current_href}" aria-current="page">{html.escape(current_label)}</a></li>'
        f'</ol></nav>'
    )


def render_cta_row(ui):
    return (
        f'<div class="guide-cta-row">'
        f'<a class="btn btn-primary" href="https://github.com/keithxc/deskport/releases/latest">{html.escape(ui["cta_download"])}</a>'
        f'<a class="btn btn-secondary" href="https://github.com/keithxc/deskport">{html.escape(ui["cta_github"])}</a>'
        f'<a class="btn btn-secondary" href="support.html">{html.escape(ui["cta_setup"])}</a>'
        f'<a class="btn btn-ghost" href="https://apps.apple.com/app/deskport/id6812389978">{html.escape(ui["cta_ios"])}</a>'
        f'<a class="btn btn-ghost" href="https://github.com/keithxc/deskport/releases/download/v2.9.8/DeskPort-2.9.8-76.apk">{html.escape(ui["cta_android"])}</a>'
        f'</div>'
    )


def render_other_guides(ui, cards, current_slug):
    others = [c for c in cards if c['slug'] != current_slug]
    items = '\n'.join(
        f'  <article class="guide-card">'
        f'<p class="guide-card-eyebrow">{html.escape(c["eyebrow"])}</p>'
        f'<h3>{html.escape(c["title"])}</h3>'
        f'<p>{html.escape(c["desc"])}</p>'
        f'<a class="guide-card-link" href="{c["slug"]}">{html.escape(c["cta"])}</a>'
        f'</article>'
        for c in others
    )
    return (
        f'<section aria-labelledby="other-guides-heading">\n'
        f'  <h2 id="other-guides-heading">{html.escape(ui["other_guides"])}</h2>\n'
        f'  <div class="guide-cards">\n{items}\n  </div>\n'
        f'</section>'
    )


def render_copy_cmd(cmd_id, label_id, label, command, ui):
    copy_svg = (
        '<svg class="icon-copy" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" '
        'stroke-linecap="round" stroke-linejoin="round" aria-hidden="true">'
        '<rect x="9" y="9" width="13" height="13" rx="2"/>'
        '<path d="M5 15H4a2 2 0 0 1-2-2V4a2 2 0 0 1 2-2h9a2 2 0 0 1 2 2v1"/></svg>'
        '<svg class="icon-check" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2.2" '
        'stroke-linecap="round" stroke-linejoin="round" aria-hidden="true"><path d="M20 6 9 17l-5-5"/></svg>'
    )
    aria = html.escape(f'{ui["copy"]}: {label}', quote=True)
    return (
        f'<div>'
        f'<p class="guide-cmd-label" id="{label_id}">{html.escape(label)}</p>'
        f'<div class="copyable"><span class="copy">'
        f'<button type="button" class="copy-button" command="--copy" commandfor="{cmd_id}" '
        f'aria-label="{aria}" data-copied-label="{html.escape(ui["copied"], quote=True)}" '
        f'data-failed-label="{html.escape(ui["copy_failed"], quote=True)}">{copy_svg}</button>'
        f'<span class="tip" role="status"></span></span>'
        f'<pre role="region" aria-labelledby="{label_id}" tabindex="0"><code id="{cmd_id}">{html.escape(command)}</code></pre>'
        f'</div></div>'
    )


def build_guide_page(shell, directory, page_name, title, desc, body_html, ld_objects, nav_compare_label):
    nav_m = re.search(r'<nav[^>]*>.*?</nav>', shell, re.S)
    assert nav_m, 'shell missing nav'
    head, tail = shell[:nav_m.start()], shell[nav_m.end():]
    head = head.replace('support.html', page_name)
    head = re.sub(r'<title>[^<]*</title>', f'<title>{html.escape(title)}</title>', head, count=1)
    head = re.sub(r'(<meta property="og:title" content=")[^"]*', rf'\g<1>{html.escape(title, quote=True)}', head, count=1)
    for attr in ('name="description"', 'property="og:description"'):
        head = re.sub(rf'(<meta {attr} content=")[^"]*', rf'\g<1>{html.escape(desc, quote=True)}', head, count=1)
    head = head.replace('<body class="page-doc">', '<body class="page-doc page-guide">', 1)

    nav_html = nav_m.group(0)
    links, switcher = nav_html.split('<details', 1)
    # Remove any current state from support.html
    links = links.replace(' aria-current="page"', '')
    links = upsert_compare_nav(links + '</nav>', nav_compare_label, current=(page_name == 'vs-moonlight-sunshine.html'))[:-len('</nav>')]
    switcher = switcher.replace('support.html', page_name)

    main_m = re.search(r'<main>.*?</main>', tail, re.S)
    assert main_m, 'shell missing main'
    footer = tail[main_m.end():]
    footer = re.sub(r'(<footer>DeskPort) · \d{4}-\d{2}-\d{2} ·', rf'\1 · {LASTMOD} ·', footer, count=1)
    page = (
        head + links + '<details' + switcher + tail[:main_m.start()]
        + f'<main>\n{body_html}\n</main>' + footer
    )
    page = sync_languages(page, directory, page_name)
    page = upsert_json_ld(page, ld_objects)
    return page


OS_POSTERS = {
    'macos': 'assets/media/desktop-hub-mm4-poster.webp',
    'linux': 'assets/media/desktop-adaptive-wmn-poster.webp',
    'windows': 'assets/media/web-win11-tailscale-poster.webp',
    'terminal': 'assets/media/terminal-tui-wmnw-poster.webp',
    'web': 'assets/media/web-browser-access-poster.webp',
    'mobile': 'assets/media/s24-macos-landscape-poster.webp',
}

OS_ICONS = {
    'macos': (
        '<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" '
        'stroke-linecap="round" stroke-linejoin="round" aria-hidden="true">'
        '<rect x="2" y="3" width="20" height="14" rx="2"/><path d="M8 21h8m-4-4v4"/></svg>'
    ),
    'linux': (
        '<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" '
        'stroke-linecap="round" stroke-linejoin="round" aria-hidden="true">'
        '<path d="M12 2 2 7l10 5 10-5-10-5Z"/><path d="m2 17 10 5 10-5"/><path d="m2 12 10 5 10-5"/></svg>'
    ),
    'windows': (
        '<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" '
        'stroke-linecap="round" stroke-linejoin="round" aria-hidden="true">'
        '<rect x="3" y="3" width="8" height="8" rx="1"/><rect x="13" y="3" width="8" height="8" rx="1"/>'
        '<rect x="3" y="13" width="8" height="8" rx="1"/><rect x="13" y="13" width="8" height="8" rx="1"/></svg>'
    ),
    'terminal': (
        '<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" '
        'stroke-linecap="round" stroke-linejoin="round" aria-hidden="true">'
        '<rect x="2" y="4" width="20" height="16" rx="2"/><path d="m6 9 4 3-4 3m6 0h5"/></svg>'
    ),
    'web': (
        '<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" '
        'stroke-linecap="round" stroke-linejoin="round" aria-hidden="true">'
        '<circle cx="12" cy="12" r="10"/><path d="M2 12h20M12 2a15 15 0 0 1 0 20M12 2a15 15 0 0 0 0 20"/></svg>'
    ),
    'mobile': (
        '<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" '
        'stroke-linecap="round" stroke-linejoin="round" aria-hidden="true">'
        '<rect x="3" y="4" width="12" height="16" rx="2"/><rect x="15" y="9" width="6" height="11" rx="1.5"/>'
        '<path d="M9 17h.01M18 17h.01"/></svg>'
    ),
}


def render_os_showcase(directory, d):
    sc = d['showcase']
    prefix = '../' if directory else ''
    cards = []
    for idx, card in enumerate(sc['cards']):
        cid = card['id']
        img_src = prefix + OS_POSTERS[cid]
        alt = html.escape(f'DeskPort {card["name"]} — {card["desc"]}', quote=True)
        priority = ' fetchpriority="high"' if idx < 3 else ' loading="lazy"'
        cards.append(
            f'    <a class="os-card-link" href="{card["href"]}">\n'
            f'      <article class="os-card os-{cid}">\n'
            f'        <img src="{img_src}" alt="{alt}" width="640" height="400"{priority} decoding="async">\n'
            f'        <header>'
            f'<span class="os-icon">{OS_ICONS[cid]}</span>'
            f'<h3>{html.escape(card["name"])}</h3>'
            f'<span class="os-badge">{html.escape(card["badge"])}</span>'
            f'</header>\n'
            f'        <p>{html.escape(card["desc"])}</p>\n'
            f'      </article>\n'
            f'    </a>'
        )
    return (
        '<!-- deskport-seo-os-start -->\n'
        '<section id="all-platforms" class="os-showcase" aria-labelledby="os-showcase-heading">\n'
        '  <div class="os-showcase-head">\n'
        '    <div>\n'
        f'      <p class="section-eyebrow">{html.escape(sc["eyebrow"])}</p>\n'
        f'      <h2 id="os-showcase-heading" class="section-title">{html.escape(sc["title"])}</h2>\n'
        f'      <p class="section-lead">{html.escape(sc["lead"])}</p>\n'
        '    </div>\n'
        '  </div>\n'
        '  <div class="os-grid">\n'
        + '\n'.join(cards)
        + '\n  </div>\n'
        '</section>\n'
        '<!-- deskport-seo-os-end -->'
    )


def render_os_pill_strip(d, href_target='index.html#all-platforms', extra_class=''):
    sc = d['showcase']
    items = ''.join(
        f'<li><a class="os-pill os-{c["id"]}" href="{href_target}">'
        f'{OS_ICONS[c["id"]]}<span>{html.escape(c["name"])}</span></a></li>'
        for c in sc['cards']
    )
    cls = f'os-pill-strip {extra_class}'.strip()
    return f'<ul class="{cls}" role="list" aria-label="{html.escape(sc["eyebrow"], quote=True)}">{items}</ul>'


def render_vs_body(d):
    ui = d['ui']
    vs = d['vs']
    points = ''.join(f'<li>{html.escape(p)}</li>' for p in vs['why_points'])
    sources = (
        '<p class="guide-note">' + html.escape(vs['sources_note']) + ' '
        '<a href="https://moonlight-stream.org/">Moonlight</a> · '
        '<a href="https://docs.lizardbyte.dev/projects/sunshine/latest/">Sunshine</a> · '
        '<a href="https://github.com/ClassicOldSong/Apollo">Apollo</a> · '
        '<a href="https://support.parsec.app/">Parsec</a> · '
        '<a href="https://rustdesk.com/docs/en/">RustDesk</a>.</p>'
    )
    return '\n'.join([
        render_breadcrumb(ui, 'vs-moonlight-sunshine.html', vs['breadcrumb']),
        f'<h1 id="content" tabindex="-1">{html.escape(vs["h1"])}</h1>',
        f'<p class="guide-lead">{html.escape(vs["lead"])}</p>',
        render_os_pill_strip(d),
        render_cta_row(ui),
        render_responsive_table('vs-table-cap', vs['table_caption'], vs['cols'], vs['rows']),
        sources,
        f'<section aria-labelledby="why-heading"><h2 id="why-heading">{html.escape(vs["why_heading"])}</h2><ul>{points}</ul></section>',
        f'<section aria-labelledby="coexist-heading"><h2 id="coexist-heading">{html.escape(vs["coexist_heading"])}</h2><p>{html.escape(vs["coexist_body"])}</p></section>',
        render_faq_section('vs-faq', 'vs-faq-heading', ui, vs['faqs'], wrapper_class=''),
        render_other_guides(ui, d['home']['cards'], 'vs-moonlight-sunshine.html'),
    ])


def render_vd_body(d):
    ui = d['ui']
    vd = d['vd']
    policies = ''.join(f'<li>{html.escape(p)}</li>' for p in vd['policies'])
    return '\n'.join([
        render_breadcrumb(ui, 'virtual-display.html', vd['breadcrumb']),
        f'<h1 id="content" tabindex="-1">{html.escape(vd["h1"])}</h1>',
        f'<p class="guide-lead">{html.escape(vd["lead"])}</p>',
        render_os_pill_strip(d),
        render_cta_row(ui),
        render_responsive_table('vd-table-cap', vd['table_caption'], vd['cols'], vd['rows']),
        f'<section aria-labelledby="policies-heading"><h2 id="policies-heading">{html.escape(vd["policies_heading"])}</h2><ul>{policies}</ul></section>',
        f'<section aria-labelledby="mobile-heading"><h2 id="mobile-heading">{html.escape(vd["mobile_heading"])}</h2><p>{html.escape(vd["mobile_body"])}</p></section>',
        f'<section aria-labelledby="limits-heading"><h2 id="limits-heading">{html.escape(vd["limits_heading"])}</h2><p>{html.escape(vd["limits_body"])}</p></section>',
        render_faq_section('vd-faq', 'vd-faq-heading', ui, vd['faqs'], wrapper_class=''),
        render_other_guides(ui, d['home']['cards'], 'virtual-display.html'),
    ])


def render_tb_body(d):
    ui = d['ui']
    tb = d['tb']
    tui_pts = ''.join(f'<li>{html.escape(p)}</li>' for p in tb['tui_points'])
    web_pts = ''.join(f'<li>{html.escape(p)}</li>' for p in tb['web_points'])
    cmds = '<div class="guide-cmds">' + ''.join([
        render_copy_cmd('g-cmd-host', 'g-lbl-host', ui['cmd_host'], 'deskport key', ui),
        render_copy_cmd('g-cmd-posix', 'g-lbl-posix', ui['cmd_posix'], 'curl -fsSL https://keithxc.github.io/deskport/connect.sh | sh -s -- dpk1.<KEY>', ui),
        render_copy_cmd('g-cmd-win', 'g-lbl-win', ui['cmd_win'], '& ([scriptblock]::Create((irm https://keithxc.github.io/deskport/connect.ps1))) dpk1.<KEY>', ui),
        render_copy_cmd('g-cmd-ssh', 'g-lbl-ssh', ui['cmd_ssh'], 'ssh user@host deskport key --raw | deskport connect - --data-saver', ui),
    ]) + '</div>'
    return '\n'.join([
        render_breadcrumb(ui, 'terminal-browser.html', tb['breadcrumb']),
        f'<h1 id="content" tabindex="-1">{html.escape(tb["h1"])}</h1>',
        f'<p class="guide-lead">{html.escape(tb["lead"])}</p>',
        render_os_pill_strip(d),
        render_cta_row(ui),
        f'<section aria-labelledby="tui-heading"><h2 id="tui-heading">{html.escape(tb["tui_heading"])}</h2><p>{html.escape(tb["tui_body"])}</p><ul>{tui_pts}</ul>{cmds}</section>',
        f'<section aria-labelledby="web-heading"><h2 id="web-heading">{html.escape(tb["web_heading"])}</h2><p>{html.escape(tb["web_body"])}</p><ul>{web_pts}</ul></section>',
        f'<section aria-labelledby="cli-heading"><h2 id="cli-heading">{html.escape(tb["cli_heading"])}</h2><p>{html.escape(tb["cli_body"])}</p></section>',
        render_faq_section('tb-faq', 'tb-faq-heading', ui, tb['faqs'], wrapper_class=''),
        render_other_guides(ui, d['home']['cards'], 'terminal-browser.html'),
    ])


def render_home_seo_block(d):
    ui = d['ui']
    home = d['home']
    cards_html = '\n'.join(
        f'    <article class="guide-card">\n'
        f'      <p class="guide-card-eyebrow">{html.escape(c["eyebrow"])}</p>\n'
        f'      <h3>{html.escape(c["title"])}</h3>\n'
        f'      <p>{html.escape(c["desc"])}</p>\n'
        f'      <a class="guide-card-link" href="{c["slug"]}">{html.escape(c["cta"])}</a>\n'
        f'    </article>'
        for c in home['cards']
    )
    return (
        '<!-- deskport-seo-home-start -->\n'
        '<section id="guides" class="section-block" aria-labelledby="guides-heading">\n'
        f'  <p class="section-eyebrow">{html.escape(home["guides_eyebrow"])}</p>\n'
        f'  <h2 id="guides-heading" class="section-title">{html.escape(home["guides_title"])}</h2>\n'
        f'  <p class="section-lead">{html.escape(home["guides_lead"])}</p>\n'
        f'  <div class="guide-cards">\n{cards_html}\n  </div>\n'
        '</section>\n\n'
        + render_faq_section('home-faq', 'home-faq-heading', ui, home['faqs'], wrapper_class='section-block')
        + '\n<!-- deskport-seo-home-end -->'
    )


def update_home_page(page, directory, d):
    home = d['home']
    ui = d['ui']
    sc = d['showcase']
    title = home['title']
    desc = home['desc']
    page = re.sub(r'<title>[^<]*</title>', f'<title>{html.escape(title)}</title>', page, count=1)
    page = re.sub(r'(<meta property="og:title" content=")[^"]*', rf'\g<1>{html.escape(title, quote=True)}', page, count=1)
    for attr in ('name="description"', 'property="og:description"'):
        page = re.sub(rf'(<meta {attr} content=")[^"]*', rf'\g<1>{html.escape(desc, quote=True)}', page, count=1)
    page = upsert_compare_nav(page, ui['nav_compare'], current=False)

    # Upgrade hero H1 across all 22 locales (removes outdated "on your iPad" headlines)
    page = re.sub(r'<h1>[^<]*</h1>', f'<h1>{html.escape(sc["hero_h1"])}</h1>', page, count=1)

    # Inject compact 6-platform icon strip directly inside the Hero above the CTA row
    hero_pills = '<!-- deskport-seo-hero-os-start -->\n    ' + render_os_pill_strip(d, href_target='#all-platforms') + '\n    <!-- deskport-seo-hero-os-end -->'
    hero_pills_pat = re.compile(r'<!-- deskport-seo-hero-os-start -->.*?<!-- deskport-seo-hero-os-end -->\s*', re.S)
    page = hero_pills_pat.sub('', page)
    page, pill_n = re.subn(
        r'(<div class="cta-row">)',
        lambda m: hero_pills + '\n    ' + m.group(1),
        page,
        count=1,
    )
    assert pill_n == 1, f'home page missing .cta-row ({directory or "en"})'

    # Ensure "View on GitHub" button appears right beside the Desktop Download CTA in the hero
    gh_btn = f'<a class="btn btn-secondary" data-deskport-gh="1" href="https://github.com/keithxc/deskport">{html.escape(ui["cta_github"])}</a>'
    gh_pat = re.compile(r'\s*<a class="btn btn-secondary" data-deskport-gh="1"[^>]*>[^<]*</a>')
    page = gh_pat.sub('', page)
    page, cta_n = re.subn(
        r'(<a class="btn btn-primary" href="https://github\.com/keithxc/deskport/releases/latest">[^<]*</a>)',
        lambda m: m.group(1) + '\n      ' + gh_btn,
        page,
        count=1,
    )
    assert cta_n == 1, f'home page missing primary download CTA ({directory or "en"})'

    # Inject prominent above-the-fold All-Platform visual showcase right after hero
    os_block = render_os_showcase(directory, d)
    os_pat = re.compile(r'<!-- deskport-seo-os-start -->.*?<!-- deskport-seo-os-end -->', re.S)
    if os_pat.search(page):
        page = os_pat.sub(lambda _: os_block, page, count=1)
    else:
        demos_anchor = '<section id="demos"'
        assert demos_anchor in page, f'home page missing #demos anchor ({directory or "en"})'
        page = page.replace(demos_anchor, os_block + '\n\n' + demos_anchor, 1)

    seo_block = render_home_seo_block(d)
    pattern = re.compile(r'<!-- deskport-seo-home-start -->.*?<!-- deskport-seo-home-end -->', re.S)
    if pattern.search(page):
        page = pattern.sub(lambda _: seo_block, page, count=1)
    else:
        anchor = '<section class="section-block" aria-labelledby="honest-heading">'
        assert anchor in page, f'home page missing honest-heading anchor ({directory or "en"})'
        page = page.replace(anchor, seo_block + '\n\n' + anchor, 1)
    page = re.sub(r'(<footer>DeskPort) · \d{4}-\d{2}-\d{2} ·', rf'\1 · {LASTMOD} ·', page, count=1)
    page = sync_languages(page, directory, 'index.html')
    ld = [
        software_app_ld(page_url(directory, 'index.html'), desc, hreflang(directory)),
        faq_ld(home['faqs']),
    ]
    page = upsert_json_ld(page, ld)
    return page


def write_sitemap(site):
    lines = [
        '<?xml version="1.0" encoding="UTF-8"?>',
        '<urlset xmlns="http://www.sitemaps.org/schemas/sitemap/0.9" '
        'xmlns:xhtml="http://www.w3.org/1999/xhtml">',
    ]
    priorities = {
        'index.html': '1.0',
        'vs-moonlight-sunshine.html': '0.9',
        'virtual-display.html': '0.9',
        'terminal-browser.html': '0.9',
        'support.html': '0.7',
        'manual.html': '0.7',
        'privacy.html': '0.4',
    }
    for name in ALL_PAGES:
        alt_links = [
            f'    <xhtml:link rel="alternate" hreflang="{hreflang(other)}" href="{page_url(other, name)}"/>'
            for other in LANGUAGE_INFO
        ]
        alt_links.append(f'    <xhtml:link rel="alternate" hreflang="x-default" href="{page_url("", name)}"/>')
        for directory in LANGUAGE_INFO:
            loc = page_url(directory, name)
            lines.append('  <url>')
            lines.append(f'    <loc>{loc}</loc>')
            lines.append(f'    <lastmod>{LASTMOD}</lastmod>')
            lines.append(f'    <priority>{priorities[name]}</priority>')
            lines.extend(alt_links)
            lines.append('  </url>')
    lines.append('</urlset>')
    (site / 'sitemap.xml').write_text('\n'.join(lines) + '\n', encoding='utf-8')


def write_robots(site):
    content = (
        'User-agent: *\n'
        'Allow: /\n\n'
        f'Sitemap: {BASE_URL}sitemap.xml\n'
    )
    (site / 'robots.txt').write_text(content, encoding='utf-8')


def write_llms_txt(site):
    locales_list = ', '.join(f'{hreflang(d)} ({page_url(d, "index.html")})' for d in LANGUAGE_INFO)
    content = f"""# DeskPort

> Low-latency open-source remote desktop host & viewer (macOS Apple Silicon, Linux x86_64, Windows x64/ARM64) derived from Moonlight Qt and patched Sunshine, with built-in adaptive virtual displays (up to 5K HiDPI), zero-install Terminal TUI (Kitty/Sixel/24-bit), built-in HTTPS WebRTC browser access, and native iPhone/iPad/Android clients. Zero cloud accounts, zero relay servers.

## Key Links
- Official website: {BASE_URL}
- Source & desktop releases (v2.9.8): https://github.com/keithxc/deskport
- DeskPort vs Moonlight + Sunshine, Apollo, Parsec & RustDesk: {BASE_URL}vs-moonlight-sunshine.html
- Adaptive Virtual Display guide (Headless Mac mini 5K, Linux Wayland, Windows): {BASE_URL}virtual-display.html
- Zero-Install Terminal TUI (SSH/Kitty/Sixel) & HTTPS WebRTC Browser Access: {BASE_URL}terminal-browser.html
- Setup & Support: {BASE_URL}support.html
- Offline Manual (22 languages): {BASE_URL}manual.html
- iPhone & iPad App Store: https://apps.apple.com/app/deskport/id6812389978
- Homebrew Cask (macOS): `brew install --cask keithxc/tap/deskport`
- Nix Flake (Linux): `nix run --refresh github:keithxc/deskport/v2.9.8`

## Positioning & Comparison Facts (verified {LASTMOD})
- **Relationship to Moonlight & Sunshine**: DeskPort is an independent derivative bundling viewer and patched Sunshine host in one desktop app. DeskPort uses its own device binding protocol (default port 48989) and is not compatible with stock Sunshine hosts or stock Moonlight clients. It installs cleanly alongside existing Moonlight/Sunshine setups without touching their settings.
- **Comparison to Apollo**: Apollo is a Windows-only Sunshine fork for virtual displays. DeskPort provides built-in adaptive virtual displays across macOS Apple Silicon (native Quartz up to 5K HiDPI), Linux Wayland (KDE KWin including KWin 6.8 fallback, GNOME Mutter, Hyprland) and Windows (x64 & ARM64 VDD), plus background session recall, browser access and terminal TUI.
- **Comparison to Parsec & RustDesk**: DeskPort has no cloud account, no subscription and no public relay server. Connections run directly over LAN or a user-controlled VPN such as Tailscale or WireGuard.
- **Zero-install client options**: Only the host needs DeskPort installed. Clients can connect inside a terminal via `deskport key` + `connect.sh`/`connect.ps1` (Kitty Graphics, Sixel, or 24-bit half-blocks, with SHA-256 verification) or via the host's built-in HTTPS WebRTC web server on port 48992 (Tailscale zero-code login or 30s TOTP).
- **Honest boundaries**: Linux Flatpak and Windows portable ZIP are viewer-only. Size/orientation changes briefly reconnect video. Optional login startup requires an active graphical login session and does not unlock FileVault. Desktop/TUI/Web are free open source under GPL-3.0 (+ No Claude on original DeskPort contributions); native mobile apps are closed-source paid apps distributed separately.

## Localized Editions (22 Languages)
{locales_list}
"""
    (site / 'llms.txt').write_text(content, encoding='utf-8')


def resolve_site(path):
    site = Path(path).expanduser().resolve()
    if site == ROOT or ROOT in site.parents:
        raise SystemExit('Use a gh-pages worktree outside the source checkout.')
    for directory in LANGUAGE_INFO:
        if not (site / directory / 'support.html').is_file():
            raise SystemExit(f'{site / directory / "support.html"} is missing; is this the gh-pages tree?')
    return site


def export(site):
    i18n = load_i18n()

    # 1. Update shared CSS & JS idempotently
    style_path = site / 'style.css'
    style_path.write_text(
        upsert_block(style_path.read_text(encoding='utf-8'), SEO_CSS_START, SEO_CSS_END, SEO_CSS),
        encoding='utf-8',
    )
    js_path = site / 'app.js'
    js_text = js_path.read_text(encoding='utf-8')
    js_path.write_text(
        upsert_block(js_text, SEO_JS_START, SEO_JS_END, SEO_JS, insert_before='})();'),
        encoding='utf-8',
    )

    written = 0
    for directory, d in i18n.items():
        folder = site / directory
        ui = d['ui']
        shell = (folder / 'support.html').read_text(encoding='utf-8')

        # 2. Update existing pages nav & index SEO/FAQ/JSON-LD
        idx_path = folder / 'index.html'
        idx_path.write_text(
            update_home_page(idx_path.read_text(encoding='utf-8'), directory, d),
            encoding='utf-8',
        )
        for existing in ('support.html', 'manual.html', 'privacy.html'):
            p = folder / existing
            if p.is_file():
                text = upsert_compare_nav(p.read_text(encoding='utf-8'), ui['nav_compare'], current=False)
                p.write_text(sync_languages(text, directory, existing), encoding='utf-8')

        # 3. Generate the 3 dedicated guide pages per language
        home_url = page_url(directory, 'index.html')
        lang_code = hreflang(directory)
        guide_specs = [
            (
                'vs-moonlight-sunshine.html',
                d['vs']['title'],
                d['vs']['desc'],
                d['vs']['breadcrumb'],
                render_vs_body(d),
                d['vs']['faqs'],
            ),
            (
                'virtual-display.html',
                d['vd']['title'],
                d['vd']['desc'],
                d['vd']['breadcrumb'],
                render_vd_body(d),
                d['vd']['faqs'],
            ),
            (
                'terminal-browser.html',
                d['tb']['title'],
                d['tb']['desc'],
                d['tb']['breadcrumb'],
                render_tb_body(d),
                d['tb']['faqs'],
            ),
        ]
        for page_name, title, desc, crumb, body_html, faqs in guide_specs:
            url = page_url(directory, page_name)
            ld = [
                breadcrumb_ld(home_url, ui['home'], url, crumb),
                software_app_ld(url, desc, lang_code),
                faq_ld(faqs),
            ]
            rendered = build_guide_page(
                shell, directory, page_name, title, desc, body_html, ld, ui['nav_compare']
            )
            (folder / page_name).write_text(rendered, encoding='utf-8')
            written += 1

    # 4. Write sitemap.xml, robots.txt, llms.txt
    write_sitemap(site)
    write_robots(site)
    write_llms_txt(site)
    return written


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument('--site', required=True, help='gh-pages worktree outside this checkout')
    args = parser.parse_args()
    count = export(resolve_site(args.site))
    print(f'PASS: updated 22 homepages + navs, generated {count} localized SEO guide pages, sitemap.xml, robots.txt and llms.txt')


if __name__ == '__main__':
    main()
