"""Buildings from city roof triangles. Never infer heights from story counts."""
import csv

import numpy as np
from PIL import Image
from scipy.spatial import cKDTree
import shapely

from source import Grid
from architecture import skyline_details
import pack


def groups(data):
    ids, a = data['ids'], data['tri']
    first = np.r_[0, np.flatnonzero(ids[1:] != ids[:-1])+1, len(ids)]
    for i, j in zip(first[:-1], first[1:]):
        yield int(ids[i]), a[i:j]


def street_surface(site, t):
    """Keep the geometry and the facade detail passes on the same extent."""
    if not site.config.get('building_photos'):
        return False
    lo, hi = t.min(axis=(0, 1)), t.max(axis=(0, 1))
    return np.linalg.norm(np.maximum(0, np.maximum(lo, -hi))[[0, 2]]) < 124


def survey_paint(site):
    """Surface colour samples from the city photogrammetry tiles.

    Use the original texture lookup at the centre of each survey triangle.
    These samples colour nearby walls. They never affect the solar outline.
    """
    cache = site.scratch / 'survey-paint.npz'
    if cache.exists():
        return dict(np.load(cache))
    samples, colors = [], []
    for path in sorted((site.survey / 'data/compact').glob('*.npz')):
        data = np.load(path)
        v = data['xyz']
        faces, tex = data['faces'], data['material']
        uv = data['uv'].mean(axis=1)
        p = v[faces].mean(axis=1)[:, [0, 2, 1]]
        p[:, 2] *= -1
        for i in np.unique(tex):
            image = np.asarray(Image.open(path.with_suffix(f'.{i}.jpg')))
            hits = (tex == i) & (p[:, 1] > -2)
            chosen = uv[hits]
            x = np.clip((chosen[:, 0]*image.shape[1]).astype(int),
                        0, image.shape[1]-1)
            y = np.clip(((1-chosen[:, 1])*image.shape[0]).astype(int),
                        0, image.shape[0]-1)
            samples.append(p[hits])
            colors.append(image[y, x, :3])
    if not samples:
        return None
    samples = np.vstack(samples)
    colors = np.vstack(colors)
    # Reject plant pixels where a creeper or crown covers part of a wall.
    red, green, blue = colors.astype('f4').T
    ok = (green < red*1.16+9) & (red+green+blue > 72)
    data = dict(xyz=samples[ok], colors=colors[ok])
    np.savez(cache, **data)
    return data


def subdivide(t, target, max_parts=8):
    """Bisect a panel's longest edge to sample detail on large walls."""
    for _ in range(max_parts):
        sides = np.linalg.norm(t-np.roll(t, -1, axis=1), axis=-1)
        long = sides.max(axis=1) > target
        if not long.any():
            break
        a = t[long]
        edge = np.argmax(sides[long], axis=1)
        abc = [a[np.arange(len(edge)), (edge+j) % 3] for j in range(3)]
        mid = (abc[0]+abc[1])*.5
        t = np.concatenate((t[~long], np.stack([abc[0], mid, abc[2]], 1),
                            np.stack([mid, abc[1], abc[2]], 1)))
    return t


def walls(t, tree, colors, identity):
    # Keep unmatched surfaces warm and subdued in the distance. A low roof
    # returns a poor near-vertical normal, so treat it like the upper wall.
    n = np.cross(t[:, 1]-t[:, 0], t[:, 2]-t[:, 0])
    up = n[:, 1]/np.maximum(.000001, np.linalg.norm(n, axis=1))
    palettes = [[199, 183, 157], [206, 195, 176], [183, 162, 134],
                [164, 151, 132], [201, 188, 175]]
    roofs = [[107, 104, 100], [119, 108, 100], [114, 110, 108],
             [130, 106, 92], [116, 121, 119]]
    base = np.where(up[:, None] > .25, roofs[identity % len(roofs)],
                    palettes[identity % len(palettes)])
    base = np.repeat(base[:, None, :], 3, axis=1).astype('f4')
    if tree is not None:
        dist, idx = tree.query(t.reshape(-1, 3), k=4)
        weight = np.exp(-dist*dist*4)
        data = np.sum(colors[idx] * weight[:, :, None], axis=1)
        data /= np.maximum(1e-6, weight.sum(axis=1, keepdims=True))
        # Lightly lift dark albedo where the source facade was in shade.
        colour = np.clip(data*1.07 + 8, 24, 238)
        strength = .96*np.clip((.87-dist[:, 0])/.53, 0, 1)
        base += (colour.reshape(base.shape)-base)*strength.reshape(-1, 3, 1)
    return base


def buildings(site, cloud):
    # source.lidar rounds returns to the nearest grid node. Keep the
    # origin and spacing of those nodes, including for narrow annexes.
    roof = Grid(cloud['roof'], *cloud['fine'])
    step = roof.spacing
    nearby, blocks, horizon = [], [], []
    report, footprints = [], []
    photos = bool(site.config.get('building_photos'))
    detailed = {}
    surface = None if photos else survey_paint(site)
    tree = cKDTree(surface['xyz']) if surface is not None else None
    colors = surface['colors'] if surface is not None else None
    # Cache precise opaque walls for the light study before subdividing
    # triangles or adding any visual detail.
    opaque = []
    walls2d = []
    used = []
    for identity, t in groups(site.city_roofs()):
        lo, hi = t.min((0, 1)), t.max((0, 1))
        q = np.maximum(0, np.maximum(lo, -hi))[[0, 2]]
        radius = np.linalg.norm(q)
        if radius > 1750 or hi[0] > 1330:
            continue
        # A low winter sun reaches over the local street. Include every
        # surveyed roof in the horizon used by the direct-light study.
        opaque.append(t)
        if radius < 550:
            # Closed wall edges at knee height form a collision boundary
            # even for concatenated blocks with covered courtyards.
            a = t[:, :, [0, 2]]
            v = np.cross(t[:, 1]-t[:, 0], t[:, 2]-t[:, 0])
            on_wall = (np.abs(v[:, 1]) < .02*np.linalg.norm(v, axis=1))
            for w in t[on_wall]:
                if w[:, 1].min() > lo[1]+1.75 or np.ptp(w[:, 1]) < .5:
                    continue
                xz = w[:, [0, 2]]
                lengths = np.linalg.norm(np.roll(xz, -1, axis=0)-xz, axis=1)
                i = lengths.argmax()
                if lengths[i] > .35:
                    walls2d.append(np.r_[xz[i], xz[(i+1) % 3]])
        if radius < 145:
            # Check high LiDAR returns strictly inside the roof footprint.
            polys = shapely.polygons(t[:, :, [0, 2]])
            polys = polys[shapely.area(polys) > .00001]
            if len(polys):
                footprint = shapely.union_all(polys, grid_size=.004)
                u = np.arange(np.ceil((lo[0]-roof.x)/step),
                              np.ceil((hi[0]-roof.x)/step))
                v = np.arange(np.ceil((lo[2]-roof.z)/step),
                              np.ceil((hi[2]-roof.z)/step))
                x, z = np.meshgrid(roof.x+step*u, roof.z+step*v)
                a = roof(x, z, order=0)
                hit = a[(a > -20) & shapely.contains_xy(
                    footprint.buffer(-1.5*step), x, z)]
                if len(hit) < 3:
                    hit = a[(a > -20) & shapely.contains_xy(
                        footprint.buffer(-.8*step), x, z)]
                if not len(hit):
                    hit = a[(a > -20) & shapely.contains_xy(footprint, x, z)]
                if len(hit):
                    top = float(np.percentile(hit, 99.5))
                    report.append([identity, *np.mean([hi, lo], axis=0)[[0, 2]],
                                   lo[1]+site.h, hi[1]+site.h,
                                   top+site.h, len(hit)])
                footprints.append(footprint)
        used.append(identity)
        if street_surface(site, t):
            detailed[identity] = t
            continue
        if str(identity) in site.config.get('facades', {}):
            continue  # architecture.py dresses the same city triangles
        if radius < 90:
            # Subdivide at the actual capture extent. No new height
            # or plan information is introduced in this step.
            p = t.mean(1)
            textured = ((p[:, 0] > -34) & (p[:, 0] < 43)
                        & (p[:, 2] > -62) & (p[:, 2] < 66))
            part = subdivide(t[textured], .25, 11)
            nearby.append((t[~textured], walls(t[~textured], None,
                                                None, identity)))
            nearby.append((part, walls(part, tree, colors, identity)))
        elif radius < 470:
            blocks.append((t, walls(t, None, None, identity)))
        else:
            horizon.append((t, walls(t, None, None, identity)))
    print('Official buildings', len(used))
    with open(site.out / 'roof-check.csv', 'w', newline='') as f:
        csv.writer(f).writerow(['Building', 'East offset', 'South offset',
                               'Base LAS', 'Highest point LAS',
                               'LiDAR 99.5 percentile LAS', 'Roof cells'])
        np.savetxt(f, report, delimiter=',', fmt=['%d']+['%.3f']*5+['%d'])
    for name, items in [('street', nearby), ('district', blocks),
                        ('skyline', horizon)]:
        if name == 'street':
            if photos:
                from photometry import street
                street(site, detailed)
                continue
            (site.out / 'street.rgb').unlink(missing_ok=True)
        a, c = zip(*items)
        pack.triangle_soup(site.out / f'{name}.mesh', np.vstack(a),
                           np.vstack(c))
    details = skyline_details(site)
    if details.tri:
        opaque.append(np.asarray(details.tri))
    for x, z, *_ in site.config.get('lamps', []):
        walls2d.extend([[x-.11, z, x+.11, z], [x, z-.11, x, z+.11]])
    np.vstack(opaque).astype('<f4').tofile(site.out / 'roofs.bin')
    np.savetxt(site.out / 'walls.txt',
               np.unique(np.round(walls2d, 3), axis=0), fmt='%.3f')
    (site.scratch / 'footprints.json').write_text(shapely.to_geojson(
        shapely.GeometryCollection(footprints)))
    return len(used)


if __name__ == '__main__':
    import sys
    from source import Site, lidar
    s = Site(sys.argv[1])
    buildings(s, lidar(s))
