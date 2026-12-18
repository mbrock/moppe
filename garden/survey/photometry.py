"""Transfer colour from a GEO Rīga textured survey to clean building planes.

The optional inputs are the city's zipped 2022 COLLADA tiles. Read only the
material records, position and UV streams used by that product. Cache the
near-building triangles in site coordinates. No road or garden imagery is
pasted on the ground, and mesh noise cannot change a building's shadow.
"""
import hashlib
import mmap
import re
import shutil
import tempfile
from zipfile import ZipFile

import numpy as np
from PIL import Image
from rasterio.features import rasterize
from rasterio.transform import from_origin
from scipy.spatial import cKDTree
import shapely


def arrays(data, key, width, dtype):
    """The arrays in each tile can each occupy hundreds of megabytes."""
    marker = data.find(b'-' + key + b'-array"')
    if marker < 0:
        raise ValueError(f'No {key!r} in textured survey')
    start = data.find(b'>', marker)
    end = data.find(b'</float_array>', start)
    if start < marker or end < start:
        raise ValueError('Incomplete survey array')
    count = int(re.search(rb'count="(\d+)"', data[marker:start])[1])
    target = np.empty(count, dtype=dtype)
    at = 0
    start += 1
    while start < end:
        limit = min(start + 8*1024**2, end)
        if limit != end:
            limit = data.find(b' ', limit, end)
            if limit < 0:
                limit = end
        a = np.fromstring(data[start:limit], dtype=dtype, sep=' ')
        target[at:at+len(a)] = a
        at += len(a)
        start = limit + 1
    if at != count or count % width:
        raise ValueError(f'Invalid {key!r} count in textured survey')
    return target.reshape(-1, width)


def mask_for(bodies):
    """Filter the large tile with a conservative plan-space building mask."""
    shapes = []
    for t in bodies.values():
        points = t[:, :, [0, 2]].reshape(-1, 2)
        shapes.append(shapely.MultiPoint(points).convex_hull.buffer(2.2))
    bounds = shapely.total_bounds(shapes)
    lo, hi = np.floor(bounds[:2]), np.ceil(bounds[2:])
    w, h = ((hi-lo)*4).astype('i4')
    mask = rasterize(shapes, out_shape=(h, w), all_touched=True,
                     transform=from_origin(lo[0], hi[1], .25, .25))

    def select(xyz):
        x = np.floor((xyz[:, 0]-lo[0])*4).astype('i4')
        z = np.floor((hi[1]-xyz[:, 2])*4).astype('i4')
        inside = (x >= 0) & (x < w) & (z >= 0) & (z < h)
        inside[inside] = mask[z[inside], x[inside]]
        return inside
    return select


def crop(source, cache, origin, select, key):
    xyz, uv, mat = [], [], []
    with ZipFile(source) as archive, tempfile.TemporaryFile(
            dir=cache.parent) as tmp:
        name, = (f for f in archive.namelist() if f.endswith('.dae'))
        with archive.open(name) as stream:
            shutil.copyfileobj(stream, tmp, 2**20)
        tmp.flush()
        with mmap.mmap(tmp.fileno(), 0, access=mmap.ACCESS_READ) as data:
            # Convert global coordinates in double precision before casting.
            points = arrays(data, b'position', 3, np.float64)
            points -= origin
            points = points[:, [0, 2, 1]].astype('f4')
            points[:, 2] *= -1
            keep = select(points)
            coords = arrays(data, b'uv', 2, np.float32)
            pos = data.find(b'<triangles ')
            while pos != -1:
                start = data.find(b'<p>', pos)
                end = data.find(b'</p>', start)
                if start < pos or end < start:
                    raise ValueError(f'Incomplete faces in {source.name}')
                header = data[pos:start]
                k = int(re.search(rb'material="mat-(\d+)"', header)[1])
                n = int(re.search(rb'count="(\d+)"', header)[1])
                if (b'offset="2"' in header or b'offset="1"' not in header
                        or k > 32767):
                    raise ValueError(f'Unexpected vertex streams in {name}')
                pair = np.fromstring(data[start+3:end], dtype='i4',
                                     sep=' ').reshape(n, 3, 2)
                if (pair < 0).any():
                    raise ValueError(f'Negative index in {name}')
                sub = pair[keep[pair[:, :, 0]].all(axis=1)]
                if len(sub):
                    xyz.append(points[sub[:, :, 0]])
                    q = coords[sub[:, :, 1]]
                    q -= np.floor(np.median(q, axis=(0, 1)))
                    uv.append(q)
                    mat.append(np.full(len(q), k, 'u2'))
                pos = data.find(b'<triangles ', end)
    if not mat:
        raise ValueError(f'No nearby facades in {source.name}')
    tmp = cache.with_suffix('.partial.npz')
    np.savez(tmp, key=key, xyz=np.vstack(xyz), uv=np.vstack(uv),
             mat=np.hstack(mat))
    tmp.replace(cache)
    print(source.name, sum(map(len, mat)), 'textured triangles', flush=True)


def tiles(site, bodies):
    # A cached subset has already been translated to this site's local
    # frame and clipped by this set of buildings. Invalidate it on either
    # change, even if the source tile is older than its processed copy.
    origin = [site.e, site.n, site.h]
    stamp = hashlib.sha256(np.array([1, *origin], '<f8'))
    for k in sorted(bodies):
        stamp.update(np.asarray(bodies[k], dtype='<f4').tobytes())
    select = mask_for(bodies)
    paths = site.config['building_photos']
    cache = site.scratch / 'surfaces'
    cache.mkdir(exist_ok=True)
    if len({(site.scratch / p).stem for p in paths}) < len(paths):
        raise ValueError('Survey tiles must have distinct names')
    for path in paths:
        path = site.scratch / path
        info = path.stat()
        key = f'{stamp.hexdigest()}:{path}:{info.st_size}:{info.st_mtime_ns}'
        stored = cache / (path.stem+'.npz')
        current = False
        if stored.exists():
            with np.load(stored) as data:
                current = str(data.get('key')) == key
        if not current:
            crop(path, stored, origin, select, key)
        yield path, stored


def unit(v):
    return v / np.maximum(np.linalg.norm(v, axis=-1, keepdims=True), 1e-10)


def normals(t):
    return np.cross(t[:, 1]-t[:, 0], t[:, 2]-t[:, 0])


class Panel:
    """One plane and its neighbours, in metres relative to the project."""

    def __init__(self, number, t):
        self.number = number
        self.t = t
        n = unit(normals(t).sum(0))
        u = unit(np.cross(n, [0., 1., 0.]))
        if abs(n[1]) > .9999:
            u = unit(np.cross([0., 0., 1.], n))
        v = np.cross(n, u)
        self.basis = np.stack((u, v, n), axis=1).astype('f4')
        self.original = t @ self.basis
        self.lo = self.original.min((0, 1))
        self.hi = self.original.max((0, 1))
        self.centre = self.basis @ ((self.lo+self.hi)*.5)
        self.radius = np.linalg.norm(self.hi-self.lo)*.5
        self.is_roof = n[1] > .25
        self.dist = np.linalg.norm(self.centre[[0, 2]])
        self.facing = -n @ unit(self.centre)
        # Reserve the greatest density for nearby walls looking into the
        # yard. Mipmaps handle the overhead and district views.
        self.weight = (1.13 if self.facing > .15 else .81)
        if self.is_roof:
            self.weight = .73
        if self.dist > 80:
            self.weight *= .73
        if self.dist < 48:
            self.weight *= 1.18
        self.weight *= np.clip(self.radius / 1.35, .39, 1.)

    def rescale(self, density):
        self.scale = self.weight*density
        self.margin = 4
        w, h = np.ceil((self.hi-self.lo)[:2]*self.scale).astype(int)
        self.width = w + self.margin*2 + 1
        self.height = h + self.margin*2 + 1

    def pixels(self, local):
        return (local[:, :, :2]-self.lo[:2])*self.scale+self.margin

    def uv(self, dimensions):
        shift = np.array([self.left+.5, self.top+.5])
        return (self.pixels(self.original)+shift)/dimensions

    def take(self, a):
        return a[self.top:self.top+self.height, self.left:self.left+self.width]


def planar_groups(bodies):
    for number, tri in bodies.items():
        n = normals(tri)
        n0 = unit(n)
        d = (n0*tri[:, 0]).sum(1)
        # Ignore downward faces under the ground. Keep tiny duplicated
        # bevels in a single group where their projections coincide.
        key = np.column_stack((n0*80, d*9)).round().astype(int)
        _, group = np.unique(key, axis=0, return_inverse=True)
        for i in np.unique(group):
            keep = (group.ravel() == i) & (n0[:, 1] > -.40)
            keep &= np.linalg.norm(n, axis=1) > 1e-6
            if keep.any():
                yield Panel(number, tri[keep])


def sheet(planes, preferred=22, limit=4096):
    """Shelf pack with a protected gutter at each mipmapped edge."""
    density = preferred
    while density > .8:
        for p in planes:
            p.rescale(density)
        rows = []
        height = 0
        for p in sorted(planes, key=lambda a: -a.height):
            if p.width > limit:
                height = limit + 1
                break
            for row in rows:
                if row[0]+p.width <= limit:
                    break
            else:
                row = [0, height]
                rows.append(row)
                height += p.height
            p.left, p.top = row
            row[0] += p.width
        if height <= limit:
            print(len(planes), 'planes on', limit, 'x', height, 'at',
                  round(density, 1), 'px/m', flush=True)
            return limit, (height+15)//16*16
        density *= .94
    raise ValueError('Too many building planes for this site')


def raster(t, width, height):
    """Yield pixel centres, triangle numbers and barycentric weights."""
    a = np.maximum(0, np.ceil(t.min(1)).astype('i4'))
    b = np.minimum([width-1, height-1], np.floor(t.max(1)).astype('i4'))
    nx, ny = np.maximum(b-a+1, 0).T
    counts = nx*ny
    ends = np.cumsum(counts)
    lo = 0
    while lo < len(t):
        first = 0 if not lo else ends[lo-1]
        hi = max(lo + 1, np.searchsorted(ends, first+200000, side='right'))
        ids = np.repeat(np.arange(lo, hi), counts[lo:hi])
        lo = hi
        if not len(ids):
            continue
        j = np.arange(len(ids))+first-ends[ids]+counts[ids]
        x = j % nx[ids] + a[ids, 0]
        y = j // nx[ids] + a[ids, 1]
        u = t[ids, 1]-t[ids, 0]
        v = t[ids, 2]-t[ids, 0]
        d = np.column_stack((x, y))-t[ids, 0]
        det = u[:, 0]*v[:, 1]-u[:, 1]*v[:, 0]
        ok = abs(det) > 1e-7
        det[~ok] = 1
        s = (d[:, 0]*v[:, 1]-d[:, 1]*v[:, 0])/det
        r = (u[:, 0]*d[:, 1]-u[:, 1]*d[:, 0])/det
        ok &= (s >= -1e-5) & (r >= -1e-5) & (s+r <= 1.00001)
        if ok.any():
            weight = np.column_stack((1-s-r, s, r)).astype('f4')
            yield y[ok], x[ok], ids[ok], weight[ok]


class Projection:
    """Assign the closest sufficiently parallel municipal surface to each
    facade texel, then read the original atlases one at a time."""

    def __init__(self, size):
        w, h = size
        self.cost = np.full((h, w), np.inf, 'f4')
        self.image = np.zeros((h, w, 3), 'u1')

    def tile(self, planes, path, cache):
        with np.load(cache) as data:
            t, uv, mat = data['xyz'], data['uv'], data['mat']
        n = unit(normals(t))
        tree = cKDTree(t.mean(1))
        source = np.full_like(self.cost, -1, dtype='i2')
        query = np.empty((*self.cost.shape, 2), 'f4')
        for p in planes:
            indices = np.asarray(tree.query_ball_point(p.centre, p.radius+2),
                                 dtype='i4')
            if not len(indices):
                continue
            depth = unit(p.basis[:, 2])
            facing = n[indices] @ depth
            indices = indices[facing > .23]
            if not len(indices):
                continue
            local = t[indices] @ p.basis
            lo, hi = local.min(axis=1), local.max(axis=1)
            overlap = (lo[:, :2] <= p.hi[:2]+.32).all(1)
            overlap &= (hi[:, :2] >= p.lo[:2]-.32).all(1)
            overlap &= (lo[:, 2] < p.hi[2]+1.25)
            overlap &= (hi[:, 2] > p.lo[2]-1.25)
            if not overlap.any():
                continue
            local, indices = local[overlap], indices[overlap]
            local[:, :, 2] -= (p.hi[2]+p.lo[2])*.5
            projected = p.pixels(local)
            for y, x, tri, weights in raster(projected, p.width, p.height):
                y += p.top
                x += p.left
                d = np.einsum('ij,ij->i', weights, local[tri, :, 2])
                idx = indices[tri]
                # Resolve folded edges and surfaces behind the wall.
                score = (np.abs(d)+.21*(1-n[idx] @ depth)).astype('f4')
                keep = (score < 1.17) & (score < self.cost[y, x])
                if not keep.any():
                    continue
                y, x = y[keep], x[keep]
                score, idx = score[keep], idx[keep]
                np.minimum.at(self.cost, (y, x), score)
                take = self.cost[y, x] == score
                y, x, idx = y[take], x[take], idx[take]
                source[y, x] = mat[idx]
                query[y, x] = np.einsum('ij,ijk->ik', weights[keep][take],
                                        uv[idx])
        self.sample(path, source, query)

    def sample(self, path, source, query):
        y, x = np.where(source >= 0)
        order = np.argsort(source[y, x], kind='stable')
        y, x = y[order], x[order]
        ids = source[y, x]
        split = np.r_[0, np.flatnonzero(ids[1:] != ids[:-1])+1, len(ids)]
        print(path.name, len(ids), 'reprojected pixels', flush=True)
        if not len(ids):
            return
        with ZipFile(path) as archive:
            for start, end in zip(split[:-1], split[1:]):
                key = f'.{1001+int(ids[start])}.jpg'
                filename, = (s for s in archive.namelist() if s.endswith(key))
                j, i = y[start:end], x[start:end]
                with archive.open(filename) as stream, Image.open(stream) as im:
                    # Use less memory on survey pages with only a few
                    # fragments. The default sample density is 22 px/m.
                    if len(i) < 16000:
                        im.draft('RGB', (2048, 2048))
                    elif len(i) < 48000:
                        im.draft('RGB', (4096, 4096))
                    rgb = np.asarray(im.convert('RGB'))
                h, w = rgb.shape[:2]
                u, v = query[j, i].T
                col = np.clip((u*w).astype(int), 0, w-1)
                row = np.clip(((1-v)*h).astype(int), 0, h-1)
                self.image[j, i] = rgb[row, col, :3]
                del rgb


def wall_finish(panel, photo, cost, cfg):
    """Estimate unlit colour. Fill small capture gaps from the nearest
    surface, fade larger holes to the panel's own representative paint."""
    from scipy import ndimage as ndi

    image = photo.astype('f4')
    r, g, b = image.transpose(2, 0, 1)
    plant = (g > r*1.13 + 8) & (g > b*1.1 + 6)
    valid = (cost < 1.) & ~plant & (r+g+b > 75)
    defaults = [147, 145, 138] if panel.is_roof else [192, 178, 153]
    desired = cfg.get('roof_tint' if panel.is_roof else 'wall_tint')
    if not valid.any():
        return np.full_like(photo, desired or defaults)
    samples = image[valid]
    base = np.percentile(samples, 70, axis=0)
    # North faces have a strong colour cast from the sky. A neutral backing
    # estimate prevents applying that blue shade twice during rendering.
    if desired:
        gain = np.clip(np.asarray(desired) / base, .68, 2.45)
    else:
        mean = float(base.mean())
        cool = np.array([1.13, 1., .86]) if base[2] > base[0] else 1.
        target = 157 if panel.is_roof else 186
        gain = np.clip((target / max(mean, 85))**.81, .81, 1.73) * cool
    image *= gain
    fill = np.median(samples, axis=0)*gain
    if not valid.all():
        d, indices = ndi.distance_transform_edt(~valid, return_indices=True)
        amount = np.clip((d-panel.scale*.12)/max(1., panel.scale*.57), 0, 1)
        image = image[tuple(indices)]
        image += (fill - image)*amount[:, :, None]
    # Extend the actual face colours through a gutter so adjacent patches
    # in the atlas cannot show as bright cracks in the roof.
    for a in (image, image.swapaxes(0, 1)):
        a[:panel.margin] = a[panel.margin]
        a[-panel.margin:] = a[-panel.margin-1]
    return np.clip(image, 15, 248).astype('u1')


def write_street(site, planes, size, raw, cost):
    import pack
    atlas = np.zeros_like(raw)
    details = site.config.get('facades', {})
    tri, uv = [], []
    for p in planes:
        cfg = details.get(str(p.number), {})
        if cfg.get('type') == 'workshop':
            continue  # Keep the newer, annotated cement and timber surface.
        p.take(atlas)[:] = wall_finish(p, p.take(raw), p.take(cost), cfg)
        tri.extend(p.t)
        uv.extend(p.uv(size))
    pack.texture(site.out / 'street.rgb', atlas)
    pack.triangle_soup(site.out / 'street.mesh', tri, uv=np.asarray(uv))


def street(site, bodies):
    """Reuse the geometric projection while changing the surface finishes."""
    planes = list(planar_groups(bodies))
    size = sheet(planes)
    sources = list(tiles(site, bodies))
    stamp = hashlib.sha256()
    stamp.update(np.array([1, site.e, site.n, site.h, *size], '<f8'))
    for src, stored in sources:
        stamp.update(f'{src}:{stored.stat().st_mtime_ns}'.encode())
    for p in planes:
        stamp.update(np.array([p.number, p.left, p.top, p.width, p.height,
                               p.scale], '<f4'))
        stamp.update(p.t.tobytes())
    key = stamp.hexdigest()
    pixels = site.scratch / 'surfaces' / 'reprojected.npz'
    if pixels.exists():
        with np.load(pixels) as data:
            if key == str(data['key']):
                write_street(site, planes, size, data['rgb'], data['cost'])
                return
    projection = Projection(size)
    for path, cache in sources:
        projection.tile(planes, path, cache)
    tmp = pixels.with_suffix('.partial.npz')
    np.savez(tmp, key=key, rgb=projection.image, cost=projection.cost)
    tmp.replace(pixels)
    write_street(site, planes, size, projection.image, projection.cost)
