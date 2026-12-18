"""Source readers for an offline LKS-92 survey. All distances in metres.

All intermediate rasters use the same local axes as the renderer, i.e.
columns run east and rows run south. Subtract the origin in float64 before
narrowing. No source pixels or absolute coordinates belong in the repository.
"""
import json
from pathlib import Path
from zipfile import ZipFile

import laspy
import numpy as np
from pyproj import Proj
import rasterio
from scipy import ndimage as ndi
import shapely
from shapely import affinity


class Site:
    def __init__(self, path):
        path = Path(path).resolve()
        cfg = json.loads(path.read_text())
        self.name = cfg['name']
        self.geo = path.parent / cfg['geography']
        self.survey = path.parent / cfg['survey']
        self.scratch = path.parent / cfg['scratch']
        self.out = path.parent / cfg['output']
        self.city = path.parent / cfg['city']
        self.scratch.mkdir(parents=True, exist_ok=True)
        self.out.mkdir(parents=True, exist_ok=True)
        self.e, self.n, self.h = cfg['origin']
        self.lat, self.lon = cfg['latitude'], cfg['longitude']
        self.convergence = Proj('EPSG:3059').get_factors(
            self.lon, self.lat).meridian_convergence
        corners = json.loads((self.survey / 'data/plot.json').read_text())
        self.lot = shapely.Polygon([(x, -north) for x, north in corners])
        self.config = cfg

    def local(self, polygon):
        return affinity.affine_transform(
            polygon, [1, 0, 0, -1, -self.e, self.n])

    def bbox(self, window):
        x1, z1, x2, z2 = window
        return self.e+x1, self.n-z2, self.e+x2, self.n-z1

    def dtm(self):
        with rasterio.open(self.geo / 'derived/dtm_1m.tif') as r:
            assert r.crs.to_epsg() == 3059 and r.res == (1, 1)
            ground = r.read(1, masked=True).filled(np.nan) - self.h
            return Grid(ground, r.bounds.left+.5-self.e,
                        self.n-r.bounds.top+.5, 1.)

    def terrain(self):
        with rasterio.open(self.survey / 'survey/Kalna-terrain.tif') as r:
            assert r.crs.to_epsg() == 3059
            h = r.read(1, masked=True).filled(np.nan) - self.h
            return Grid(h, r.bounds.left+r.res[0]/2-self.e,
                        self.n-r.bounds.top+r.res[1]/2, r.res[0])

    def city_roofs(self):
        """Read coordinates of the official multipatch, including roof slopes.

        The GML carries northing, easting, height, in that order. Unlike
        OBJ its coordinate origin is unambiguous. Faces are triangles,
        apart from a few small convex panels and collapsed rings.
        """
        cache = self.scratch / 'city-triangles.npz'
        if cache.exists() and cache.stat().st_mtime >= self.city.stat().st_mtime:
            return dict(np.load(cache))
        verts, ids, n = [], [], 0
        with ZipFile(self.city) as archive:
            name, = [f for f in archive.namelist() if f.endswith('.gml')]
            with archive.open(name) as stream:
                # The municipal export puts one posList on each line.
                for line in stream:
                    if b'<core:cityObjectMember>' in line:
                        n += 1
                    if b'<gml:posList>' not in line:
                        continue
                    data = line.split(b'<gml:posList>')[1].split(b'<')[0]
                    ring = np.fromstring(data, sep=' ').reshape(-1, 3)
                    if len(ring) < 4:
                        continue
                    if not np.allclose(ring[0], ring[-1], rtol=0, atol=.0005):
                        raise ValueError(f'Open CityGML ring in object {n}')
                    for j in range(1, len(ring)-2):
                        verts.append([ring[0], ring[j], ring[j+1]])
                        ids.append(n)
        if not verts:
            raise ValueError('Missing CityGML coordinates')
        tri = (np.asarray(verts) - [self.n, self.e, self.h])[:, :, [1, 2, 0]]
        tri[:, :, 2] *= -1
        # FME writes N,E,Z rather than E,N,Z. Check winding against
        # the horizontal bottom faces and reverse per building if needed.
        ids = np.asarray(ids, dtype=np.int32)
        normal = np.cross(tri[:, 1]-tri[:, 0], tri[:, 2]-tri[:, 0])
        ok = np.linalg.norm(normal, axis=-1) > 1e-6
        tri, normal, ids = tri[ok], normal[ok], ids[ok]
        volume = np.bincount(ids, np.sum(tri[:, 0]*normal, axis=1))
        flip = volume[ids] < 0
        tri[flip] = tri[flip, ::-1]
        data = dict(tri=tri.astype('f4'), ids=ids)
        np.savez(cache, **data)
        return data


class Grid:
    """Samples are at x,z + integer multiples of spacing, including endpoints."""
    def __init__(self, data, x, z, spacing):
        self.data, self.x, self.z, self.spacing = data, x, z, spacing

    def __call__(self, x, z, order=1):
        col, row = np.broadcast_arrays((x-self.x)/self.spacing,
                                        (z-self.z)/self.spacing)
        v = ndi.map_coordinates(self.data, [row.ravel(), col.ravel()],
                                order=order, mode='nearest')
        return v.reshape(row.shape)

    def mesh(self):
        rows, cols = self.data.shape
        return np.meshgrid(self.x+np.arange(cols)*self.spacing,
                           self.z+np.arange(rows)*self.spacing)

    def bounds(self):
        return (self.x, self.z,
                self.x+(self.data.shape[1]-1)*self.spacing,
                self.z+(self.data.shape[0]-1)*self.spacing)

    def serialize(self, name):
        if not np.all(np.isfinite(self.data)):
            raise ValueError(f'Missing samples in {name}')
        with open(name, 'wb') as f:
            np.asarray([self.data.shape[1], self.data.shape[0]], '<u4').tofile(f)
            np.asarray([self.x, self.z, self.spacing], '<f4').tofile(f)
            self.data.astype('<f4').tofile(f)


def lidar(site):
    """Preserve measured hits rather than resampling the bare soil as trees.

    Regional tops use the national scan. The municipal survey supersedes
    that scan where present, including its open areas. Keep separate layers
    for roof checks, the terrain interpolation and crown fitting.
    """
    dtm = site.dtm()
    assert np.isfinite(dtm.data).all()
    fine = (-192., -288., .5, (1025, 1025))
    area = (dtm.x-.5, dtm.z-.5, 2., (2500, 2500))
    lasers = (sorted((site.survey / 'data').glob('*.las')) +
              sorted((site.scratch / 'municipal').glob('*.las')))
    region = sorted((site.geo / 'lidar').glob('*.las'))
    cache = site.scratch / 'cloud.npz'
    if (cache.exists() and cache.stat().st_mtime >=
            max(p.stat().st_mtime for p in lasers+region)):
        return dict(np.load(cache))

    grid = np.zeros(fine[3], dtype='f4')
    ground = np.zeros_like(grid)
    count = np.zeros_like(grid, dtype='i4')
    roof = np.zeros_like(grid)
    coverage = np.zeros_like(grid, dtype=bool)
    summit = np.zeros(area[3], dtype='f4')
    n = 0
    for municipal, files in ((False, region), (True, lasers)):
        for path in files:
            with laspy.open(path) as src:
                print(path.name, src.header.point_count, flush=True)
                n += src.header.point_count
                for pts in src.chunk_iterator(1000000):
                    label = np.asarray(pts.classification)
                    x = np.asarray(pts.x)-site.e
                    z = site.n-np.asarray(pts.y)
                    h = (np.asarray(pts.z)-site.h).astype('f4')
                    plant = (label == 5) | (label == 4)
                    x0, z0, step, (rows, cols) = area
                    if not municipal:
                        u = np.floor((x[plant]-x0)/step).astype('i4')
                        v = np.floor((z[plant]-z0)/step).astype('i4')
                        ok = (u >= 0) & (v >= 0) & (u < cols) & (v < rows)
                        np.maximum.at(summit, (v[ok], u[ok]),
                                      h[plant][ok]+50)
                    x0, z0, step, (rows, cols) = fine
                    local = ((x >= x0) & (x < x0+(cols-1)*step)
                             & (z >= z0) & (z < z0+(rows-1)*step))
                    if not local.any():
                        continue
                    u = np.rint((x[local]-x0)/step).astype('i4')
                    v = np.rint((z[local]-z0)/step).astype('i4')
                    h, label, plant = h[local], label[local], plant[local]
                    if municipal:
                        fresh = ~coverage[v, u]
                        grid[v[fresh], u[fresh]] = 0
                        coverage[v, u] = True
                        soil = np.isin(label, [2, 11, 17])
                        np.add.at(ground, (v[soil], u[soil]), h[soil])
                        np.add.at(count, (v[soil], u[soil]), 1)
                        buildings = label == 6
                        np.maximum.at(roof, (v[buildings], u[buildings]),
                                      h[buildings]+50)
                    np.maximum.at(grid, (v[plant], u[plant]), h[plant]+50)
    # Reconstruct a continuous ground surface inside the dense flight
    # swath. Limit the radius of infill under roofs to avoid pulling in
    # a ridge across a courtyard or across the back of the cemetery.
    G = Grid(ground, *fine[:3])
    x, z = G.mesh()
    coarse = dtm(x, z)
    dist, nearest = ndi.distance_transform_edt(count == 0, return_indices=True)
    observed = ground/np.maximum(count, 1)
    fill = ndi.gaussian_filter(observed[tuple(nearest)], sigma=1.3)
    weight = np.clip(1.-dist/14, 0., 1.)
    ground = (weight*fill+(1-weight)*coarse).astype('f4')
    measured = site.terrain()
    l, t, r, b = measured.bounds()
    inside = np.clip(np.minimum.reduce((x-l, r-x, z-t, b-z))/4, 0., 1.)
    ground += (measured(x, z)-ground)*inside
    # Absolute values carry a 50 m offset until absent hits are removed.
    canopy = np.clip(grid-50-ground, 0, 40)
    canopy[canopy < 2.] = 0
    summits = np.clip(summit-50-dtm.data.reshape(2500, 2, 2500, 2)
                      .mean(axis=(1, 3)), 0, 40)
    pack = dict(ground=ground, canopy=canopy, roof=roof-50,
                coverage=coverage, area=summits, hits=n,
                fine=fine[:3], region=(area[0]+1, area[1]+1, area[2]))
    np.savez(cache, **pack)
    return pack


if __name__ == '__main__':
    import sys
    s = Site(sys.argv[1])
    if 'lidar' in sys.argv:
        d = lidar(s)
        print(d['hits'], 'points')
    if 'city' in sys.argv:
        d = s.city_roofs()
        print(len(np.unique(d['ids'])), len(d['tri']), 'triangles')
