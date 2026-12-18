"""Folded leaves, bent grass and flower heads for the summer camera.

Keep these out of the annual sun census. They are field observations
from one summer and never replace the planner's editable crops.
"""
from math import cos, sin, tau

import numpy as np

from .geometry import Y

GREENS = [(101, 140, 50), (103, 134, 42), (133, 149, 54),
          (93, 124, 51), (78, 118, 45), (116, 144, 60)]


def radial(a):
    return np.array([cos(a), 0, sin(a)])


def leaf(f, root, angle, reach, width, lift, droop, color):
    """The centre vein arches away from the stem, the tip turns down."""
    u, v = radial(angle)*reach, radial(angle+tau/4)*width
    m = root+u*.44+Y*lift
    tip = root+u+Y*(lift-droop)
    dip = Y*width*.36
    points = [root, m-v-dip, m, m+v-dip, tip]
    f.faces(points, [0, 3, 2, 0, 2, 1, 2, 3, 4, 2, 4, 1],
            np.outer([.78, .97, 1.09, .90, 1.08], color), 'leaf',
            [(0, .5), (.44, 0), (.44, .5), (.44, 1), (1, .5)])


def vine(f, x, y, z, h, count=9):
    rng = f.rng
    a = rng.uniform(0, tau)
    nodes = [np.array([x, y, z])+Y*t*h +
             t*radial(a+.37*i)*.082 for i, t in
             enumerate(np.linspace(0, 1, count+1))]
    f.path(nodes, np.linspace(.009, .002, len(nodes)), (100, 133, 55),
           'leaf', 5)
    for i, p in enumerate(nodes[1:]):
        u = a + 2.4*i
        c = rng.choice(GREENS)*np.array([.88, 1., 1.])
        size = min(.225, .5*h)*rng.uniform(.72, 1.19)
        leaf(f, p, u, size, size*.29, .064, .052, c)
        for q in (1, -1):
            leaf(f, p+.27*size*radial(u)+Y*.042, u+q*1.12,
                 .56*size, size*.183, .022, .028, c*.94)


def seed_head(f, p, color, size):
    pts = [p+Y*size*.43]+[p+radial(i*tau/5)*size for i in range(5)]
    f.faces(pts, [(0, 1+(i+1) % 5, i+1) for i in range(5)], color)


def thicket(f, centre, radii, count, h, flowers=.18, gold=False):
    """Seed heads grow above their own rosettes, with shorter edge growth."""
    rng = f.rng
    for _ in range(count):
        u, r = rng.uniform(0, tau), rng.uniform()**.5
        x = centre[0]+radii[0]*cos(u)*r
        z = centre[1]+radii[1]*sin(u)*r
        p = np.array([x, f.ground(x, z)-.018, z])
        high = h*rng.uniform(.52, 1.28)*(1.14-.35*r)
        c = rng.choice(GREENS)
        for j in range(5):
            a = u+j*2.4
            length = high*rng.uniform(.35, .91)
            v = radial(a)*length
            w = radial(a+tau/4)*min(.021, length*.09)
            m = p+.21*v+Y*length*.64
            tip = p+.86*v+Y*length*rng.uniform(.24, 1.25)
            f.faces([p-w*.5, p+w*.5, m-w, m+w, tip],
                    [0, 1, 3, 0, 3, 2, 2, 3, 4],
                    np.outer([.48, .48, .95, .9, 1.24], c))
        if rng.random() > flowers:
            continue
        top = p+Y*high*1.24+radial(u)*high*.25
        f.rod(p, top, .0036, c, n=4, caps=False)
        ivory = (244, 241, 207) if not gold else (247, 190, 43)
        for j in range(5):
            a = u+j*tau/5
            v = radial(a)*rng.uniform(.022, .054)
            peak = top+v+Y*rng.uniform(.023, .047)
            f.faces([top, peak, peak+radial(a+1.4)*.005], [0, 1, 2], c)
            seed_head(f, peak, ivory, rng.uniform(.009, .021))
        for t in (.26, .45, .68):
            leaf(f, p*(1-t)+top*t, u+14*t, high*.21, high*.042,
                 .049, .041, c)


def maize(f, x, z, height):
    rng = f.rng
    a = rng.uniform(0, tau)
    origin = np.array([x, f.ground(x, z)-.025, z])
    stalk = Y*height+radial(a)*.116
    top = origin+stalk
    f.rod(origin, top, .022, (163, 159, 67), 'leaf', 6, end=.009)
    for j in range(10):
        angle = a+j*2.89+rng.uniform(-.35, .35)
        reach = height*rng.uniform(.21, .35)*(1-.041*j)
        root = origin+stalk*(.13+.084*j)
        col = ((168, 141, 65) if j < 2 else
               (149, 157, 57) if j < 5 else (121, 145, 53))
        grid = []
        colors = []
        for t in np.linspace(0, 1, 7):
            mid = (root+radial(angle+t*.21)*reach*t +
                   Y*reach*(t*(1.9+j*.085)-2.51*t*t))
            width = (.004+.042*sin(tau*t/2)**.61)
            w = radial(angle+tau/4)*width
            grid.append([mid-w-Y*.012, mid, mid+w-Y*.018])
            colors.extend(np.outer([.86, 1.13, .94], col))
        f.surface(grid, colors, 'leaf')
    for j in range(6):
        end = top+radial(a+j)*.068+Y*rng.uniform(.05, .166)
        f.rod(top-Y*.055, end, .009, (197, 158, 94), 'grain', 4, end=.002,
              caps=False)
