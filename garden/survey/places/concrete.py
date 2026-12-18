"""Uneven precast units, chamfered ends and open core holes.

The four large blocks in the scan are neither cuboids nor level with one
another. A casting is an extrusion of successive vertical sections. Flat
surfaces get different aggregate, wear and an old red edge on two pieces.
"""
import numpy as np

PALE = (182, 175, 161)
GREY = (151, 145, 137)
COAL = (111, 108, 104)
STRIPE = (107, 53, 56)
RUST = (119, 68, 45)


def aperture(f, face, h, width, radius, color):
    """Fill just the web around each void. Return inside a dark bore."""
    # A rectangle sampled on all sides and projected onto the core.
    y, z = .5*h, .5*width
    rim = np.array([[-y, -z], [-y, -.45*z], [-y, 0], [-y, .45*z],
                    [-y, z], [-.46*y, z], [0, z], [.46*y, z],
                    [y, z], [y, .46*z], [y, 0], [y, -.46*z],
                    [y, -z], [.46*y, -z], [0, -z], [-.46*y, -z],
                    [-y, -z]])
    if face < 0:
        rim = rim[::-1]
    normal = rim/np.linalg.norm(rim, axis=1, keepdims=True)
    bite = f.rng.uniform(.96, 1.16, len(normal))
    bite[-1] = bite[0]
    lip = np.expand_dims(bite, 1)*normal*radius
    rings = [(0, rim, 1.), (0, lip*1.35, .89),
             (-.012, lip, .63), (-.069, normal*radius, .18),
             (-.179, normal*radius, .062), (-.181, lip*0, .027)]
    grid = []
    tints = []
    for dx, yz, strength in rings:
        layer = np.column_stack((face*dx*np.ones(len(yz)), yz))
        grid.append(layer)
        tints.append(np.broadcast_to(np.array(color)*strength, layer.shape))
    uv = .5+.92*np.array(grid)[:, :, [2, 1]]/[width, h]
    f.surface(grid, tints, 'stone', np.clip(uv, 0, 1))


def closure(f, x, contour, color, bores):
    # The edges of bored panels meet the webs at a thin, darker bevel.
    ring = contour[:-1]
    low, left = ring.min(axis=0)
    high, right = ring.max(axis=0)
    h, w = high-low, right-left
    side = np.sign(x)
    centre = [x, (low+high)*.5, (left+right)*.5]
    frame = f.at(centre)
    if not bores:
        tri = [(0, j, j+1) for j in range(1, len(ring)-1)]
        if side > 0:
            tri = [(i, k, j) for i, j, k in tri]
        p = np.column_stack((x*np.ones(len(ring)), ring))
        f.faces(p, tri, color, 'stone',
                (ring-[low, left])/[h, w])
        return
    inset = .014
    width, height = (w-2*inset)/bores, h-2*inset
    for j in range(bores):
        a = frame.at((0, 0, (j-(bores-1)*.5)*width))
        aperture(a, side, height, width, min(height*.217, width*.255),
                 np.array(color)*f.rng.uniform(.923, 1.075))
    out = ring-np.array(centre)[1:]
    inside = np.clip(out, [-height*.5, inset-w*.5],
                     [height*.5, w*.5-inset])
    edges = np.stack((out, inside))
    pts = np.concatenate((np.zeros((2, len(out), 1)), edges), axis=2)
    if side < 0:
        pts = pts[:, ::-1]
    frame.surface(np.concatenate((pts, pts[:, :1]), axis=1), color, 'stone')


def casting(f, depth, profile, color=GREY, *, cores=0, red=0, bevel=.02):
    """profile holds offsets along X with lower and upper level in metres."""
    rng = f.rng
    section = np.array(profile)
    if (depth <= 2*bevel or np.any(np.diff(section[:, 0]) <= 0)
            or np.any(section[:, 2]-section[:, 1] <= 2*bevel)):
        raise ValueError('Degenerate profile')
    # Station spacing captures both the shape of the casting and broken
    # edges along its length. End stations stay exactly at the openings.
    knots = section[:, 0]
    xs = np.unique(np.r_[knots, np.linspace(
        knots[0], knots[-1], int(np.ptp(knots)/.109)+1)])
    xs = [x for x in xs if x in knots or np.min(abs(x-knots)) > .043]
    bottom, top = [np.interp(xs, knots, col) for col in section.T[1:]]
    d = depth*.5
    contour, shades = [], []
    for j, (lo, hi) in enumerate(zip(bottom, top)):
        # Most of the material loss is at the top and bottom corners.
        b = rng.uniform(.465, 1.12, 4)*bevel
        b[rng.integers(4)] *= rng.uniform(1, 2.85)
        if j in (0, len(xs)-1):
            b[:] = min(.012, bevel)
        else:
            lo += rng.uniform(-.005, .006)
            hi += rng.uniform(-.005, .004)
        left, right = -d, d
        if j and j+1 < len(xs):
            left += rng.uniform(-.009, .008)
            right += rng.uniform(-.006, .01)
        yz = [(hi-b[0], left), (lo+b[1], left), (lo, left+b[1]),
              (lo, right-b[2]), (lo+b[2], right), (hi-b[3], right),
              (hi, right-b[3]), (hi, left+b[0])]
        contour.append(yz+[yz[0]])
        # Shortened lower lip catches much less sky.
        shades.append(rng.uniform(.933, 1.049, 9) *
                      [1, .672, .48, .47, .639, .986, 1.027, 1.019, 1.])
    yz = np.array(contour)
    coords = np.broadcast_to(np.asarray(xs)[:, None], yz.shape[:2])
    grid = np.dstack((coords, yz))
    shades = np.array(shades)
    for j in range(8):
        col = np.array(STRIPE if (j == 0 and red < 0) or
                       (j == 4 and red > 0) else color)
        corners = grid[:, j:j+2]
        light = shades[:, j:j+2, None]
        if j in (1, 3, 5, 7):
            light = light*rng.uniform(.69, 1.06, size=(*light.shape[:2], 1))
        height = np.linalg.norm(corners[:, 0]-corners[:, 1], axis=1)
        u, t = rng.uniform(.021, .162), rng.uniform(.03, .27)
        uv = np.empty((*corners.shape[:2], 2))
        uv[:, :, 0] = u+.813*(coords[:, :2]-xs[0])/np.ptp(xs)
        uv[:, 0, 1] = t
        uv[:, 1, 1] = t+.677*height/max(depth, height.max())
        f.surface(corners, col*light, 'stone', uv)
    for j in (0, -1):
        closure(f, xs[j], yz[j], np.array(color)*.962, cores)


def slab(f, x, z, width, depth, bottom, top, color, angle=0, *,
         rise=0, cores=0, red=0, bevel=.021):
    p = f.at((x, 0, z), angle)
    casting(p, depth, [(-width*.5, bottom, top),
                       (width*.5, bottom+rise, top+rise)], color,
            cores=cores, red=red, bevel=bevel)
    return p
