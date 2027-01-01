"""Make a standalone ruler from the same reviewed files as the playable plot."""
from base64 import b64encode
from hashlib import sha256
from io import BytesIO
import json
from pathlib import Path
import struct
import subprocess
import sys

import numpy as np
from PIL import Image, ImageDraw


def export(base, dest):
    manifest = json.loads((dest.parent/'garden.json').read_text())
    approved = {f['path']: f['sha256'] for f in manifest['files']}

    def read(path):
        if path not in approved:
            raise ValueError('Missing reviewed ruler input: ' + path)
        raw = (base/path).read_bytes()
        if sha256(raw).hexdigest() != approved[path]:
            raise ValueError('Changed ruler input: ' + path)
        return raw

    def rows(path, key):
        return [line.split()[1:] for line in read(path).decode().splitlines()
                if line.split()[:1] == [key]]

    plot = 'site/plot.txt'
    revision = rows(plot, 'survey')[0][0]
    root = f'site/surveys/{revision}/'
    grid = root + rows(root+'survey.txt', 'grid')[0][0]
    datum = float(rows(root+'survey.txt', 'origin')[0][2])
    raw = read(grid+'.height')
    w, h, x, z, step = struct.unpack_from('<iifff', raw)
    heights = np.frombuffer(raw, '<f4', offset=20).reshape(h, w)
    corners = (np.array(rows(plot, 'corner'), float) - [x, z])/step
    left, top = np.maximum(0, np.floor(corners.min(0)-3/step)).astype(int)
    right, bottom = np.minimum([w-1, h-1],
                               np.ceil(corners.max(0)+3/step)).astype(int)
    ground = heights[top:bottom+1, left:right+1]
    raw = read(grid+'.rgb')
    width, height = struct.unpack_from('<ii', raw)
    photo = Image.frombytes('RGB', (width, height), raw[8:])
    scale = 1440/(right-left)
    box = (left*width/(w-1), top*height/(h-1),
           right*width/(w-1), bottom*height/(h-1))
    image = photo.resize((1440, round((bottom-top)*scale)),
                         Image.Resampling.LANCZOS, box=box)
    draw = ImageDraw.Draw(image, 'RGBA')
    if root+'trees.txt' in approved:
        for line in read(root+'trees.txt').decode().splitlines():
            if not line.strip() or line.startswith('#'):
                continue
            tx, tz, _, breadth, depth = map(float, line.split()[:5])
            u = ((tx-x)/step-left)*scale
            v = ((tz-z)/step-top)*scale
            r, s = breadth*scale/step/2, depth*scale/step/2
            draw.ellipse((u-r, v-s, u+r, v+s), (16, 52, 37, 110),
                         (189, 217, 148, 156), 3)
            draw.ellipse((u-4, v-4, u+4, v+4), '#e5ebc2')

    # Same two triangles and half-open intervals as garden/levels.cc.
    for j, i in np.ndindex(bottom-top, right-left):
        a, b, c, d = ((u*scale, v*scale, (float(ground[v, u])+datum)*4)
                      for v in (j, j+1) for u in (i, i+1))
        for tri in ((a, b, c), (b, d, c)):
            levels = [p[2] for p in tri]
            for k in range(int(np.floor(min(levels)))+1,
                           int(np.floor(max(levels)))+1):
                hits = []
                for p, q in zip(tri, tri[1:]+tri[:1]):
                    if (p[2] < k) != (q[2] < k):
                        t = (k-p[2])/(q[2]-p[2])
                        hits.append(tuple(p[n]+t*(q[n]-p[n]) for n in (0, 1)))
                if k % 2:
                    draw.line(hits, (255, 254, 219, 145), 2)
                else:
                    draw.line(hits, (255, 207, 107, 220), 4)
    outline = [tuple(p) for p in (corners-[left, top])*scale]
    draw.line(outline+outline[:1], (17, 40, 34, 200), 9)
    draw.line(outline+outline[:1], 'white', 4)
    buf = BytesIO()
    image.save(buf, 'WEBP', quality=89)
    src = Path(__file__).parent
    js = subprocess.check_output(['bun', 'build', src/'main.ts', '--minify'],
                                 text=True)
    data = dict(width=ground.shape[1], height=ground.shape[0], step=step,
                credit=' '.join(sum(rows(root+'survey.txt', 'credit'), [])),
                datum=datum, samples=b64encode(ground.tobytes()).decode())
    photo_url = b64encode(buf.getvalue()).decode()
    html = (src/'index.html').read_text().replace('MAP_DATA', photo_url)
    dest.mkdir()
    encoded = json.dumps(data).replace('<', r'\u003c')
    (dest/'index.html').write_text(html.replace('RULER_JS', js)
                                   .replace('GRID_DATA', encoded))


if __name__ == '__main__':
    export(*map(Path, sys.argv[1:]))
