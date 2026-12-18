"""Planting context outside the parcel, in the same local metre frame."""
import math

import numpy as np


def bicycle(along, across, x, d):
    """Paint the two wheel rims, frame and bars in the cycle lane."""
    u = (along-x)*.78
    v = across-d
    left = np.hypot(u-.56, v-.10)
    right = np.hypot(u+.56, v-.10)
    mark = (abs(left-.27) < .043) | (abs(right-.27) < .043)

    def line(a, b, c, e):
        du, dv = c-a, e-b
        t = np.clip(((u-a)*du+(v-b)*dv)/(du*du+dv*dv), 0, 1)
        return (u-a-t*du)**2 + (v-b-t*dv)**2 < .046**2

    mark |= line(-.56, .10, -.36, -.44)
    mark |= line(-.36, -.44, -.14, -.44)
    mark |= line(-.40, -.28, .18, -.28)
    mark |= line(-.40, -.28, .04, .10)
    mark |= line(.04, .10, .56, .10)
    mark |= line(.04, .10, .22, -.44)
    mark |= line(.22, -.44, .56, .10)
    mark |= line(.12, -.44, .32, -.44)
    return mark


def road(color, mask, xs, zs, density, cfg):
    """Finish the pavement at survey density, including dropped kerbs."""
    slope, front, back = cfg['street']
    details = cfg.get('markings', {})
    # Crop first so all metre-scale patterns cost a narrow band of
    # the local ground texture, independent of the district's extent.
    span = 68
    margin = abs(slope)*span + 5.5
    i, j = np.searchsorted(xs, [-span, span])
    k, m = np.searchsorted(zs, [front-margin, back+margin])
    if i == j or k == m:
        return
    x, z = xs[None, i:j], zs[k:m, None]
    d = z+slope*x
    u = (x-slope*z)/math.hypot(1, slope)
    current = mask[k:m, i:j]
    asphalt = ((current == 10) | (current == 11)) & (d > front) & (d < back)
    edge = np.minimum(abs(d-front), abs(d-back))
    paving = (current == 7) & ~asphalt
    field = color[k:m, i:j]
    noise = np.random.default_rng(1282).standard_normal(d.shape, dtype='f4')
    # Two runs of concrete sidewalk slabs, brick at driveway crossings.
    cut = np.zeros_like(asphalt)
    dashed = np.zeros_like(asphalt)
    for a, b in details.get('openings', []):
        cut |= (u > a) & (u < b) & (d < front)
        dashed |= (u > a) & (u < b)
    if density > 10:
        joint = ((np.remainder(u, .72) < .038)
                 | (np.remainder(edge, .64) < .036))
        brick = (np.remainder(edge, .13) < .022)
        brick |= np.remainder(u+(edge//.13 % 2)*.12, .25) < .02
        field[paving & cut] *= .86
        field[paving & np.where(cut, brick, joint)] *= .78
    field[paving] += noise[paving, None]*6
    kerb = (edge < .125) & ~cut & (paving | asphalt)
    field[kerb] = [187, 184, 175]
    field[kerb & (np.remainder(u, 1.01) < .025)] *= .66
    field[(d > front+.12) & (d < front+.26) & ~cut & asphalt] *= .75
    if not details:
        return
    # Local positions fitted to the bright strips in the LiDAR returns.
    cycle, centre, parking = details['lines']
    paint = (abs(d-cycle) < .135) & (~dashed | ((u+.20) % 1 < .5))
    paint |= (abs(d-centre) < .07) & ((u-.5) % 8. < 6.)
    paint |= (abs(d-parking) < .065) & ((u-1.) % 6. < 4.)
    for sign in details.get('bicycles', []):
        paint |= bicycle(u, d, *sign)
    track = np.minimum(abs(d-cycle-1.6), abs(d-parking+1.6))
    wear = np.exp(-((track-.79)/.27)**2)*7
    field[asphalt] += (noise*6.5-wear)[asphalt, None]
    paint &= asphalt & (abs(x) < span-.25)
    field[paint] = [210, 207, 191] + (noise[paint, None]*16)


def context(color, photo, mask, plot, density):
    """Separate hard standing and gravel from grass on neighbouring lots.

    Use colour, without copying photographed cars, rooflines or dark shade.
    The high-frequency signal and low-contrast chroma live on both LODs.
    """
    from scipy import ndimage as ndi

    r, g, b = [v.astype('f4') for v in np.moveaxis(photo, 2, 0)]
    valid = (r+g+b > 25) & ~plot
    open_land = ((mask <= 3) | (mask == 6)) & valid
    # A neutral yard in deep shade is uncertain. Fall back gradually to
    # the mapped cover instead of treating black as bare earth.
    green = g - .47*r - .53*b
    hard = np.clip((17-green)/15, 0, 1)*np.clip((r+g+b-81)/132, 0, 1)
    hard = ndi.gaussian_filter(hard, .22*density)
    mix = (hard*open_land*.91)[:, :, None]
    color += mix*(np.array([151, 145, 130], 'f4')-color)
    a = (r+g+b)/3
    grain = np.clip((a-ndi.gaussian_filter(a, .34*density))*.50, -19, 19)
    grain += np.clip((a-100)*.18, -9, 9)
    grain[mask >= 7] *= .34
    color += (grain*valid)[:, :, None]


def standards(mesh, site):
    """Lamp standards, top arms, collars and lenses from field annotations."""
    slope = site.config['street'][0]
    mesh.right = np.array([1., 0., -slope])/math.hypot(1, slope)
    mesh.up = np.array([0., 1., 0.])
    mesh.front = np.cross(mesh.right, mesh.up)
    steel, zinc = (86, 91, 94), (149, 153, 151)
    for x, z, ground, street, path in site.config.get('lamps', []):
        base = np.array([x, ground-site.h, z])
        mesh.origin = base
        top = base + (street-ground-.45)*mesh.up
        mesh.rod(base-.08*mesh.up, top, .165, steel, .084, 12)
        mesh.rod(base, base+.62*mesh.up, .207, (64, 69, 73), .175, 12)
        for h in (.18, .64, .75, 1.94, street-ground-.59):
            p = base+mesh.up*h
            mesh.rod(p, p+mesh.up*.034, .19 if h < .82 else .159, zinc)
        mesh.slab(0., 1.14, -.152, .14, .31, .03, (73, 78, 82))
        mesh.slab(0., 1.88, -.168, .17, .124, .02, (221, 193, 109))
        for sign, height, reach in ((1, street, 1.29), (-1, path, 1.68)):
            if height is None:
                continue
            y = height-ground
            a = base+(y-.61)*mesh.up
            b = a+.42*mesh.up+.70*sign*mesh.front
            c = base+(y-.096)*mesh.up+reach*sign*mesh.front
            mesh.rod(a, b, .067, zinc, .052)
            mesh.rod(b, c, .052, zinc, .044)
            mesh.slab(0., y-.064, reach*sign, .319, .104, .71, steel)
            mesh.slab(0., y-.128, reach*sign, .296, .042, .69, zinc)
            mesh.slab(0., y-.159, reach*sign, .25, .043, .573,
                      (220, 213, 184))


def wires(mesh, site):
    """Thin cable spans for the view only. Heights are in the laser datum."""
    metal = (55, 55, 52)
    for start, end, sag in site.config.get('wires', []):
        a, b = np.asarray(start, 'f8'), np.asarray(end, 'f8')
        a[1] -= site.h
        b[1] -= site.h
        last = a
        for t in np.linspace(0, 1, 17)[1:]:
            p = (1-t)*a+t*b
            p[1] -= sag*4*t*(1-t)
            mesh.rod(last, p, .014, metal, n=5)
            last = p


def memorials(mesh, site):
    """Low grave surrounds beyond the rear fence, with no inscriptions.

    Each record describes an observed low rectangular return, in metres.
    Width is along the short side. The headstone is optional.
    """
    palette = [(143, 136, 121), (92, 92, 96), (118, 108, 104),
               (150, 143, 128), (104, 100, 92)]
    mesh.up = np.array([0., 1., 0.])
    for i, record in enumerate(site.config.get('memorials', [])):
        x, y, z, length, width, angle, rise, marker = record
        mesh.origin = np.array([x, y-site.h, z])
        mesh.right = np.array([math.cos(angle), 0., math.sin(angle)])
        mesh.front = np.cross(mesh.right, mesh.up)
        tint = palette[i % len(palette)]
        bed = (111, 104, 90) if i % 5 else (86, 91, 52)
        mesh.slab(0., .004, 0., length-.08, rise*1.56, width-.08, bed)
        for side in (-1, 1):
            mesh.slab(0., rise*.39, side*(width-.07)*.5,
                      length, rise*1.22, .07, tint)
            mesh.slab(side*(length-.07)*.5, rise*.39, 0.,
                      .07, rise*1.22, width-.14, tint)
        if marker > rise+.15:
            dark = tuple(.62*c for c in tint)
            mesh.slab(-length*.45, marker*.46, 0.,
                      .122, marker, width*.76, dark)
            mesh.slab(-length*.45, marker*.955, 0.,
                      .132, .039, width*.79, tint)
