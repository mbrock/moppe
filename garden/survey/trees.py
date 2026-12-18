"""Crown envelopes for the survey scene, with an explicit field inventory.

A LiDAR local maximum is a crown candidate, not an identified trunk.
Replace all such guesses inside the surveyed garden with the annotated
tree list. The stump and fallen maple are separate from standing trees.
"""
from pathlib import Path
import sys

import numpy as np
from scipy import ndimage as ndi
from skimage.feature import peak_local_max
from skimage.segmentation import watershed
import shapely

from source import Site, Grid, lidar


def envelopes(g):
    a = g.data
    step = g.spacing
    # Close small gaps within a deciduous crown. Do not mix the ground,
    # roof and vegetation classes when finding relief above the ground.
    thick = ndi.maximum_filter(a, size=3, mode='nearest')
    top = ndi.gaussian_filter(np.maximum(a, thick*.85), max(.54, 1.23/step))
    peaks = peak_local_max(top, min_distance=max(2, round(3./step)),
                           threshold_abs=3.0, exclude_border=False)
    roots = np.zeros_like(top, dtype='i4')
    roots[tuple(peaks.T)] = np.arange(1, len(peaks)+1)
    group = watershed(-top, roots, mask=top>2.25)
    parts = ndi.find_objects(group)
    for count, rect in enumerate(parts, 1):
        if rect is None:
            continue
        row, col = np.where(group[rect] == count)
        if len(row) < 3 or len(row)*step**2 < 5:
            continue
        row, col = row+rect[0].start, col+rect[1].start
        h = a[row, col]
        height = np.percentile(h, 98) if len(h) > 50 else h.max()
        if not 3.4 < height < 38:
            continue
        core = h > height*.32
        if core.sum() < max(3, len(h)*.18):
            continue
        u, v = col[core], row[core]
        # Fit an axis-aligned ellipse of equal projected area. Keep
        # asymmetric spreads at the edge of a tree stand.
        r = np.sqrt(len(u)/np.pi)*step
        r = min(r, min(8., .42*height))
        aspect = np.sqrt(np.clip((u.std()+.35)/(v.std()+.35), .47, 2.1))
        x = g.x+step*np.average(u, weights=h[core])
        z = g.z+step*np.average(v, weights=h[core])
        yield (x, z, height, r*aspect, r/aspect,
               min(.49, max(.067, height*.0125)))


def canopy(site, cloud):
    grid = Grid(cloud['canopy'], *cloud['fine'])
    h = Grid(cloud['ground'], *cloud['fine'])
    inventory = []
    for p in site.config['perennials']:
        if p['label'] == 'fallen':
            continue
        x, z = p['x'], p['z']
        height = p['top'] - h(x, z)
        inventory.append((x, z, height, p['radius'], p['radius'], p['stem'],
                          p['label'], 1))
    print(len(inventory), 'annotated garden trees')
    positions = np.array([a[:2] for a in inventory])
    for x, z, height, rx, rz in site.config.get('brush', []):
        inventory.append((x, z, height, rx, rz, .025, 'brush',
                          int(shapely.contains_xy(site.lot, x, z))))
    # Override the old cloud within the garden even on bare ground. This
    # intentionally excludes the felled crown and the cleared thicket.
    near = site.lot.buffer(.65)
    tree = np.asarray(list(envelopes(grid)))
    keep = ~shapely.contains_xy(near, tree[:, 0], tree[:, 1])
    footprints = shapely.from_geojson(
        (site.scratch / 'footprints.json').read_text())
    keep &= ~shapely.contains_xy(footprints, tree[:, 0], tree[:, 1])
    # Identify only the neighbouring trees confirmed by the field images.
    # If a later scan lacks a corresponding crown, do not invent one.
    context = site.config.get('trees_outside', [])
    for a in tree[keep]:
        if np.linalg.norm(positions-a[:2], axis=1).min() < 3.2:
            continue
        kind = next((name for x, z, name in context
                     if np.hypot(a[0]-x, a[1]-z) < .7), 'canopy')
        inventory.append((*a, kind, 0))
    print(len(inventory), 'trees and nearby crown envelopes')
    # Coarsen only the wider neighbourhood. Crop before separation to
    # avoid spending time interpreting distant hedges in the overview.
    broad = Grid(cloud['area'], *cloud['region'])
    x, z = broad.mesh()
    extent = (abs(x) < 660) & (abs(z) < 660)
    iz, ix = np.where(extent)
    part = broad.data[iz.min():iz.max()+1, ix.min():ix.max()+1]
    broad = Grid(part, x[0, ix.min()], z[iz.min(), 0], broad.spacing)
    l, t, r, b = grid.bounds()
    for a in envelopes(broad):
        if l-1 <= a[0] <= r+1 and t-1 <= a[1] <= b+1:
            continue
        inventory.append((*a, 'canopy', 0))
    print(len(inventory), 'total canopy envelopes')
    with (site.out / 'trees.txt').open('w') as f:
        for record in inventory:
            print(*(f'{v:.3f}' for v in record[:6]), *record[6:], file=f)
    return inventory


def meta(site):
    with (site.out / 'survey.txt').open('w') as f:
        print('MOPPE_GARDEN 1', file=f)
        print(site.name, file=f)
        print(site.e, site.n, site.h, file=f)
        print(site.lat, site.lon, site.convergence, file=f)
        print(*site.config['entrance'], *site.config['back'], file=f)
        poly = list(site.lot.exterior.coords)[:-1]
        print(len(poly), file=f)
        for x, z in poly:
            print(x, z, file=f)
    with (site.out / 'path.txt').open('w') as f:
        for point in site.config.get('path', []):
            print(*point, file=f)
    with (site.out / 'features.txt').open('w') as f:
        for item in site.config['features']:
            print(*item, file=f)
        for item in site.config['perennials']:
            if item['label'] == 'fallen':
                print(item['x'], item['z'], 'Fallen maple', file=f)


if __name__ == '__main__':
    s = Site(sys.argv[1])
    meta(s)
    canopy(s, lidar(s))
