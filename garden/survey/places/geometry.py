"""Local frames and fabrication primitives for hand measured site details.

World axes are east, up, south. Angles run from east towards south in
radians. All lengths and offsets use metres. Each station starts with a
fresh random stream so reworking one has no effect on another.
"""
from collections import defaultdict
from functools import lru_cache
from math import cos, sin, tau

import numpy as np

import pack
from .finishes import atlas, swatch

X, Y, Z = np.eye(3)


def unit(v):
    return v / np.maximum(np.linalg.norm(v, axis=-1, keepdims=True), 1e-10)


def yaw(a):
    c, s = cos(a), sin(a)
    return np.array([[c, 0, s], [0, 1, 0], [-s, 0, c]])


def basis(a, b, up):
    along = unit(b-a)
    across = unit(np.cross(along, up))
    if across @ across < .5:
        across = unit(np.cross(along, X if abs(along[0]) < .8 else Z))
    return np.array([along, np.cross(across, along), across])


def grid_indices(n, m):
    first = np.arange(n*m).reshape(n, m)[:-1, :-1]
    return (first.reshape(-1, 1) +
            [0, m, m+1, 0, m+1, 1]).reshape(-1, 3)


def patch_normals(tri, soft):
    """Share normals across UV seams within a single curved surface.

    Contributions are area weighted. Neighbouring timbers and separate
    cushions may touch at a vertex without sharing a tangent plane.
    """
    cross = np.cross(tri[:, 1]-tri[:, 0], tri[:, 2]-tri[:, 0])
    normals = np.repeat(unit(cross)[:, None, :], 3, axis=1)
    for patch in soft:
        p = tri[patch].reshape(-1, 3)
        vertices, ids = np.unique(p.round(5), axis=0, return_inverse=True)
        ids = ids.ravel()
        total = np.zeros_like(vertices)
        np.add.at(total, ids, np.repeat(cross[patch], 3, axis=0))
        shared = unit(total)[ids].reshape(-1, 3, 3)
        valid = np.linalg.norm(shared, axis=2) > .99
        normals[patch][valid] = shared[valid]
    return normals


@lru_cache(maxsize=64)
def grid_data(n, m):
    uv = np.mgrid[0:1:complex(n), 0:1:complex(m)].reshape(2, -1).T
    return grid_indices(n, m), uv


class Yard:
    def __init__(self, grid):
        self.grid = grid
        self.layers = defaultdict(list)
        self.walls = []
        self.solids = []
        self.floors = []
        self.rng = np.random.default_rng(42)

    def level(self, x, z):
        """Use the same diagonal as Grid::sample in the application."""
        g = self.grid
        nz, nx = g.data.shape
        u, v = (x-g.x)/g.spacing, (z-g.z)/g.spacing
        if not (0 <= u <= nx-1 and 0 <= v <= nz-1):
            raise ValueError(f'Outside plot grid at {x}, {z}')
        i, j = min(int(u), nx-2), min(int(v), nz-2)
        u, v = u-i, v-j
        a, b = g.data[j, i:i+2]
        c, d = g.data[j+1, i:i+2]
        return float(a*(1-u-v)+b*u+c*v if u+v <= 1 else
                     b*(1-v)+c*(1-u)+d*(u+v-1))

    def frame(self, x, z, angle=0, height=None, layer='body'):
        h = self.level(x, z) if height is None else height
        return Frame(self, [x, h, z], yaw(angle), layer)

    def write_layer(self, path, layer):
        items = self.layers.get(layer)
        if not items:
            path.unlink(missing_ok=True)
            return
        data, rgb, uv, smooth = zip(*items)
        tri = np.concatenate(data)
        bounds = np.cumsum([0]+[len(a) for a in data])
        parts = [slice(bounds[i], bounds[i+1]) for i, flag in
                 enumerate(smooth) if flag]
        normals = patch_normals(tri, parts) if parts else None
        pack.triangle_soup(path, tri, np.concatenate(rgb),
                           np.concatenate(uv), normals)

    def write_objects(self, out, names=()):
        with (out/'places.txt').open('w') as f:
            for name in names:
                print('place', name, file=f)
            for wall in self.walls:
                print('wall', *(f'{p:.5f}' for p in wall), file=f)
            for block in self.solids:
                print('solid', *(f'{p:.5f}' for p in block), file=f)
            for floor in self.floors:
                print('floor', *(f'{p:.5f}' for p in floor), file=f)

    def _write(self, out, base, names):
        extra = ('roof', 'cloth', 'roof-cloth', 'summer')
        allowed = {'body', *extra}
        if base == 'street':
            allowed.add('shade')
        unknown = self.layers.keys() - allowed
        if unknown:
            raise ValueError(f'Unsupported detail layers: {sorted(unknown)}')
        if not self.layers.get('body'):
            raise ValueError('No site details')
        self.write_layer(out/(base+'.mesh'), 'body')
        for layer in extra:
            self.write_layer(out/('places-'+layer+'.mesh'), layer)
        pack.texture(out/(base+'.rgb'), atlas())
        self.write_objects(out, names)

    def write_street(self, out):
        """Use an optional 'shade' proxy for the fixed body. Roofs,
        translucent fabric and summer foliage share the street atlas.
        """
        self._write(out, 'street', ())
        shadow = self.layers.get('shade') or self.layers['body']
        with (out/'roofs.bin').open('wb') as f:
            for tri, *_ in shadow:
                np.asarray(tri, dtype='<f4').tofile(f)

    def write(self, out, names=()):
        """Use the body and roof triangles directly for light and picking."""
        self._write(out, 'places', names)


class Frame:
    def __init__(self, yard, origin, axes, layer):
        self.yard, self.origin = yard, np.asarray(origin)
        self.axes, self.layer = axes, layer
        self.rng = yard.rng

    def point(self, pts):
        return self.origin + np.asarray(pts) @ self.axes

    def at(self, centre=(0, 0, 0), angle=0, layer=None, axes=None):
        axes = yaw(angle) if axes is None else np.asarray(axes)
        return Frame(self.yard, self.point(centre), axes @ self.axes,
                     layer or self.layer)

    def ground(self, x, z):
        a, b, c = self.point((x, 0, z))
        return self.yard.level(a, c)-b

    def wall(self, a, b):
        # Keep low rims, tools and foliage out of the navigation mesh.
        pts = self.point([[a[0], 0, a[1]], [b[0], 0, b[1]]])
        self.yard.walls.append(pts[:, [0, 2]].reshape(-1))

    def obstacle(self, centre, width, depth, top, bottom=0):
        if width <= 0 or depth <= 0 or top <= bottom:
            raise ValueError('Invalid solid')
        a, b = centre
        p, q = self.point([(a-width/2, 0, b), (a+width/2, 0, b)])
        self.yard.solids.append((p[0], p[2], q[0], q[2], depth,
                                 p[1]+bottom, p[1]+top))

    def floor(self, centre, width, depth, top):
        """A low, level step or deck. Keep the soil underneath intact."""
        if width <= 0 or depth <= 0:
            raise ValueError('Invalid floor')
        a, b = centre
        p, q = self.point([(a-width/2, top, b), (a+width/2, top, b)])
        if abs(p[1]-q[1]) > 1e-5 or abs(self.axes[2, 1]) > 1e-5:
            raise ValueError('A floor must be level')
        self.yard.floors.append((p[0], p[2], q[0], q[2], depth, p[1]))

    def faces(self, points, indices, color, finish='plain', uv=None,
              smooth=False):
        pts = self.point(np.asarray(points).reshape(-1, 3))
        ix = np.asarray(indices).reshape(-1, 3)
        if uv is None:
            uv = np.full((len(pts), 2), .5)
        colors = np.broadcast_to(np.asarray(color).reshape(-1, 3), pts.shape)
        tile = swatch(finish, np.asarray(uv).reshape(-1, 2))
        self.yard.layers[self.layer].append(
            (pts[ix], colors[ix], tile[ix], smooth))

    def surface(self, points, color, finish='plain', uv=None, smooth=False):
        shape = np.shape(points)
        indices, coords = grid_data(*shape[:2])
        self.faces(points, indices, color, finish,
                   coords if uv is None else uv, smooth)

    def quad(self, a, b, c, d, color, finish='plain', uv=None):
        self.faces([a, b, c, d], [0, 1, 2, 0, 2, 3], color, finish,
                   [(0, 0), (1, 0), (1, 1), (0, 1)] if uv is None else uv)


    def section(self, start, end, profile, color, finish='plain',
                up=Y, caps=True):
        """Extrude a clockwise profile in the vertical and lateral axes."""
        a, b = np.asarray(start), np.asarray(end)
        p = self.at(a, axes=basis(a, b, up))
        yz = np.asarray(profile)
        n = len(yz)
        yz = np.vstack([yz, yz[0]])
        points = np.zeros((2, n+1, 3))
        points[:, :, 1:] = yz
        points[1, :, 0] = np.linalg.norm(b-a)
        edge = np.linalg.norm(np.diff(yz, axis=0), axis=1)
        # Keep the grain parallel to each board and change the cut for
        # successive pieces. Adjacent faces share texture coordinates.
        uv = np.zeros((2, n+1, 2))
        u, v = self.rng.uniform(0, .24, 2)
        uv[0, :, 0], uv[1, :, 0] = u, .75+u
        uv[:, 1:, 1] = .75*np.cumsum(edge)/edge.sum()
        uv[:, :, 1] += v
        p.surface(points, color, finish, uv)
        if caps:
            c = np.arange(1, n-1)
            fan = np.column_stack((c*0, c, c+1))
            end = 'grain' if finish in ('pine', 'greywood') else finish
            tex = (yz-yz.min(axis=0))/np.maximum(np.ptp(yz, axis=0), 1e-8)
            for i, face in enumerate((fan, fan[:, ::-1])):
                p.faces(points[i], face, np.asarray(color)*.88, end, tex)

    def beam(self, a, b, height, depth, color, finish='pine', bevel=0,
             up=Y):
        h, d = height/2, depth/2
        if min(h, d) <= 0 or np.linalg.norm(np.subtract(a, b)) < 1e-6:
            raise ValueError(f'Invalid timber {a}, {b}, {height}, {depth}')
        k = min(bevel, .75*h, .75*d)
        profile = ([(-h, -d+k), (-h, d-k), (-h+k, d), (h-k, d),
                    (h, d-k), (h, -d+k), (h-k, -d), (-h+k, -d)] if k
                   else [(-h, -d), (-h, d), (h, d), (h, -d)])
        self.section(a, b, profile, color, finish, up)

    def box(self, at, size, color, finish='pine', bevel=0):
        """The first axis is the long grain, independent of dimensions."""
        w, h, d = size
        self.beam(at-X*(w/2), at+X*(w/2), h, d, color, finish, bevel)

    def lathe(self, profile, color, finish='plain', n=12, arc=(0, tau)):
        """Open surface of revolution about local Y. List height, radius
        from bottom to top on the outside, then back down on the inside.
        """
        a = np.linspace(*arc, n+1)
        h, r = np.asarray(profile).T
        vertices = np.empty((len(h), len(a), 3))
        vertices[:, :, 0] = r[:, None]*np.cos(a)
        vertices[:, :, 1] = h[:, None]
        vertices[:, :, 2] = r[:, None]*np.sin(a)
        self.surface(vertices, color, finish)

    def rod(self, a, b, r, color, finish='plain', n=8, end=None,
            caps=True):
        a, b = np.asarray(a), np.asarray(b)
        l = np.linalg.norm(b-a)
        if l < 1e-6:
            raise ValueError(f'Zero-length rod {a}, {b}')
        p = basis(a, b, Y)
        # Local Y is the rod axis. Rotate the first two axes together.
        f = self.at(a, axes=[-p[1], p[0], p[2]])
        r2 = r if end is None else end
        profile = [(0, r), (l, r2)]
        if caps:
            profile = [(0, 0), *profile, (l, 0)]
        f.lathe(profile, color, finish, n)

    def path(self, points, radius, color, finish='plain', n=7):
        """One continuous tube with parallel-transported cross sections."""
        pts = np.asarray(points, dtype=float)
        radii = np.broadcast_to(radius, (len(pts),))
        steps = unit(np.diff(pts, axis=0))
        tangent = unit(np.vstack((steps[0], steps[:-1]+steps[1:], steps[-1])))
        a = np.linspace(0, tau, n+1)[:, None]
        c, s = np.cos(a), np.sin(a)
        ring = []
        side = basis(pts[0], pts[1], Y)[1]
        for p, r, t in zip(pts, radii, tangent):
            side = unit(side-t*(t @ side))
            ring.append(p+r*(side*c+np.cross(side, t)*s))
        self.surface(ring, color, finish)

    def oval(self, centre, radii, color, finish='plain', n=8):
        t = np.linspace(-np.pi/2, np.pi/2, n//2+1)
        a = np.linspace(0, tau, n+1)
        c = np.cos(t)[:, None]
        pts = np.stack((c*np.cos(a), np.sin(t)[:, None]+0*a,
                        c*np.sin(a)), axis=-1)
        self.surface(centre+pts*radii, color, finish, smooth=n >= 9)
