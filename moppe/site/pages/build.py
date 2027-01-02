"""Build the public pages from the repository root, beside play/."""

import json
import re
import shutil
import subprocess
import sys
from collections import defaultdict
from html import escape
from os.path import normpath, relpath
from pathlib import Path
from urllib.parse import unquote, urlsplit

from bs4 import BeautifulSoup
from markdown_it import MarkdownIt

source = Path(__file__).parent
out = Path('build-web/pages')
repo = 'https://github.com/mbrock/moppe'
files = {Path(p) for p in subprocess.check_output(
    ['git', 'ls-files', '-z'], text=True).split('\0') if p}
docs = {p for p in files if p.suffix.lower() in ('.md', '.markdown')}
markdown = MarkdownIt().enable(['table', 'strikethrough'])
template = (source / 'page.html').read_text()


def write(path, title, body, style='', head=''):
    root = '../' * (len(path.parts) - 1) or './'
    page = template.replace('@title', escape(title)).replace('@style', style)
    page = page.replace('@head', head.rstrip()).replace('@root', root)
    page = page.replace('@body', body)
    (out / path).parent.mkdir(parents=True, exist_ok=True)
    (out / path).write_text(page)


def copy(path):
    (out / path).parent.mkdir(parents=True, exist_ok=True)
    shutil.copyfile(path, out / path)


def link(doc, href):
    url = urlsplit(href)
    if url.scheme or url.netloc or not url.path:
        return href
    path = Path(normpath(doc.parent / unquote(url.path)))
    if path / 'README.md' in docs:
        path /= 'README.md'
    if path in docs:
        path = path.with_suffix('.html')
    elif path in files and path.suffix.lower() in {
            '.jpg', '.jpeg', '.webp', '.png', '.gif', '.svg', '.mp4', '.webm'}:
        if not (out / path).exists():
            copy(path)
    elif not (out / path).is_file():
        kind = 'tree' if path.is_dir() else 'blob'
        return url._replace(path=f'{repo}/{kind}/master/{path}').geturl()
    return url._replace(path=relpath(path, doc.parent)).geturl()


def render(doc, group):
    soup = BeautifulSoup(markdown.render(doc.read_text()), 'html.parser')
    experiments = soup.select('pre > code.language-demo')
    for code in experiments:
        spec = json.loads(code.get_text())
        if Path(f'moppe/site/wiki/demos/{spec["name"]}.lisp') not in files:
            raise ValueError(f'{doc}: unknown demo {spec["name"]}')
        if not set(spec['controls']) <= set('xyzw'):
            raise ValueError(f'{doc}: use x, y, z or w for demo controls')
        if 'compare' in spec:
            panels = spec['compare']
            free = set('xyzw') - set(spec['controls'])
            if len(panels) != 2 or any(not set(p) <= free for p in panels.values()):
                raise ValueError(f'{doc}: compare two panels using unused lanes')
        figure = soup.new_tag('figure', attrs={'class': 'demo', 'data-demo': json.dumps(spec)})
        figure.string = 'Enable JavaScript and WebGPU to run this experiment.'
        code.parent.replace_with(figure)
    if experiments:
        soup.append(soup.new_tag('script', type='module', src=relpath('demo.js', doc.parent)))
    toc = []
    ids = set()
    for heading in soup.select('h1,h2,h3,h4,h5,h6'):
        # NXT uses explicit Doxygen anchors, including in cross-references.
        explicit = re.search(r' \{#([\w-]+)\}$', heading.get_text())
        if explicit:
            heading.contents[-1].replace_with(str(heading.contents[-1]).removesuffix(explicit[0]))
        text = heading.get_text()
        slug = explicit[1] if explicit else re.sub(r'[^\w -]', '', text.lower()).replace(' ', '-')
        anchor = slug
        i = 0
        while anchor in ids:
            i += 1
            anchor = f'{slug}-{i}'
        ids.add(anchor)
        heading['id'] = anchor
        if heading.name == 'h2':
            toc.append(f'<a href="#{anchor}">{escape(text)}</a>')

    # The hand-written indexes in docs and ideas name pages in backticks.
    for code in soup.select('li > code, p > code'):
        name = code.get_text()
        if name.endswith('.md') and doc.parent / name in docs:
            code.wrap(soup.new_tag('a', href=name))
    for a in soup.select('a[href]'):
        a['href'] = link(doc, a['href'])
    for image in soup.select('img[src], video[src], source[src]'):
        image['src'] = link(doc, image['src'])
        if image.name == 'img':
            image['loading'] = 'lazy'
            if not image.find_parent('a'):
                image.wrap(soup.new_tag('a', href=image['src']))
    for table in soup.select('table'):
        table.wrap(soup.new_tag('div', attrs={'class': 'table'}))

    title = soup.h1.get_text() if soup.h1 else doc.stem.replace('-', ' ')
    if group == 'wiki' and doc.stem in reels:
        watch = soup.new_tag('a', href=f'../reels/{doc.stem}.html')
        watch.string = '▶ Watch the reel'
        soup.h1.insert_after(watch)
        write(Path(f'reels/{doc.stem}.html'), title + ' · Moppe',
              reel.replace('@topic', doc.stem).replace('@name', escape(title)), 'reel')
        groups['reels'].append(
            f'<a href="reels/{doc.stem}.html">{escape(title)}<small>▶ Watch</small></a>')
    library = relpath('library.html', doc.parent)
    contents = ''.join(toc)
    body = f'''<main class="reader wrap">
      <aside><a href="{library}#{group}">← Library / {group}</a>
        <nav>{contents}</nav>
        <a href="{repo}/blob/master/{doc}">Source on GitHub ↗</a></aside>
      <article>{soup}<hr><a href="{library}#{group}">More in {group} →</a></article>
    </main>'''
    write(doc.with_suffix('.html'), title + ' · Moppe', body)
    return f'<a href="{doc.with_suffix(".html")}">{escape(title)}<small>{doc}</small></a>'


# Keep the interactive galleries and picture book beside their essays.
for path in files:
    if path in docs or path.is_symlink():
        continue
    if path.parts[0] in ('fonts', 'screenshots') or path.parts[:2] in (
            ('docs', 'landscapes'), ('docs', 'light'), ('docs', 'outings'),
            ('docs', 'direction'), ('ideas', 'second-bowl')):
        copy(path)
for gallery in (out / 'docs/landscapes/index.html', out / 'docs/light/index.html'):
    gallery.write_text(gallery.read_text().replace('.md"', '.html"'))

# Release downloads are attachments. Serve the films as video/mp4 from Pages.
if '--with-films' in sys.argv:
    release = f'{repo}/releases/download/website-media/'
    for journal in (out / 'docs/outings/index.html', out / 'docs/direction/index.html'):
        html = journal.read_text()
        for name in sorted(set(re.findall(re.escape(release) + r'([\w.-]+\.mp4)', html))):
            subprocess.run(['curl', '-fsSL', '--retry', '3', '-o',
                            journal.parent / name, release + name], check=True)
            html = html.replace(release + name, name)
        journal.write_text(html)

for name in ('site.css', 'site.js', 'demo.js', 'share.jpg'):
    shutil.copy(source / name, out)

reel = (source / 'reel.html').read_text()
reels = set()
(out / 'reels').mkdir(exist_ok=True)
for video in (out / 'reels').glob('*.mp4'):
    video.unlink()
for path in files:
    if path.parent == Path('moppe/site/pages/reels') and path.suffix == '.js':
        shutil.copy(path, out / 'reels')
        reels.add(path.stem)
shutil.copy(source / 'reel.js', out)

groups = defaultdict(list)
groups['docs'].append('<a href="docs/direction/">Art direction<small>Light, places and play</small></a>')
groups['docs'].append('<a href="docs/outings/">Outings<small>Illustrated design journal</small></a>')
for doc in sorted(docs):
    if not doc.is_symlink():
        group = doc.parts[0] if doc.parent != Path('.') else 'project'
        groups[group].append(render(doc, group))

order = ['wiki', 'reels', 'docs', 'ideas', 'research', 'project']
order += sorted(groups.keys() - set(order))
links = ''.join(f'<a href="#{g}">{g}</a>' for g in order)
sections = ''.join(f'<section id="{g}"><h2>{g}</h2>{"".join(groups[g])}</section>'
                   for g in order)
write(Path('library.html'), 'Library · Moppe', f'''
  <main class="library wrap"><h1>Library</h1>
    <input type="search" placeholder="Find a title or file…" aria-label="Find a title or file">
    <nav>{links}</nav><p hidden>No matching pages. Try a shorter search.</p>
    {sections}</main>''')
gallery = 'https://raw.githubusercontent.com/mbrock/moppe/showcase'
home = (source / 'home.html').read_text().replace('@gallery', gallery)
write(Path('index.html'), 'Moppe', home, 'home',
      (source / 'home-head.html').read_text())
