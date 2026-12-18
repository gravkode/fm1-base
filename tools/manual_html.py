#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
# Copyright (C) 2026 Charles Vestal (from fm1-ctl)
"""A firmware's Markdown (docs/MANUAL.md, site/landing.md) -> a page of its site. tools/make_site.py runs it.

  tools/manual_html.py IN.md OUT.html --name NAME [--repo URL] [--tagline TEXT] [--home] [--fragment]
                       [--lang uk --depth 2 --img-prefix ../] [--other LANG HREF LABEL]

--home: the site's front page (at the root; its title is the firmware's name), else the manual (in manual/).

A manual in another language (docs/MANUAL.uk.md, in manual/uk/): --lang its code (the page's own words: the header,
the contents, the labels), --depth how far below the site's root it is, --img-prefix before its images' paths (its
images are the English manual's, in manual/img). --other: a link in the header to the same manual in the other
language (its code, where it is, the link's text). The choice is kept (localStorage NAME-lang, as the front page
keeps it), and the English page, opened with the other language chosen (or, nothing chosen, among the browser's), goes
on to it.

--fragment writes the page without its <!doctype>/<html>/<head>/<body> wrapper (for hosts that
add their own); the default is a complete document that opens in any browser.

Handles what the manual uses: headings, paragraphs, **bold**, `code`, lists, tables, fenced
code, rules, and the contents list (linked to the sections by number)."""
import base64
import html
import json
import re
import sys
from pathlib import Path

SRC = Path(__file__).resolve().parents[1]
PART_COLOURS = {}                                     # a firmware may mark its parts with a swatch (X0X does)

CSS = """
/* paper and ink: warm white paper, ink-blue type, vermilion for what is played, mustard for asides; a shade of the
   paper for code and callouts (CTL-1's; a firmware may restyle its site) */
:root {
  --paper: #fbf8f1; --sheet: #efe9dc; --rule: #ddd4c2; --ink: #1e2b5a; --muted: #5d6585;
  --hot: #e5482e; --hot-t: #f8d3c9; --cool: #d9a21b; --cool-t: #f5e4b8;
  --hot-ink: #c23a22;                                 /* the vermilion as text: 4.5:1 on the paper */
  color-scheme: light;
}
body {
  background: var(--paper); color: var(--ink); margin: 0;
  font: 400 17px/1.6 "Helvetica Neue", Helvetica, Arial, sans-serif;
  padding-inline: 16px; padding-block: 32px 64px;
}
main { max-width: 46rem; margin: 0 auto; }
.page > .site { max-width: 46rem; margin-inline: auto; }
main:focus { outline: none; }
h1, h2, h3 { font-family: inherit; text-wrap: balance; line-height: 1.2; }
h1 { font-size: 2.2rem; font-weight: 700; margin: 0 0 .4rem; letter-spacing: .02em; }
h2 { font-size: 1.3rem; font-weight: 700; margin: 3rem 0 .8rem; padding-top: .8rem; border-top: 2px solid var(--ink); }
h2 .num { color: var(--hot); margin-right: .5em; font-variant-numeric: tabular-nums; }
h3 { font-size: 1.1rem; font-weight: 700; margin: 2rem 0 .5rem; }
p, li { max-width: 65ch; }
p { margin: 0 0 1rem; }
ul, ol { padding-left: 1.3rem; margin: 0 0 1rem; }
li { margin: .2rem 0; }
li::marker { color: var(--hot); }
strong { font-weight: 700; }
a { color: var(--ink); text-decoration-color: var(--hot); text-decoration-thickness: 2px; text-underline-offset: 3px; }
a:hover { background: var(--hot-t); }
:focus-visible { outline: 3px solid var(--hot-ink); outline-offset: 2px; }
.skip { position: absolute; left: 16px; top: -100px; background: var(--ink); color: var(--paper); padding: 8px 14px; border-radius: 0 0 6px 6px; z-index: 1; }
.skip:focus { top: 0; }
code, pre { font-family: ui-monospace, Menlo, Consolas, monospace; font-size: .86em; }
code { background: var(--sheet); padding: .08em .35em; border-radius: 3px; }
pre { background: var(--sheet); border-radius: 6px; padding: 14px 16px; overflow-x: auto; line-height: 1.45; margin: 0 0 1.2rem; }
pre code { background: none; padding: 0; font-size: inherit; }
hr { display: none; }
.table { overflow-x: auto; margin: 0 0 1.3rem; }
table { border-collapse: collapse; width: 100%; font-size: .95rem; font-variant-numeric: tabular-nums; }
th, td { text-align: left; vertical-align: top; padding: .45rem .7rem .45rem 0; border-bottom: 1px solid var(--rule); }
th { font-weight: 700; text-transform: uppercase; letter-spacing: .06em; font-size: .78rem; color: var(--muted); border-bottom: 2px solid var(--ink); }
td:first-child { white-space: nowrap; }
.lede { margin-bottom: 1.6rem; }
.status { background: var(--sheet); border-radius: 6px; padding: 12px 16px; }
.status p { margin: 0; }
.site { display: flex; flex-wrap: wrap; align-items: baseline; gap: .3rem 1.2rem; margin: 0 0 1.6rem; padding-bottom: .5rem; border-bottom: 2px solid var(--ink); }
.site .home { font-size: 1.1rem; font-weight: 700; letter-spacing: .04em; color: var(--ink); text-decoration: none; }
.site .home:hover { color: var(--hot-ink); background: none; }
.site nav { margin-left: auto; display: flex; flex-wrap: wrap; gap: .2rem 1rem; font-size: .92rem; }
.site nav a { color: var(--ink); text-underline-offset: 3px; }
.site nav a[aria-current] { text-decoration: none; color: var(--hot-ink); }
.site nav a.lang { font-weight: 700; letter-spacing: .06em; }
a.home { color: inherit; text-decoration: none; }
a.home:hover { background: none; color: var(--hot-ink); }
main > a.home { display: inline-block; font-size: .9rem; letter-spacing: .08em; text-transform: uppercase; color: var(--muted); margin: 0 0 .4rem; }
.callout { border-left: 4px solid var(--cool); background: var(--cool-t); padding: 10px 16px; margin: 0 0 1.2rem; max-width: 65ch; border-radius: 0 6px 6px 0; }
.callout p { margin: 0; }
details { background: var(--sheet); border-radius: 6px; padding: 0 16px; margin: 0 0 1.2rem; }
details > summary { cursor: pointer; padding: 10px 0; }
details[open] > summary { margin-bottom: .4rem; }
details > :last-child { margin-bottom: 1rem; }
.swatch { display: inline-block; width: .7em; height: .7em; margin-right: .4em; vertical-align: .02em; }
nav.contents ol { columns: 2 14rem; column-gap: 2rem; padding-left: 1.3rem; }
.figs { display: flex; flex-wrap: wrap; gap: 20px; margin: .4rem 0 1.6rem; }
figure { margin: 0; flex: 0 1 auto; }
figure img { display: block; max-width: 100%; height: auto; }
figure.shot img { width: 300px; image-rendering: pixelated; border-radius: 4px; box-shadow: 0 0 0 1px var(--rule); }
figure.wide { flex-basis: 100%; }
figure.wide img { width: 100%; }
figcaption { color: var(--muted); font-size: .88rem; margin-top: .4rem; max-width: 300px; }
figure.wide figcaption { max-width: none; }
nav.contents li { break-inside: avoid; }
@media (prefers-reduced-motion: no-preference) { html { scroll-behavior: smooth; } }
"""


def inline(t):
    t = html.escape(t, quote=False)
    t = re.sub(r"`([^`]+)`", r"<code>\1</code>", t)
    t = re.sub(r"\*\*([^*]+)\*\*", r"<strong>\1</strong>", t)
    t = re.sub(r"(?<![\w*])\*([^*\s][^*]*)\*(?![\w*])", r"<em>\1</em>", t)
    t = re.sub(r"\[([^\]]+)\]\(([^)\s]+)\)", lambda m: f'<a href="{m.group(2)}">{m.group(1)}</a>', t)
    for name, col in PART_COLOURS.items():          # a part named at the start of a table cell gets its swatch
        t = re.sub(rf"^<strong>{name}</strong>", f'<span class="swatch" style="background:{col}"></span><strong>{name}</strong>', t)
    return t


def slug(title):
    m = re.match(r"(\d+)\.", title)
    return f"s{m.group(1)}" if m else re.sub(r"[\W_]+", "-", title.lower()).strip("-")   # (letters of any script)


NAME, REPO, TAGLINE = "FM-1", "", ""                 # the firmware's (--name, --repo, --tagline)
HOME = False                                          # --home: the front page, at the site's root
LANG, DEPTH, IMG_PREFIX, OTHER = "en", None, "", None   # --lang, --depth, --img-prefix, --other (LANG, HREF, LABEL)
WORDS = {                                             # the page's own words, by --lang
    "en": {"manual": "Manual", "contents": "Contents", "emu": "Emulator", "install": "Install", "source": "Source",
           "skip": "Skip to content", "table": "Table", "command": "Command", "the_manual": "The manual",
           "for": "for {name}, a firmware for the M-VAVE FM-1."},
    "uk": {"manual": "Посібник", "contents": "Зміст", "emu": "Емулятор", "install": "Встановлення", "source": "Код",
           "skip": "До змісту", "table": "Таблиця", "command": "Команда", "the_manual": "Посібник",
           "for": "до {name}, прошивки для M-VAVE FM-1."},
}
W = lambda k: WORDS.get(LANG, WORDS["en"])[k]
IMG_BASE = SRC / "docs"                               # the Markdown's directory: its images are relative to it
EMBED = False                                         # --fragment: images as data URIs


def site_header(name=None):
    """the site's header: home (the firmware's name, or the title's spelling of it), then the pages; links relative
    to the page (the root, or manual/)"""
    up = "../" * (DEPTH if DEPTH is not None else 0 if HOME else 1)
    manual = up + "manual/" + ("" if LANG == "en" else LANG + "/")
    links = [(up + "emu/", W("emu"), False), (up + "install/", W("install"), False), (manual, W("manual"), not HOME)]
    if REPO:
        links.append((REPO, W("source"), False))
    current = ' aria-current="page"'
    nav = "".join(f'<a href="{h}"{current if here else ""}>{t}</a>' for h, t, here in links)
    if OTHER:                                       # the same page in the other language
        other, href, label = OTHER
        nav += f'<a class="lang" href="{href}" lang="{other}" hreflang="{other}" data-lang="{other}">{html.escape(label)}</a>'
    home = f'<a class="home" href="{up or "./"}"{current if HOME else ""}>{html.escape(name or NAME)}</a>'
    return f'<header class="site">{home}<nav>{nav}</nav></header>'



def png_width(path):
    """a PNG's width from its header (0: not a PNG, or not there)"""
    try:
        with open(path, "rb") as f:
            head = f.read(24)
    except OSError:
        return 0
    return int.from_bytes(head[16:20], "big") if head[:8] == b"\x89PNG\r\n\x1a\n" else 0


def figure(alt, src, caption=None):
    """![alt](src "caption"): the alt says what the picture shows (for a screen reader), the caption is the
    visible line under it; without a caption, the alt is both."""
    caption = caption or alt
    path = IMG_BASE / src
    if EMBED:
        mime = "image/svg+xml" if src.endswith(".svg") else "image/png"
        url = f"data:{mime};base64," + base64.b64encode(path.read_bytes()).decode()
    else:
        url = IMG_PREFIX + src
    cls = "wide" if src.endswith(".svg") or png_width(path) > 600 else "shot"   # (a drawing, not a screenshot: the
                                                                                # page's width, smooth)
    return (f'<figure class="{cls}"><img src="{url}" alt="{html.escape(alt)}" loading="lazy">'
            f"<figcaption>{inline(caption)}</figcaption></figure>")


def convert(md):
    lines = md.splitlines()
    out, i, contents, sections = [], 0, None, {}
    where = ""                                        # the section, to name a table or a command (each region its own name)
    plain = lambda t: re.sub(r"[*`]|^\d+\. ", "", t).strip()
    for ln in lines:                                  # section numbers -> ids, for the contents
        m = re.match(r"## (\d+)\. (.+)", ln)
        if m:
            sections[m.group(2).strip()] = f"s{m.group(1)}"
    while i < len(lines):
        ln = lines[i]
        if ln.startswith("```"):
            j = i + 1
            while j < len(lines) and not lines[j].startswith("```"):
                j += 1
            label = html.escape(f"{W('command')}{': ' + where if where else ''}", quote=True)
            out.append(f'<pre tabindex="0" role="region" aria-label="{label}"><code>' + html.escape("\n".join(lines[i + 1:j]), quote=False) + "</code></pre>")
            i = j + 1
            continue
        if ln.startswith("!["):                      # consecutive image lines: one row of figures
            figs = []
            while i < len(lines) and (lines[i].startswith("![") or (not lines[i].strip() and i + 1 < len(lines)
                                                                    and lines[i + 1].startswith("!["))):
                m = re.match(r'!\[(.*)\]\((\S+)(?:\s+"(.*)")?\)', lines[i])
                if m:
                    figs.append(figure(m.group(1), m.group(2), m.group(3)))
                i += 1
            out.append('<div class="figs">' + "".join(figs) + "</div>")
            continue
        if ln.strip().startswith("<details>"):          # a toggle: <details><summary>…</summary> … </details>
            m = re.match(r"\s*<details>\s*<summary>(.*)</summary>\s*$", ln)
            out.append(f"<details><summary>{inline(m.group(1)) if m else ''}</summary>")
            i += 1
            continue
        if ln.strip() == "</details>":
            out.append("</details>")
            i += 1
            continue
        if ln.startswith("> "):                           # a callout: the important bit
            para = []
            while i < len(lines) and lines[i].startswith(">"):
                para.append(lines[i][1:].strip())
                i += 1
            out.append(f'<div class="callout"><p>{inline(" ".join(para))}</p></div>')
            continue
        if ln.startswith("# "):                         # the title; the site's own a way home (the site's root)
            t = ln[2:].strip()
            if t.lower() == NAME.lower():               # the site's header (home, the other pages), then the title
                out.append(site_header(t))              # (TERYKONS in fm1.toml, Terykons in the manual: the manual's)
                out.append(f'<h1>{html.escape(NAME)}</h1>' if HOME else f'<h1>{W("manual")}</h1>')
            else:
                out.append(f'<a class="home" href="../">{NAME}</a>\n<h1>{inline(t)}</h1>')
        elif ln.startswith("## "):
            t = ln[3:].strip()
            where = plain(t)
            m = re.match(r"(\d+)\. (.+)", t)
            if t in ("Contents", W("contents")):
                contents = True
                out.append(f'<nav class="contents" aria-label="{W("contents")}"><h2 id="contents">{W("contents")}</h2>')
            elif m:
                out.append(f'<h2 id="s{m.group(1)}"><span class="num">{m.group(1)}</span>{inline(m.group(2))}</h2>')
            else:
                out.append(f'<h2 id="{slug(t)}">{inline(t)}</h2>')
        elif ln.startswith("### "):
            where = plain(ln[4:])
            out.append(f'<h3 id="{slug(ln[4:])}">{inline(ln[4:])}</h3>')
        elif ln.strip() == "---":
            if contents:
                out.append("</nav>")
                contents = None
            out.append("<hr>")
        elif ln.startswith("|"):
            rows = []
            while i < len(lines) and lines[i].startswith("|"):
                rows.append([c.strip() for c in lines[i].strip().strip("|").split("|")])
                i += 1
            head, body = rows[0], [r for r in rows[1:] if not set("".join(r)) <= set("-: ")]
            label = html.escape(f"{W('table')}{': ' + where if where else ''} ({', '.join(plain(c) for c in head)})", quote=True)
            out.append(f'<div class="table" tabindex="0" role="region" aria-label="{label}"><table><thead><tr>' + "".join(f"<th>{inline(c)}</th>" for c in head) +
                       "</tr></thead><tbody>" + "".join("<tr>" + "".join(f"<td>{inline(c)}</td>" for c in r) + "</tr>"
                                                         for r in body) + "</tbody></table></div>")
            continue
        elif re.match(r"(\d+\.|-) ", ln):
            ordered = ln[0].isdigit()
            items = []
            while i < len(lines) and (re.match(r"(\d+\.|-) ", lines[i]) or (lines[i].startswith("  ") and items)):
                if lines[i].startswith("  "):
                    items[-1] += " " + lines[i].strip()
                else:
                    items.append(re.sub(r"^(\d+\.|-) ", "", lines[i]))
                i += 1
            if contents:
                items = [f'<a href="#{sections.get(t.strip(), slug(t))}">{inline(t)}</a>' for t in items]
            else:
                items = [inline(t) for t in items]
            tag = "ol" if ordered else "ul"
            out.append(f"<{tag}>" + "".join(f"<li>{t}</li>" for t in items) + f"</{tag}>")
            continue
        elif ln.strip():
            para = [ln]
            while i + 1 < len(lines) and lines[i + 1].strip() and not re.match(r"(#|\||```|---|\d+\. |- |!\[|> |\s*</?details)", lines[i + 1]):
                i += 1
                para.append(lines[i])
            text = inline(" ".join(p.strip() for p in para))
            if text.startswith("<strong>Status.</strong>"):
                out.append(f'<div class="status"><p>{text}</p></div>')
            elif out and out[-1].startswith("<h1>"):
                out.append(f'<p class="lede">{text}</p>')
            else:
                out.append(f"<p>{text}</p>")
        i += 1
    return "\n".join(out)


def main():
    import argparse
    global EMBED, NAME, REPO, TAGLINE, HOME, IMG_BASE, LANG, DEPTH, IMG_PREFIX, OTHER
    ap = argparse.ArgumentParser()
    ap.add_argument("src", type=Path)
    ap.add_argument("dst", type=Path)
    ap.add_argument("--name", required=True)
    ap.add_argument("--repo", default="")
    ap.add_argument("--tagline", default="")
    ap.add_argument("--home", action="store_true")
    ap.add_argument("--fragment", action="store_true")
    ap.add_argument("--lang", default="en")              # (a language WORDS lacks: its words in English)
    ap.add_argument("--depth", type=int)
    ap.add_argument("--img-prefix", default="")
    ap.add_argument("--other", nargs=3, metavar=("LANG", "HREF", "LABEL"))
    a = ap.parse_args()
    NAME, REPO, TAGLINE, HOME, EMBED = a.name, a.repo, a.tagline, a.home, a.fragment
    LANG, DEPTH, IMG_PREFIX, OTHER = a.lang, a.depth, a.img_prefix, a.other
    fragment = a.fragment
    src, dst = a.src, a.dst
    IMG_BASE = src.parent
    md = src.read_text()
    h1 = re.search(r"^# (.+)$", md, re.M)
    mine = None                                       # (the manual's own spelling of the name)
    if HOME:
        title, what = (f"{NAME} · {TAGLINE}" if TAGLINE else NAME), f"{NAME}{', ' + TAGLINE if TAGLINE else ''}"
    else:
        mine = h1.group(1).strip() if h1 and h1.group(1).strip().lower() == NAME.lower() else None
        title, what = (f"{W('manual')} · {mine or NAME}", W("the_manual")) if not h1 or mine else (f"{NAME}: {h1.group(1)}", h1.group(1))
    body = convert(md)
    page = (f"<title>{html.escape(title)}</title>\n"
            f'<meta name="description" content="{html.escape(what)} {html.escape(W("for").format(name=mine or NAME))}">\n'
            f"<style>{CSS}</style>\n<main id=\"content\" tabindex=\"-1\">\n{body}\n</main>\n")
    if not fragment:
        head, _, rest = page.partition('<main id="content" tabindex="-1">')
        site = ""                                     # the site's header before <main>, a way past it first
        m = re.match(r'\s*(<header class="site">.*?</header>)\n', rest)
        if m:
            site, rest = m.group(1) + "\n", rest[m.end():]
        go, keep = "", ""
        if OTHER:                                     # (the language chosen: kept, and the English page goes on)
            key = json.dumps(NAME.lower() + "-lang")
            keep = ("<script>document.querySelectorAll('a[data-lang]').forEach(function (a) { a.addEventListener('click', "
                    f"function () {{ try {{ localStorage.setItem({key}, a.dataset.lang); }} catch (e) {{}} }}); }});</script>\n")
            if LANG == "en":
                other, href = json.dumps(OTHER[0]), json.dumps(OTHER[1])
                go = (f"<script>(function () {{ var l = null; try {{ l = localStorage.getItem({key}); }} catch (e) {{}}\n"
                      f"  if (!l) l = (navigator.languages || [navigator.language || '']).some(function (x) {{ "
                      f"return (x || '').toLowerCase().split('-')[0] === {other}; }}) ? {other} : 'en';\n"
                      f"  if (l === {other}) location.replace({href} + location.hash); }})();</script>\n")
        page = (f'<!doctype html>\n<html lang="{LANG}">\n<head>\n<meta charset="utf-8">\n'
                '<meta name="viewport" content="width=device-width, initial-scale=1">\n' + go + head +
                f'</head>\n<body>\n<a class="skip" href="#content">{W("skip")}</a>\n<div class="page">\n' + site +
                '<main id="content" tabindex="-1">' + rest.rstrip() + "\n</div>\n" + keep + "</body>\n</html>\n")
    dst.write_text(page)
    print(f"{dst}: {len(page)} bytes")


if __name__ == "__main__":
    main()
