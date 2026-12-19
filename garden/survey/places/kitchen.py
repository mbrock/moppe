"""The west wall cooking station and wash stand, in metres.

The active copper pipe and crate come from Waterworks in both modes.
Use its workbench pivot and post offsets. The rest is loosely assembled
on sleepers. The sink end is cantilevered beyond the last stack.
"""
from math import cos, pi, sin, tau

import numpy as np

from .foliage import radial
from .geometry import Y

PINE = (226, 194, 149)
ASH = (208, 182, 149)
DARK = (63, 53, 48)
TILE = (202, 189, 173)
OCHRE = (222, 169, 130)
RUST = (153, 85, 64)
TOP = .776
PIERS = (-1.115, -.361, .369)


def foundation(f):
    """Two long runners with pale aggregate and a folded weed barrier."""
    rng = f.rng
    u, v = np.mgrid[-2.385:.56:37j, -.387:.519:13j]
    mesh = []
    for i, row in enumerate(u):
        strip = []
        for j, x in enumerate(row):
            z = v[i, j]
            edge = j in (0, len(row)-1)
            z += rng.uniform(-.041, .041) if edge else 0
            lift = rng.uniform(.002, .046 if edge else .011)
            strip.append((x, f.ground(x, z)+lift, z))
        mesh.append(strip)
    f.surface(np.array(mesh)[:, ::-1], (87, 86, 93), 'mesh')
    # Gravel grains in irregular patches between and outside the rails.
    centers = [(-1.68, .01, .37, .168), (-.734, .408, .698, .033),
               (-.18, -.311, .372, .059)]
    for x, z, a, b in centers:
        for i in range(195):
            t, r = rng.uniform(0, tau), rng.uniform()**.59
            px, pz = x+a*r*cos(t), z+b*r*sin(t)
            c = rng.choice([(166, 167, 174), (189, 183, 166),
                            (117, 118, 127)])
            h = rng.uniform(.006, .016)
            f.oval((px, f.ground(px, pz)+.015, pz), (h, .008, h*.83),
                   c, 'stone', 4)
    for i, z in enumerate([-.21, -.05, .109, .276]):
        # A pair of shorter spacers only beneath the three piers.
        end = -2.37 if i in (0, 3) else -1.237
        f.box(((end+.507)/2, .024, z), (.507-end, .079, .148),
              ASH if i == 2 else PINE, 'pine', .004)
        for x in (-1.107, -.339, .357):
            h = f.ground(x, z)
            if h < -.014:
                f.box((x, (.001+h)/2, z), (.202, .033-h, .123),
                      (139, 124, 101), 'greywood')
    # Five ridges in the face of each stacked masonry support.
    for j, x in enumerate(PIERS):
        p = f.at((x, .0635, .033), [.009, -.007, .019][j])
        p.box((0, .009, 0), (.22, .018, .554), (158, 113, 95),
              'brick', .003)
        for i in range(5):
            tint = np.array([185, 184, 181])*rng.uniform(.93, 1.074)
            p.box((rng.uniform(-.004, .004), .067+i*.105, 0),
                  (.168, .103, .494+rng.uniform(-.009, .009)),
                  tint, 'stone', .005)
        # Keep the underside of the counter open to a jet of water.
        p.obstacle((0, 0), .168, .49, .543, .017)
    # The shallow black pan appears on the loose trivet in the earlier
    # assembly photographs. Give it a stowage spot under the worktop.
    p = f.at((-.739, .064, .052), -.043)
    p.box((0, .008, 0), (.456, .016, .541), (174, 143, 125),
          'brick', .006)
    p.lathe([(.017, .161), (.022, .192), (.056, .219), (.11, .234),
             (.119, .236), (.119, .23), (.056, .212), (.027, .175),
             (.027, 0)], (57, 55, 59), 'iron', 32)
    p.lathe([(.099, .234), (.113, .238)], (109, 91, 77), 'rust', 32)
    # Bent wire shelf leaning against the left pier.
    p = f.at((-1.376, .064, .077), .113)
    for z in np.linspace(-.242, .242, 19):
        p.rod((0, 0, z), (.168, .452, z), .003, RUST, 'rust', 4)
    for t in (0, .051, .214, .416, .446):
        x = .168*t/.452-.004
        p.rod((x, t, -.242), (x, t, .242), .004, DARK, 'iron', 4)
    for z in (-.232, .232):
        p.path([(.147, .391, z), (.168, .47, z), (.192, .517, z),
                (.226, .519, z), (.228, .49, z)], .004, RUST, 'rust', 5)
    # A small length of disused pipe on its side.
    a = -.992
    p = f.at((-1.79, f.ground(-1.79, .085)+.113, .085),
             axes=[-Y, radial(a), radial(a+pi/2)])
    p.lathe([(-.082, .099), (.082, .099), (.082, .076),
             (-.082, .076), (-.082, .099)], (172, 158, 142), 'stone', 15)


def boards(f):
    for z in (-.169, .236):
        f.box((.013, .642, z), (2.628, .076, .071), PINE, 'pine', .004)
        f.obstacle((.013, z), 2.628, .071, .68, .604)
    for i, x in enumerate([-1.207, -1.013, -.792, -.599, -.398, -.111,
                           .136, .411, .562, .767, 1.116]):
        p = f.at((x, .711, .039), f.rng.uniform(-.018, .018))
        a = f.rng.uniform(.28, .335)
        c = [PINE, (185, 134, 105), (203, 170, 142), ASH][i % 4]
        p.beam((0, 0, -a), (0, 0, a), .062, .107, c, 'greywood', .004)
        if i >= 3:
            p.box((-.012, -.006, a+.001), (.061, .016, .004),
                  (116, 88, 59), 'grain')
    f.obstacle((.019, .042), 2.727, .552, TOP, .68)
    f.box((.958, TOP-.017, .044), (.792, .034, .557),
          (224, 203, 170), 'pine', .004)
    f.box((-.067, .751, .044), (1.272, .018, .594), ASH, 'greywood')
    f.box((-.068, .803, -.237), (1.255, .093, .032), PINE, 'pine', .004)
    f.box((.563, .82, .003), (.02, .159, .736), PINE, 'pine', .003)
    # The old fire bricks at the sink end have mortar on the arrises.
    for i in range(2):
        p = f.at((.493, .812, -.092+i*.244), -.057+i*.084)
        p.box((0, 0, 0), (.112, .104, .235), (195, 141, 118),
              'brick', .006)
        for _ in range(6):
            x, z = f.rng.uniform(-.035, .035), f.rng.uniform(-.075, .075)
            p.oval((x, .051, z), (.028, .009, .049),
                   (214, 208, 178), 'stone', 6)
    for i in range(3):
        x = -.49+i*.354
        f.at((x, TOP-.008, .041), [.008, .017, -.009][i]).box(
            (0, 0, 0), (.35, .016, .492),
            [(200, 186, 168), TILE, (201, 202, 194)][i], 'stone', .002)
    f.box((-.397, .811, .011), (.115, .069, .312),
          OCHRE, 'brick', .004)
    f.box((-.561, .816, -.131), (.193, .08, .119),
          (183, 107, 81), 'brick', .008)
    f.at((-.572, .787, .22), .04).box((0, 0, 0), (.212, .022, .284),
                                        RUST, 'brick', .003)
    # The tapered strip of wire grid at the front of the draining board.
    for i in range(3):
        z = .302+.014*i
        f.rod((-.417, .771, z), (.41, .771, z), .003, DARK, 'iron', 4)
    for x in np.linspace(-.417, .41, 25):
        f.rod((x, .774, .286), (x, .774, .345), .0027, DARK, 'iron', 4)


def build(yard):
    # Match k_workbench_origin and the sink rotation in waterworks.cc.
    f = yard.frame(-8.20, -10.33, .048-pi/2, .429)
    foundation(f)
    boards(f)
    f.wall((-1.345, .042), (1.383, .042))
