"""Dress the measured clearing using the orthophoto and field observations.

The surface is the survey mesh. This pass only adds albedo and fine blades,
with an open strip at the worn path and stubble under the trees.
"""
from pathlib import Path
import sys

import numpy as np
from scipy import ndimage as ndi
import shapely

import pack
from relief import bank_plants, sections
from source import Grid, Site


def read_grid(filename):
    with filename.open('rb') as f:
        nx, nz = np.fromfile(f, '<u4', 2)
        x, z, step = np.fromfile(f, '<f4', 3)
        return Grid(np.fromfile(f, '<f4').reshape(nz, nx), x, z, step)


def read_color(filename):
    with filename.open('rb') as f:
        nx, nz = np.fromfile(f, '<u4', 2)
        return np.fromfile(f, np.uint8).reshape(nz, nx, 3)


def path_distance(route, x, z):
    nearest = np.full(np.broadcast_shapes(x.shape, z.shape), 100., 'f4')
    for (a, b), (u, v) in zip(route, route[1:]):
        dx, dz = u-a, v-b
        t = np.clip(((x-a)*dx+(z-b)*dz)/(dx*dx+dz*dz), 0., 1.)
        nearest = np.minimum(nearest, (x-a-t*dx)**2 + (z-b-t*dz)**2)
    return np.sqrt(nearest)


def tile(rng, shape, spacing):
    if spacing < 1.1:
        return rng.standard_normal(shape, dtype='f4')
    h, w = shape
    x = rng.standard_normal((round(h/spacing)+2, round(w/spacing)+2),
                            dtype='f4')
    return ndi.zoom(x, (h/x.shape[0], w/x.shape[1]), order=1, prefilter=False)


def foot_traffic(wear, x, z, flecks, patches):
    """Blend local wear at thresholds and gathering places into the path.

    Plot coordinates are pixel centres, east and south. Restrict each
    pass to its bounding square so that many small marks are cheap.
    """
    for cx, cz, rx, rz, degrees, weight in patches:
        if not (rx > 0 and rz > 0 and 0 < weight <= 1):
            raise ValueError('Invalid footprint or wear intensity')
        extent = 1.65*max(rx, rz)
        i, j = np.searchsorted(x[0], (cx-extent, cx+extent))
        k, l = np.searchsorted(z[:, 0], (cz-extent, cz+extent))
        if i >= j or k >= l:
            continue
        a = np.deg2rad(degrees)
        c, s = np.cos(a), np.sin(a)
        dx, dz = x[:, i:j]-cx, z[k:l]-cz
        radius = np.hypot((c*dx+s*dz)/rx, (c*dz-s*dx)/rz)
        edge = 1.17-radius+.115*flecks[k:l, i:j]
        dst = wear[k:l, i:j]
        np.maximum(dst, weight*np.clip(edge/.59, 0, 1), out=dst)


def soil(site, rng, grid):
    # Keep road joints and photo detail around the property. Local green
    # cover was mown short in the latest summer survey. Use hue and
    # variation, not historic shadows and not roofs, for the turf.
    base = read_color(site.out / 'plot.rgb')
    x0, z0, x1, z1 = grid.bounds()
    target = np.repeat(np.repeat(base, 2, axis=0), 2, axis=1)
    cols = (x1-x0)/target.shape[1]
    rows = (z1-z0)/target.shape[0]
    gx = np.arange(target.shape[1], dtype='f4')*cols+x0+cols*.5
    gz = np.arange(target.shape[0], dtype='f4')*rows+z0+rows*.5
    left, top, right, bottom = site.lot.bounds
    ii = np.nonzero((gx > left-1.6) & (gx < right+1.6))[0]
    jj = np.nonzero((gz > top-1.6) & (gz < bottom+1.6))[0]
    crop = np.s_[jj[0]:jj[-1]+1, ii[0]:ii[-1]+1]
    x, z = gx[ii][None, :], gz[jj, None]
    shape = (len(jj), len(ii))
    mask = shapely.contains_xy(site.lot, x, z)
    photo = read_color(site.out / 'drone.rgb')[jj[:, None]//2, ii//2]
    r, g, b = [v.astype('f4') for v in np.moveaxis(photo, 2, 0)]
    vegetation = ndi.gaussian_filter(np.clip(
        (2*g-r-b)/np.maximum(45., g+r+b), 0., .41), 6)
    route = path_distance(site.config['path'], x, z)
    # Multiscale variation is continuous in plan. Save the same moisture,
    # wear and tint fields for the individual blades at their feet.
    def variation(metres):
        return tile(rng, shape, metres/cols)
    broad = variation(1.7)
    medium = variation(.36)
    patch = variation(.093)
    fine = variation(.024)
    wear = np.clip((.65-route+.12*medium+.065*patch+.045*fine)/.48, 0., 1.)
    foot_traffic(wear, x, z, .6*medium+patch+.41*fine,
                 site.config.get('foot_traffic', []))
    fringe = np.clip((1.-ndi.distance_transform_edt(mask).astype('f4')*cols)
                     * 1.15, 0., 1.)
    shade = np.zeros(shape, 'f4')
    for t in site.config['perennials']:
        if t['label'] == 'fallen':
            continue
        d2 = (x-t['x'])**2+(z-t['z'])**2
        shade += .9*np.exp(-d2/(.38*t['radius']**2))
        wear = np.maximum(wear, np.clip((.93 + .22*medium - d2)/.67, 0., 1.))
    shade = np.clip(shade, 0., 1.)
    green = np.clip(.46 + 1.36*(vegetation-.13) + .13*broad + .14*medium +
                    .1*patch + .08*fine - .28*shade, 0., 1.)
    straw = np.array([139, 128, 83], 'f4')
    leaf = np.array([68, 109, 49], 'f4')
    earth = np.array([117, 93, 66], 'f4')
    rgb = straw + green[:, :, None]*(leaf-straw)
    rgb += wear[:, :, None]*(earth-rgb)
    soil = np.clip((.47-green)*1.46, 0., .75)
    rgb += soil[:, :, None]*(np.array([98, 86, 64], 'f4')-rgb)
    texture = 6*broad + 7*medium + 11*patch + 13*fine - 11*fringe - 8*shade
    rgb += texture[:, :, None]
    rough = np.zeros(shape, 'f4')
    if site.config.get('sections'):
        # A mower reaches the shelf and the worn route more easily than
        # the bank. Use the actual fall line, including the terrace faces.
        dz, dx = np.gradient(grid.data, grid.spacing)
        grade = Grid(np.hypot(dx, dz), grid.x, grid.z, grid.spacing)(x, z)
        rough = np.clip((grade-.095)*3.2+.22*medium+.13*patch, 0, 1)
        banks = np.zeros_like(grid.data)
        for *_, weight in sections(site, *grid.mesh()):
            np.maximum(banks, weight, out=banks)
        rough *= Grid(banks, grid.x, grid.z, grid.spacing)(x, z)
        rough *= np.clip(grade*6., 0, 1)*(1-wear)
        ochre = np.array([132, 112, 62], 'f4')
        exposure = np.clip(rough*(grade+.35-.36*medium), 0, 1)
        rgb += exposure[:, :, None]*(ochre-rgb)
        rgb += (rough*(9*patch - 16))[:, :, None]
    for row in site.config.get('edging', []):
        gap = path_distance(row['ends'], x, z)-row['depth']*.5
        worn = np.clip(1.-(gap-.06+patch*.026)/.18, 0, 1)
        rgb += worn[:, :, None]*(earth+texture[:, :, None]*.58-rgb)
        wear = np.maximum(wear, worn)
    # The green tunnel and bare patch under the slide are small, dry
    # islands in the grass, located in the near survey.
    sand = np.sqrt(((x+2.13)/1.62)**2 + ((z+15.16)/1.31)**2)
    edge = np.clip((1.1-sand+.07*patch)/.38, 0, 1)
    rgb += edge[:, :, None]*(np.array([156, 142, 113], 'f4')-rgb)
    target[crop][mask] = np.clip(rgb[mask], 12, 216).astype('u1')
    pack.texture(site.out / 'lawn.rgb', target)
    alpha = np.clip((1.06-wear*1.31-soil*.83-edge)*.89, 0, 1)
    length = np.clip(.069+.026*broad+.023*medium+.056*green+
                     .216*fringe-.041*shade-.057*wear+.31*rough, .028, .54)
    return (gx[ii[0]], gz[jj[0]], cols, rows, alpha, length, green, fringe)


def meadow(site, rng, grid, surface):
    left, top, du, dv, alpha, lengths, green, fringe = surface
    x1, z1, x2, z2 = site.lot.bounds
    count = int((x2-x1)*(z2-z1)*55)
    x, z = rng.uniform([x1, z1], [x2, z2], size=(count, 2)).T
    i, j = np.rint((z-top)/dv).astype(int), np.rint((x-left)/du).astype(int)
    ok = shapely.contains_xy(site.lot, x, z)
    ok &= rng.random(count) < alpha[i, j]
    for cx, cz, width, depth in site.config.get('no_grass', []):
        ok &= (np.abs(x-cx) > .5*width) | (np.abs(z-cz) > .5*depth)
    x, z, i, j = (a[ok] for a in [x, z, i, j])
    n = len(x)
    length = lengths[i, j]*rng.uniform(.53, 1.2, n)
    hue = np.clip(green[i, j]+rng.normal(0., .13, n), 0., 1.)
    pigment = (np.array([157., 141., 87.])[None, :] +
               hue[:, None]*np.array([-85., -13., -31.]))
    pigment += rng.normal(0, 11., (n, 1))
    base = np.column_stack((x, grid(x, z)-.008, z))
    angle = rng.uniform(0, np.pi, n)
    verts, norm, tint = [], [], []
    for side in range(3):
        t = angle + side*2.094 + rng.uniform(-.35, .35, n)
        across = np.column_stack((np.cos(t), np.zeros(n), np.sin(t)))
        forward = np.column_stack((-np.sin(t), np.zeros(n), np.cos(t)))
        root = base + forward*rng.uniform(-.035, .035, (n, 1))
        wide = rng.uniform(.007, .019, (n, 1))
        blade = length[:, None]*rng.uniform(.55, 1.13, (n, 1))
        tip = root + blade*(forward*rng.uniform(.22, 1.01, (n, 1)) +
                             np.array([.14, 1., -.04]))
        verts.append(np.stack((root-across*wide, root+across*wide, tip), 1))
        # Normals blend with the ground so the short grass reads as
        # clusters in low sun, with brighter edges toward each tip.
        normal = forward*.49 + np.array([0., .87172, 0.])
        norm.append(normal)
        key = pigment*rng.uniform(.85, 1.12, (n, 1))
        tint.append(np.stack((key*.58, key*.61, key*1.19), 1))
    pack.triangle_soup(site.out / 'grass.mesh', np.concatenate(verts),
                       np.concatenate(tint), normals=np.concatenate(norm))


def cover(site):
    grid = read_grid(site.out / 'plot.height')
    # Stable local detail. Do not scatter objects into the surroundings.
    rng = np.random.default_rng(42)
    surface = soil(site, rng, grid)
    meadow(site, rng, grid, surface)
    bank_plants(site, grid)


if __name__ == '__main__':
    cover(Site(sys.argv[1]))
