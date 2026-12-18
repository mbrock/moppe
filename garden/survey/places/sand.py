"""Edges and loose tools around the live, deformable sand patch."""
from math import tau

import numpy as np

from .foliage import thicket
from .objects import pail

GREY = (183, 162, 134)


def sand(f):
    rng = f.rng
    # Keep loose stones clear of the scoop so that they cannot hover
    # when the moving surface under them is dug away.
    for i in range(19):
        x = rng.choice([-1, 1])*rng.uniform(.816, 1.048)
        z = rng.choice([-1, 1])*rng.uniform(.616, .894)
        p = f.at((x, f.ground(x, z)+.027, z), rng.uniform(0, tau))
        r = rng.uniform(.009, .025)
        p.oval((0, 0, 0), (r*1.14, r, r), rng.choice(
            [(159, 131, 98), (206, 178, 126), (83, 68, 51)]), 'stone', 5)
    for first, last in [((-1.054, -.625), (.553, -.946)),
                        ((.558, -.941), (1.001, -.656)),
                        ((-.945, .611), (-.416, .892))]:
        a, b = first
        u, v = last
        f.beam((a, f.ground(a, b)+.027, b), (u, f.ground(u, v)+.042, v),
               .132, .026, GREY, 'greywood', .004)
    # A thin reddish length of hose lies against the far edge.
    pts = []
    for x, z in ((-.62, -.734), (-.104, -.832), (.354, -.84),
                 (.815, -.723), (1.315, -.61)):
        pts.append((x, f.ground(x, z)+.047, z))
    f.path(pts, .011, (117, 52, 48), 'rubber')


def crate(f):
    dark = (48, 53, 49)
    f.box((0, .009, 0), (.431, .018, .312), dark, 'rubber')
    for s in (-1, 1):
        for j in range(7):
            h = .038+.028*j
            w = .014 if j in (0, 6) else .006
            f.box((0, h, s*.151), (.437, w, .011), dark, 'rubber')
            f.box((s*.211, h, 0), (.013, w, .309), dark, 'rubber')
        for x in np.linspace(-.207, .207, 14):
            f.box((x, .107, s*.151), (.007, .218, .013), dark, 'rubber')
        for z in np.linspace(-.147, .147, 11):
            f.box((s*.209, .107, z), (.012, .218, .007), dark, 'rubber')


def spade(f, length, color, rake=False):
    f.rod((-.021, .021, 0), (length, .016, 0),
          .014, (219, 188, 144), 'pine', n=7)
    f.rod((length-.057, .018, 0), (length+.01, .018, 0),
          .019, color, 'paint')
    if rake:
        f.box((-.021, .026, 0), (.025, .02, .189), color, 'paint')
        for j in range(9):
            z = (j-4)*.021
            f.rod((-.028, .023, z), (-.069, .004, z),
                  .006, color, 'paint', n=4)
    else:
        f.quad((0, .016, -.058), (-.159, .023, -.079),
               (-.159, .023, .079), (0, .016, .058), color, 'paint')
        for s in (-1, 1):
            f.beam((0, .028, s*.057), (-.156, .031, s*.077), .026, .007,
                   color, 'paint')
        f.path([(length, .017, 0), (length+.03, .014, -.044),
                (length+.063, .017, -.034), (length+.063, .017, .034),
                (length+.03, .017, .044), (length, .017, 0)],
               .008, color, 'rubber')


def sandpit(yard):
    f = yard.frame(-2.13, -15.16, -.177)
    sand(f)
    # SandPlay owns the stand, moving boom, bucket and continuous sand.
    # Only the small permanent base blocks normal walking here.
    base = f.at((-.617, .049, -.161), .482)
    base.obstacle((0, 0), .354, .338, .362)
    crate(f.at((-.946, f.ground(-.946, -.642)+.033, -.642), -.237))
    spade(f.at((.737, .099, -.14), 2.094), .511, (247, 201, 49))
    spade(f.at((.418, .076, .517), -.158), .456, (55, 108, 157), True)
    spade(f.at((.75, .057, -.53), 2.77), .288, (209, 54, 91))
    p = f.at((.096, .042, .763), .754)
    pail(p, (59, 159, 111), .098, .103, handle=(212, 171, 75),
         wire=.004, bottom=(197, 165, 121))
    p.lathe([(.071, .083), (.083, 0)], (209, 177, 108), 'earth', 14)
    v = f.at(layer='summer')
    thicket(v, (-1.132, .076), (.283, .884), 66, .315)
    thicket(v, (-.294, .939), (.774, .248), 38, .193, .098)
    thicket(v, (.622, -.922), (.387, .186), 38, .289, .16)
    thicket(v, (1.107, .416), (.226, .647), 32, .254, .1)
    for x, z in [(-.749, .296), (-.701, .512), (.595, -.691)]:
        thicket(v.at((x, .055, z)), (0, 0), (.061, .041), 6, .172, .065)
