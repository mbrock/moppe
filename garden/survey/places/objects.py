"""Reusable loose objects. Model the inside face of vessels and curled rims."""
from math import cos, sin, pi

import numpy as np


def pail(f, color=(240, 235, 219), r=.144, h=.239,
         handle=(179, 167, 146), wire=.006, bottom=(181, 175, 155)):
    f.lathe([(0, r*.73), (.013, r*.77), (.018, r*.75),
             (h-.029, r*.96), (h-.027, r), (h-.022, r),
             (h-.02, r*.966), (h-.01, r*.97), (h-.01, r*1.028),
             (h-.002, r*1.035), (h, r*1.01), (h, r*.94), (.011, r*.717)],
            color, 'rubber', 22)
    f.lathe([(.01, 0), (.011, r*.736)], bottom, 'grain', 22)
    for s in (-1, 1):
        f.rod((r*s*.95, h-.037, 0), (r*s*1.041, h-.037, 0),
              .013, handle, 'iron', n=8)
    f.path([(r*1.043*cos(a), h-.037-.68*r*sin(a), r*.88*sin(a))
            for a in np.linspace(0, pi, 18)], wire, handle, 'iron')


def watering_can(f, green=(33, 113, 76)):
    f.lathe([(0, .108), (.024, .128), (.248, .143), (.265, .13),
             (.292, .07), (.29, .062), (.281, .06), (.266, .08)],
            green, 'rubber', 16)
    f.lathe([(.26, .084), (.263, 0)], (24, 50, 37), n=14)
    f.rod((.091, .043, 0), (.352, .287, 0), .044, green, 'rubber', 12,
          end=.015)
    f.rod((.336, .272, 0), (.38, .315, 0), .019, (54, 80, 65),
          'rubber', end=.049)
    f.rod((.38, .315, 0), (.384, .318, 0), .048, (146, 146, 106),
          'iron', n=12)
    f.path([(-.11, .049, 0), (-.197, .06, 0), (-.234, .106, 0),
            (-.217, .192, 0), (-.17, .237, 0), (-.118, .257, 0),
            (-.134, .349, 0), (-.081, .412, 0), (.068, .415, 0),
            (.11, .372, 0), (.096, .272, 0)], .016, green, 'rubber', 8)


def deadwood(f, nodes, radii, bark=(126, 111, 90), hollow=False, n=14):
    """Swept bark with wandering longitudinal furrows and a snapped end."""
    from .geometry import basis, unit

    rng = f.rng
    nodes = np.asarray(nodes)
    steps = unit(np.diff(nodes, axis=0))
    tangents = unit(np.vstack((steps[0], steps[:-1]+steps[1:], steps[-1])))
    color = np.asarray(bark)
    stripe = rng.uniform(.73, 1.28, n)
    bumps = rng.uniform(.854, 1.146, n)
    side = basis(nodes[0], nodes[1], np.array([0, 1, 0]))[1]
    wood, shades = [], []
    for i, (p, t, r) in enumerate(zip(nodes, tangents, radii)):
        side = unit(side-t*(t @ side))
        across = np.cross(side, t)
        a = np.arange(n)*2*pi/n+.054*i
        radial = np.outer(np.cos(a), side)+np.outer(np.sin(a), across)
        split = rng.uniform(-.22, .22, n) if i == 0 else np.zeros(n)
        if i+1 == len(nodes):
            split = rng.uniform(-.24, .61, n)
        k = bumps*rng.uniform(.96, 1.04, n)
        ring = p+radial*r*k[:, None]+np.outer(r*split, t)
        shade = np.outer(stripe*rng.uniform(.89, 1.08, n), color)
        shade *= np.clip(.94+.36*radial[:, 1:], .58, 1.08)[:, :1]
        wood.append(np.vstack([ring, ring[0]]))
        shades.append(np.vstack([shade, shade[0]]))
    surface = np.asarray(wood)
    f.surface(surface, shades, 'bark')
    for tip, index in ((0, 1), (-1, -2)):
        p = nodes[tip]
        ring = surface[tip]
        if tip == 0:
            ring = ring[::-1]
        core = p+(ring-p)*(.72 if hollow else .89)
        f.surface([ring, core], (179, 146, 98), 'grain')
        if hollow:
            inner = .4*nodes[index]+.6*p
            bottom = inner+(core-p)*.71
            f.surface([core, bottom], (69, 54, 39), 'bark')
            f.surface([bottom, np.tile(inner, (n+1, 1))],
                      (42, 34, 28), 'earth')
        else:
            f.surface([core, np.tile(p, (n+1, 1))], (144, 116, 79), 'grain')
    for j in range(0, n, 3):
        groove = surface[:, j, :]
        width = np.minimum(.009, np.asarray(radii)*.068)
        f.path(groove, width, rng.choice([(83, 73, 56), (156, 144, 114),
                                         (105, 92, 75)]), 'bark', 4)
    for i in range(len(nodes)-1):
        for _ in range(3):
            j = rng.integers(n)
            t = rng.uniform()
            p = (1-t)*surface[i, j]+t*surface[i+1, j]
            r = rng.uniform(.09, .24)*radii[i]
            f.oval(p, (r, .48*r, r), (148, 150, 94), 'earth', 5)
    return surface
