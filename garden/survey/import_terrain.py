"""Register measured terrain for a new garden or stage a survey revision.

The recipe, source rasters and resulting project belong outside Git. Only
compiled data needed by the garden travels with a project copy. See
docs/garden-surveys.md for the recipe and coordinate conventions.
"""
import argparse
from dataclasses import dataclass
import json
import os
from pathlib import Path
import re
import tempfile
import uuid

import numpy as np
from shapely import Point, Polygon

from heightfield import Grid
import pack
from raster import Frame
import relief


def key(text):
    if not isinstance(text, str) or not re.fullmatch('[a-zA-Z0-9_-]{1,80}', text):
        raise ValueError(f'Invalid project, revision or grid name {text!r}')
    return text


def label(text, limit=160):
    if (not isinstance(text, str) or not text.strip() or
            len(text.encode()) > limit or
            not text.isprintable()):
        raise ValueError(f'Expected a short label, got {text!r}')
    return text.strip()


def count(span, spacing):
    cells = span / spacing
    if not (1 <= cells <= 65535 and abs(cells-round(cells)) < 1.e-6):
        raise ValueError('Grid bounds must be whole multiples of spacing')
    return round(cells)+1


def aligned(bounds, step, parent):
    l, t, r, b = bounds
    a, z, c, d = parent.bounds()
    if not (a <= l < r <= c and z <= t < b <= d and
            step <= parent.spacing and bounds != (a, z, c, d)):
        raise ValueError('List terrain grids from finest to coarsest')
    for offset in (l-a, r-a, t-z, b-z):
        q = offset / parent.spacing
        if abs(q-round(q)) > 1.e-6:
            raise ValueError('Each grid must end on a coarser cell edge')
    ratio = parent.spacing / step
    if abs(ratio-round(ratio)) > 1.e-6:
        raise ValueError('Parent spacing must be a multiple of fine spacing')


@dataclass
class Study:
    config: dict
    base: Path
    frame: Frame
    out: Path

    @property
    def h(self):
        return self.frame.height

    def grid(self, item, parent, fine, grading):
        step = float(item['spacing'])
        bounds = tuple(map(float, item['bounds']))
        if not (step > 0 and np.isfinite([step, *bounds]).all()):
            raise ValueError('Expected finite bounds and positive spacing')
        a, b, c, d = bounds
        w, h = count(c-a, step), count(d-b, step)
        if w*h > 2000000:
            raise ValueError('Use a smaller grid or coarser spacing')
        if parent:
            aligned(bounds, step, parent)
        x, z = np.meshgrid(a+np.arange(w)*step, b+np.arange(h)*step)
        source = item.get('terrain') or self.config['terrain']
        values = self.frame.heights(self.base/source, x, z)
        if fine:
            if grading:
                values = grading(self, x, z, values)
                if values.shape != x.shape or not np.isfinite(values).all():
                    raise ValueError('Grading must retain the grid and heights')
            if self.config.get('sections'):
                values = relief.terrain(self, x, z, values)
        grid = Grid(values, a, b, step)
        if parent:
            grid.join(parent)
        if fine and 'spots' in self.config:
            relief.spot_heights(self, grid)
        grid.serialize(self.out / (item['name']+'.height'))
        return grid

    def photo(self, name, grid, spec):
        a, b, c, d = grid.bounds()
        density = float(spec['pixels_per_metre'])
        w, h = round((c-a)*density), round((d-b)*density)
        if min(w, h) < 1 or max(w, h) > 16384 or w*h > 64000000:
            raise ValueError('Choose a smaller photograph or another density')
        pixels = np.empty((h, w, 3), dtype=np.uint8)
        x = a+(np.arange(w)+.5)*(c-a)/w
        z = b+(np.arange(h)+.5)*(d-b)/h
        for row in range(0, h, 256):
            xx, zz = np.meshgrid(x, z[row:row+256])
            bands = self.frame.sample(self.base/spec['file'], xx, zz, (1, 2, 3))
            for i, data in enumerate(bands):
                pixels[row:row+256, :, i] = np.clip(np.rint(data), 0, 255)
        pack.texture(self.out/(name+'.rgb'), pixels)

    def prepare(self, grading=None, build=None):
        cfg = self.config
        frame = self.frame
        items = cfg['grids']
        names = [key(item['name']) for item in items]
        used = {name.casefold() for name in names}
        if (len(used) != len(names) or not 1 <= len(names) <= 4 or
                used & {'aerial', 'drone', 'lawn', 'street', 'facade',
                        'places', 'scan'}):
            raise ValueError('Use one to four distinct terrain grid names')
        grids = {}
        parent = None
        for item in reversed(items):
            name = item['name']
            parent = self.grid(item, parent, name == names[0], grading)
            grids[name] = parent
            if 'image' in item:
                self.photo(name, parent, item['image'])
        for name in ('aerial', 'drone'):
            if name in cfg:
                self.photo(name, grids[names[0]], cfg[name])
        if build:
            build(self, {name: grids[name] for name in names})
        lines = [
            'MOPPE_SURVEY 1',
            f'origin {frame.east} {frame.north} {frame.height}',
            f'epsg {frame.crs.to_epsg()}',
            'horizontal '+label(cfg.get('horizontal', frame.crs.name)),
            'vertical '+label(cfg['vertical']),
            'credit '+label(cfg['credit']),
        ]
        if cfg.get('note'):
            lines.append('note '+label(cfg['note']))
        lines.extend('grid '+name for name in names)
        (self.out/'survey.txt').write_text('\n'.join(lines)+'\n',
                                           encoding='utf-8')
        # Keep licence notices with the derived data. Only the short
        # credit fits on a sheet. No raw source paths travel with a copy.
        if 'attribution' in cfg:
            notices = cfg['attribution']
            if not isinstance(notices, list) or not 1 <= len(notices) <= 128:
                raise ValueError('Expected a list of source notices')
            text = '\n\n'.join(label(line, 2048) for line in notices)
            (self.out/'sources.txt').write_text(text+'\n', encoding='utf-8')
        return grids[names[0]]

    def plot(self, fine):
        cfg = self.config
        lat, lon, north = self.frame.location()
        clock = label(str(cfg['clock']), 32).lower()
        if clock not in ('riga', 'stockholm'):
            offset = float(clock.replace(',', '.'))
            if not -12 <= offset <= 14:
                raise ValueError('Expected riga, stockholm or a fixed UTC offset')
            clock = str(offset)
        corners = [self.frame.local(p) for p in cfg['boundary']]
        if corners and corners[0] == corners[-1]:
            corners.pop()
        if not 3 <= len(corners) <= 256:
            raise ValueError('Use 3 to 256 plot corners')
        lot = Polygon(corners)
        start = self.frame.local(cfg['start'])
        gate = self.frame.local(cfg['gate'])
        edges = np.diff(np.asarray(lot.exterior.coords), axis=0)
        if (not lot.is_valid or lot.area < 4 or
                np.linalg.norm(edges, axis=1).min() < .05 or
                np.abs([*corners, start, gate]).max() > 1000 or
                not lot.contains(Point(start)) or
                lot.exterior.distance(Point(gate)) >= 1.65):
            raise ValueError('Check boundary, entrance and walking start')
        x, z, r, b = lot.bounds
        a, t, c, d = fine.bounds()
        if (min(x-a, z-t, c-r, d-b) < 1 or r-x > 200 or b-z > 200):
            raise ValueError('Use a plot up to 200 m with 1 m terrain margin')
        def point(pair):
            return f'{pair[0]:.9f} {pair[1]:.9f}'
        identity = key(cfg.get('id', 'plot-'+uuid.uuid4().hex))
        lines = [
            'MOPPE_PLOT 2',
            'id '+identity,
            'name '+label(cfg['name'], 80),
            'survey '+key(cfg['revision']),
            f'location {lat:.10f} {lon:.10f} {clock}',
            f'north {north:.9f}',
            'gate '+point(gate),
            'start '+point(start),
        ]
        if 'arrival' in cfg:
            heading, pitch, distance = map(float, cfg['arrival'])
            if not (-360 <= heading <= 360 and -89.5 <= pitch <= -4 and
                    2.5 <= distance <= 34):
                raise ValueError('Check arrival heading, pitch and distance')
            lines.append(f'arrival {heading} {pitch} {distance}')
        if 'fence' in cfg:
            rail, gap = float(cfg['fence']), float(cfg.get('opening', 3.04))
            if not (.3 <= rail <= 2.5 and .9 <= gap <= 10 and gap < lot.length):
                raise ValueError('Check fence height or gate width')
            lines += [f'fence {rail}', f'opening {gap}']
        lines.extend('corner '+point(p) for p in corners)
        return '\n'.join(lines)+'\n'


def compile_project(recipe, folder, *, revision_only=False, grading=None,
                    build=None):
    """Build out of sight of the library, then reserve a new destination."""
    recipe = Path(recipe).resolve()
    cfg = json.loads(recipe.read_text(encoding='utf-8'))
    frame = Frame.from_spec(cfg)
    rev = key(cfg['revision'])
    folder = Path(folder)
    if revision_only:
        if (not (folder/'site/plot.txt').is_file()
                or (folder/'site/survey.txt').exists()
                or (folder/'site/surveys').is_symlink()):
            raise ValueError('Choose an existing project directory')
        folder = folder/'site/surveys'/rev
    if folder.exists() or folder.is_symlink():
        raise FileExistsError(folder)
    folder.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=folder.parent, prefix='.survey-') as tmp:
        target = Path(tmp)/'new'
        out = target if revision_only else target/'site/surveys'/rev
        out.mkdir(parents=True)
        study = Study(cfg, recipe.parent, frame, out)
        fine = study.prepare(grading, build)
        if not revision_only:
            (target/'site/plot.txt').write_text(study.plot(fine),
                                                encoding='utf-8')
        if os.name == 'nt':
            target.rename(folder)
        else:
            folder.mkdir(mode=0o700)
            try:
                target.replace(folder)
            except OSError:
                folder.rmdir()
                raise
    return folder


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('recipe', type=Path)
    parser.add_argument('project', type=Path)
    parser.add_argument('--revision-only', action='store_true',
                        help='Stage a new survey without selecting it')
    args = parser.parse_args()
    saved = compile_project(args.recipe, args.project,
                            revision_only=args.revision_only)
    print('Saved', saved)
    if args.revision_only:
        print('Select it with moppe-garden --site <project>/site --use-survey',
              saved.name)
