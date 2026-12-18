"""An old patch of sand with a little sit-on digger and loose tools."""
from math import cos, sin, tau

import numpy as np

from .foliage import thicket
from .objects import pail

YELLOW = (208, 155, 74)
BLACK = (48, 47, 49)
GREY = (183, 162, 134)


def sand(f):
    rng = f.rng
    grid, colors = [], []
    # In early pictures there is no square above-ground frame. A worn
    # edge fades into the turf. A few old boards show through later.
    for r in np.linspace(0, 1, 21):
        ring, tint = [], []
        for j in range(72):
            t = -tau*j/72
            k = r*(1+.052*cos(5*t)+.042*sin(7*t)+.014*cos(11*t))
            x = 1.16*k*np.sign(cos(t))*abs(cos(t))**.739
            z = .965*k*np.sign(sin(t))*abs(sin(t))**.759
            h = .056+(r**7)*(-.061+.027*sin(6*t))+.009*cos(16*x+z)
            h += .009*sin(18*z+4*x)+rng.uniform(-.005, .005)
            for cx, cz, size in ((.243, .097, .221), (-.093, .436, .167),
                                 (.557, -.306, .123)):
                d = np.hypot(x-cx, z-cz)/size
                h += .052*np.exp(-6.*(d-1)**2)-.044*np.exp(-4*d*d)
            warm = .91+.85*h-.22*r**7+rng.uniform(-.066, .059)
            if r == 0:
                h, warm = .059, .95
            tint.append(warm*np.array([201, 173, 130]))
            ring.append((x, f.ground(x, z)+h, z))
        grid.append([*ring, ring[0]])
        colors.append([*tint, tint[0]])
    uv = .5+np.asarray(grid)[:, :, [0, 2]]*.37
    f.surface(grid, colors, 'stone', uv, smooth=True)
    for i in range(74):
        x, z = rng.uniform(-.996, .994), rng.uniform(-.92, .92)
        p = f.at((x, f.ground(x, z)+.047, z), rng.uniform(0, tau))
        if i < 53:
            r = rng.uniform(.007, .023)
            p.oval((0, 0, 0), (r*1.14, r, r), rng.choice(
                [(152, 124, 95), (208, 180, 122), (83, 68, 51)]), 'stone', 5)
        else:
            p.quad((-.04, 0, 0), (.005, .009, .013), (.051, .012, 0),
                   (.012, .008, -.016), (136, 99, 58), 'grain')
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


def digger(p):
    # Foot cross, swivelling kingpin and a shallow moulded saddle.
    for i in range(2):
        a = p.at(angle=i*tau/4)
        a.rod((-.284, .032, 0), (.292, .032, 0), .017, YELLOW, 'paint')
        for s in (-1, 1):
            a.rod((.27*s, .032, 0), (.29*s, .032, 0), .02, BLACK, 'rubber')
    p.rod((0, .029, 0), (0, .284, 0), .023, YELLOW, 'paint')
    p.rod((0, .106, 0), (0, .18, 0), .035, YELLOW, 'paint')
    p.rod((0, .153, 0), (.312, .196, 0), .019, YELLOW, 'paint')
    grid = []
    for x, y, w in [(-.146, .324, .088), (-.108, .288, .133),
                    (-.024, .274, .134), (.039, .272, .107),
                    (.095, .294, .064), (.117, .299, .047)]:
        grid.append([(x, y+.018*q*q, q*w) for q in (1, .6, 0, -.6, -1)])
    p.surface(grid, BLACK, 'rubber')
    seat = np.array(grid)
    for edge in (seat[:, 0], seat[:, -1], seat[0], seat[-1]):
        p.path(edge, .009, BLACK, 'rubber')
    p.path([(-.141, .329, -.081), (-.162, .391, -.062),
            (-.163, .399, .061), (-.143, .326, .078)],
           .012, BLACK, 'rubber', 8)
    # The bucket pivots on the short drop link. Keep both linkage rods
    # attached at their visible pivot bolts.
    for s in (-1, 1):
        a, b = (.312, .196, s*.022), (.786, .129, s*.022)
        c, d = (.296, .372, s*.022), (.763, .219, s*.022)
        for start, end in [(a, b), (b, d), (d, c), (c, a),
                           (d, (.853, .078, s*.022))]:
            p.beam(start, end, .022, .013, YELLOW, 'paint', .003)
        for x, h, z in (a, b, c, d):
            p.rod((x, h, 0), (x, h, s*.033), .009, (138, 137, 130), 'zinc')
    for a, b, c in [((.296, .367, -.04), (.279, .471, -.069),
                     (.268, .569, -.081)),
                    ((.387, .186, .039), (.493, .433, .069),
                     (.534, .537, .071))]:
        p.rod(a, b, .01, YELLOW, 'paint')
        p.rod(b, c, .017, BLACK, 'rubber', n=9)
    profile = [(.773, .012), (.841, .009), (.889, .022),
               (.916, .049), (.919, .099), (.871, .156)]
    p.surface([[(x, y, z) for z in (-.072, .072)] for x, y in profile],
              BLACK, 'iron')
    for s in (-1, 1):
        p.faces([(x, y, .072*s) for x, y in profile],
                [(0, i, i+1) for i in range(1, 5)], BLACK)
    for z in (-.057, -.021, .021, .057):
        p.box((.764, .015, z), (.052, .017, .017), BLACK, 'iron')
    p.obstacle((.194, 0), .677, .255, .36)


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
    digger(f.at((-.617, .049, -.161), .482))
    crate(f.at((-.337, f.ground(-.337, -.58)+.061, -.58), -.237))
    spade(f.at((.737, .099, -.14), 2.094), .511, (247, 201, 49))
    spade(f.at((.418, .076, .517), -.158), .456, (55, 108, 157), True)
    spade(f.at((.413, .057, -.335), 2.77), .288, (209, 54, 91))
    p = f.at((-.116, .042, .742), .754)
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
