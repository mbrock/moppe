"""Fit nested ground meshes to national and municipal elevation samples."""
import sys

from affine import Affine
import numpy as np
from PIL import Image
import pyogrio
from rasterio import features
from rasterio.windows import from_bounds
import rasterio
from scipy import ndimage as ndi
import shapely

import pack
from source import Grid, Site, lidar


def plan_layers(site):
    """Keep the original OSM geometry in a separate, attributed layer."""
    src = site.geo / 'osm/riga_core.gpkg'
    box = site.bbox(site.dtm().bounds())
    polygons = pyogrio.read_dataframe(src, layer='multipolygons', bbox=box)
    ways = pyogrio.read_dataframe(src, layer='lines', bbox=box)
    green, paths, asphalt, major, buildings, water = [], [], [], [], [], []
    rail, park, walks, soft, cemetery, notes = [], [], [], [], [], []
    for p in polygons.itertuples():
        if isinstance(p.building, str):
            buildings.append(p.geometry)
        if p.landuse == 'cemetery':
            cemetery.append(p.geometry)
            if isinstance(p.name, str):
                a = site.local(p.geometry).representative_point()
                notes.append((a.x, a.y, p.name))
        elif p.leisure in ('park', 'garden'):
            park.append(p.geometry)
        elif p.landuse in ('grass', 'meadow', 'forest', 'recreation_ground'):
            green.append(p.geometry)
        elif p.natural == 'water' or p.landuse == 'reservoir':
            water.append(p.geometry)
    for way in ways.itertuples():
        if isinstance(way.railway, str):
            rail.append(way.geometry.buffer(1.38))
        if way.highway in ('primary', 'secondary', 'trunk', 'motorway'):
            major.append(way.geometry.buffer(5.25))
        if way.highway in ('tertiary', 'residential', 'living_street',
                           'unclassified', 'tertiary_link'):
            w = 3.48 if way.highway == 'tertiary' else 2.92
            asphalt.append(way.geometry.buffer(w))
        if way.highway == 'service':
            soft.append(way.geometry.buffer(1.91))
        if way.highway in ('footway', 'pedestrian', 'steps', 'cycleway'):
            walks.append(way.geometry.buffer(1.02))
        if way.highway in ('path', 'track', 'bridleway'):
            paths.append(way.geometry.buffer(.82))
    def layer(items):
        return [site.local(i) for i in items]
    with (site.out / 'landmarks.txt').open('w') as f:
        for x, z, mark in notes:
            print(f'{x:.2f} {z:.2f} {mark}', file=f)
    layers = [green, park, cemetery, water, buildings, paths, walks,
              soft, rail, asphalt, major]
    return [[g for g in layer(shapes) if not g.is_empty] for shapes in layers]


def aerial(site, bounds, w, h):
    """Use the original radiometry only in the dated reference mode."""
    a, b, c, d = site.bbox(bounds)
    result = np.zeros((h, w, 3), 'u1')
    for path in sorted((site.survey / 'data').glob('4311*.tif')):
        with rasterio.open(path) as r:
            x, y = max(a, r.bounds.left), max(b, r.bounds.bottom)
            X, Y = min(c, r.bounds.right), min(d, r.bounds.top)
            if X <= x or Y <= y:
                continue
            l, u = round(w*(x-a)/(c-a)), round(h*(d-Y)/(d-b))
            rgt, bot = round(w*(X-a)/(c-a)), round(h*(d-y)/(d-b))
            rect = from_bounds(x, y, X, Y, r.transform)
            rgb = r.read([1, 2, 3], window=rect, out_shape=(3, bot-u, rgt-l),
                         resampling=rasterio.enums.Resampling.bilinear)
            result[u:bot, l:rgt] = np.moveaxis(rgb, 0, -1)
    return result


def historical(site, bounds, w, h):
    # The 2025 frame is registered to roof control points. White image
    # margins are no data. Retain the 2023 image there and mark this in UI.
    x1, z1, x2, z2 = bounds
    result = np.zeros((h, w, 3), 'u1')
    for rel in ('drone/drone_georef_3059_5cm.png',
                'flyover/flyover_2025_georef_3059_5cm.png'):
        p = site.geo / 'photos' / rel
        dx, _, _, dy, e, n = np.loadtxt(p.with_suffix('.pgw'))
        img = np.asarray(Image.open(p).convert('RGB'))
        u = np.clip(np.rint(((np.arange(w)+.5)*(x2-x1)/w+x1 +
                             (site.e-e))/dx).astype(int), 0, img.shape[1]-1)
        v = np.clip(np.rint(((np.arange(h)+.5)*(z2-z1)/h+z1 +
                             (n-site.n))/-dy).astype(int), 0, img.shape[0]-1)
        inside = ((u > 0) & (u < img.shape[1]-1))[None, :] & (
            (v > 0) & (v < img.shape[0]-1))[:, None]
        pix = img[v[:, None], u]
        hit = inside & ((pix < 246).any(axis=2)) & pix.any(axis=2)
        result[hit] = pix[hit]
    return result


def render_cover(site, bounds, density, layers, near=False):
    x1, z1, x2, z2 = bounds
    w, h = round((x2-x1)*density), round((z2-z1)*density)
    xs = (x1+(np.arange(w, dtype='f4')+.5)/density)
    zs = (z1+(np.arange(h, dtype='f4')+.5)/density)
    transform = Affine(1/density, 0, x1, 0, 1/density, z1)
    outer = shapely.box(*bounds)
    shapely.prepare(outer)
    paths = [(g, i+1) for i, group in enumerate(layers)
             for g in group if outer.intersects(g)]
    mask = features.rasterize(paths, out_shape=(h, w), transform=transform,
                              dtype='u1')
    # The two surveyed kerb lines, including their angle relative to the
    # cadastral edge, supersede the generalised OSM centreline.
    incline, front, back = site.config['street']
    short = np.abs(xs) < 70
    across = zs[:, None]+incline*xs
    if density > 1:
        inside = (across > front-2.41) & (across < back+2.55) & short
        mask[inside] = 7
        mask[inside & (across >= front) & (across <= back)] = 10
    plot = shapely.contains_xy(site.lot, xs, zs[:, None])
    mask[plot] = 1
    palette = np.array([
        [121, 141, 93], [116, 145, 71], [103, 133, 79], [100, 122, 74],
        [62, 99, 121], [153, 143, 126], [158, 143, 109], [179, 174, 158],
        [147, 143, 125], [89, 81, 69], [107, 107, 101], [100, 99, 94],
    ], dtype='f4')
    color = palette[mask]
    if near:
        photo = aerial(site, bounds, w, h)
        drone = historical(site, bounds, w, h)
        # Keep the municipal background on the historical photograph
        # only outside both drone footprints.
        empty = ~drone.any(axis=2)
        drone[empty] = photo[empty]
        for name, image in [('aerial', photo), ('drone', drone)]:
            pack.texture(site.out / (name+'.rgb'), image)
        # Sample variation in ground cover. Avoid baking dark tree
        # shadows into the material used for a different time of day.
        a = photo.astype('f4').mean(axis=2)
        shade = np.clip((a-ndi.gaussian_filter(a, 2.8*density/10))*.44,
                        -24, 24)
        shade += np.clip((a-102)*.16, -8, 8)
        shade[(mask >= 10) | (mask == 7)] *= .6
        color += shade[:, :, None]
        # The worn route and grass are estimated from the photo study.
        centre = shapely.LineString(site.config['path'])
        route = features.rasterize([(centre.buffer(.46), 1)],
                                   out_shape=(h, w), transform=transform,
                                   dtype='u1')
        weight = ndi.gaussian_filter(route.astype('f4'), .34*density)
        color += weight[:, :, None]*np.array([41, -9, 21])
        # Fill the joints in the two runs of concrete sidewalk slabs.
        if density >= 10:
            along = (xs[None, :] - zs[:, None]*incline)
            joints = ((np.remainder(along, .72) < .028)
                      | (np.remainder(across-front, .64) < .028))
            color[(mask == 7) & joints] *= .83
            kerb = np.minimum(abs(across-front), abs(across-back))
            color[kerb < .1] = [192, 188, 177]
    return np.clip(color, 0, 255).astype('u1')


def tiled_land(site, cloud):
    """Use the same topography for walking, shade queries and GPU meshes."""
    region = site.dtm()
    city = Grid(cloud['ground'], *cloud['fine'])
    inner = site.terrain()
    layers = plan_layers(site)
    # From the 25 square kilometre overview to the 25 cm garden. Match
    # every fine boundary vertex to the straight segment of the parent.
    specs = [('region', (-3670, -2010, 1330, 2980), 10., .33),
             ('blocks', (-600, -600, 600, 600), 2., 1.5),
             ('local', (-160, -200, 300, 220), 1., 5.),
             ('plot', (-32, -60, 40, 60), .25, 20.)]
    previous = None
    for i, (name, bounds, step, density) in enumerate(specs):
        a, b, c, d = bounds
        gx = np.arange(a, c+step*.5, step)
        gz = np.arange(b, d+step*.5, step)
        x, z = np.meshgrid(gx, gz)
        h = region(x, z)
        if i >= 2:
            l, t, r, bottom = city.bounds()
            blend = np.minimum.reduce([x-l, r-x, z-t, bottom-z])
            weight = np.clip(blend/8, 0, 1)
            h += (city(x, z)-h)*weight
        if name == 'plot':
            l, t, r, bottom = inner.bounds()
            blend = np.minimum.reduce([x-l, r-x, z-t, bottom-z])
            weight = np.clip(blend/2, 0, 1)
            h += (inner(x, z)-h)*weight
        if previous is not None:
            blend = np.minimum.reduce([x-a, c-x, z-b, d-z])
            w = np.clip(1.-blend/previous.spacing, 0., 1.)
            h += (previous(x, z)-h)*w
        previous = Grid(h, a, b, step)
        previous.serialize(site.out / (name+'.height'))
        height, width = h.shape
        idx = np.arange(x.size).reshape(h.shape)[:-1, :-1]
        if i+1 < len(specs):
            l, t, r, bottom = specs[i+1][1]
            assert all(float(v).is_integer() for v in
                       [(l-a)/step, (r-a)/step, (t-b)/step, (bottom-b)/step])
            keep = (x < l) | (x >= r) | (z < t) | (z >= bottom)
            idx = idx[keep[:-1, :-1]]
        idx = idx.ravel()
        indices = idx[:, None]+np.array([0, width, 1, 1, width, width+1])
        vertices = np.stack((x, h, z), axis=2)
        dz, dx = np.gradient(h, step)
        normal = np.stack((-dx, np.ones_like(dx), -dz), axis=2)
        normal /= np.linalg.norm(normal, axis=-1, keepdims=True)
        uv = np.stack(((x-a)/(c-a), (z-b)/(d-b)), axis=2)
        pack.mesh(site.out / (name+'.mesh'), vertices, indices, normal, uv=uv)
        rgb = render_cover(site, bounds, density, layers, name == 'plot')
        pack.texture(site.out / (name+'.rgb'), rgb)


if __name__ == '__main__':
    s = Site(sys.argv[1])
    tiled_land(s, lidar(s))
