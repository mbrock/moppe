"""Raised timber house, veranda, shaded sitting room and worn sand."""
from math import cos, sin, pi, tau

import numpy as np

from .geometry import X
from .foliage import leaf, radial, thicket
from .sand import sandpit

RED = (141, 57, 64)
DARK = (107, 38, 40)
PINE = (213, 176, 120)
BEAM = (181, 133, 86)
GREY = (170, 150, 115)
BOLT = (136, 130, 113)
FLOOR = 1.242
RISE = .108
EAVES = FLOOR+13*RISE
RIDGE = EAVES+.637


def carcass(f):
    for x in (-.876, .296, .91):
        for z in (-.837, .837):
            f.beam((x, f.ground(x, z)-.065, z), (x, FLOOR-.061, z),
                   .076, .081, BEAM, 'pine', .004, up=X)
            f.rod((x, 1.131, z), (x, 1.131, z+np.sign(z)*.072), .012,
                  BOLT, 'zinc', n=7)
        f.box((x, 1.146, 0), (.078, .116, 1.79), BEAM, 'pine', .005)
    for s in (-1, 1):
        z = s*.839
        f.box((0, 1.146, z), (1.916, .112, .081), BEAM, 'pine', .003)
        f.beam((-.876, .543, z), (-.356, 1.137, z),
               .059, .069, BEAM, 'pine', .004)
        f.beam((.296, .741, z), (-.039, 1.134, z),
               .059, .069, BEAM, 'pine', .004)
        f.beam((.296, .892, z), (.538, 1.13, z),
               .061, .07, BEAM, 'pine', .004)
        f.beam((.915, .607, .839*s), (.915, 1.125, .311*s),
               .064, .06, BEAM, 'pine', .004)
    # The under-deck joists and decking run in opposite directions.
    for i in range(7):
        x = -.756+.245*i
        f.box((x, 1.167, 0), (.049, .072, 1.744), PINE, 'pine', .003)
    for i in range(17):
        z = (i-8)*.104
        f.box((.012, FLOOR-.019, z), (1.925, .038, .101),
              f.rng.choice([(194, 161, 125), (199, 171, 132),
                            (202, 166, 112)]), 'pine', .003)
        for x in (.353, .886):
            f.rod((x, FLOOR-.003, z), (x, FLOOR+.002, z),
                  .005, BOLT, 'iron', n=5)
    f.obstacle((0, 0), 1.86, 1.697, FLOOR, FLOOR-.143)


def window(f, x, low, w, h, painted):
    y = low+h/2
    trim = RED if painted else (205, 178, 135)
    for s in (-1, 1):
        t = x+s*(w/2+.019)
        f.beam((t, low-.017, .024), (t, low+h+.023, .024),
               .044, .049, trim, 'paint' if painted else 'pine', .003, up=X)
        f.box((x, y+s*(h/2+.02), .031), (w+.087, .041, .064), trim,
              'paint' if painted else 'pine', .004)
    f.box((x, y, .009), (w, .018, .024), PINE, 'pine', .002)
    f.box((x, y, .01), (.018, h, .023), PINE, 'pine', .003)
    # Slim glazing in the two opposing windows, open on the veranda.
    if painted or x == 0:
        glass = f.at(layer='cloth')
        glass.quad((x-w/2, low, 0), (x+w/2, low, 0),
                   (x+w/2, low+h, 0), (x-w/2, low+h, 0),
                   (96, 123, 130), 'plain')


def siding(f, width, opening=None, door=False, unpainted=False,
           gable=False):
    """Frame runs along local X. The painted side faces positive Z."""
    end = width/2
    rng = f.rng
    for j in range(13):
        y = FLOOR+(j+.5)*RISE
        spans = [(-end, end)]
        if door and j < 12:
            spans = [(-end, -.742), (-.155, end)]
        if opening and 7 <= j < 11:
            w = .416 if door else .421
            a, b = spans[-1]
            spans[-1:] = [(a, opening[0]-w/2), (opening[0]+w/2, b)]
        for a, b in spans:
            board = rng.uniform(.885, 1.065)*np.array(PINE)
            f.box(((a+b)/2, y, 0), (b-a, RISE-.001, .032),
                  board, 'pine', .003)
            if not unpainted:
                f.box(((a+b)/2, y, .018), (b-a, RISE-.002, .009),
                      np.array(RED)*rng.uniform(.934, 1.046), 'paint', .002)
        if unpainted and j >= 2:
            # Brush strokes peter out on individual boards at different
            # distances from the corner. Keep a few bare gaps between.
            run = rng.uniform(.059, .178) if j != 10 else .371
            for k in range(6):
                h = y+(k-3)*RISE/6+.003
                d = run*rng.uniform(.72, 1.15)
                if (k+j) % 4 == 2:
                    d *= .6
                if j < 6 and rng.random() < .49:
                    continue
                f.quad((end-d, h, .017), (end, h, .017),
                       (end, h+.017, .017), (end-d*.8, h+.017, .017),
                       np.array(RED)*rng.uniform(.84, 1.08), 'paint')
        for s in (-1, 1):
            x = s*(end-.044)
            f.rod((x, y, .015), (x, y, .026),
                  .003, BOLT if unpainted else DARK, 'iron', n=5)
    if opening:
        window(f, opening[0], FLOOR+7*RISE, .416 if door else .421, 4*RISE,
               opening[1])
    for s in (-1, 1):
        x = s*(end-.048)
        f.beam((x, FLOOR, -.033), (x, EAVES, -.033),
               .041, .038, PINE, 'pine', .002, up=X)
    if not opening:
        for x in (-.29, .29):
            f.box((x, (FLOOR+EAVES)/2, -.043),
                  (.034, EAVES-FLOOR, .051), PINE, 'pine', .003)
    if not gable:
        return
    roof = f.at(layer='roof')
    roof.box((0, EAVES, -.051), (width, .046, .063), BEAM, 'pine')
    for j in range(6):
        y = EAVES+j*.106
        w = end*(6-j)/6
        v = end*(5-j)/6
        for z, color in ((.019, RED), (-.019, PINE)):
            pts = [(-w, y, z), (w, y, z),
                   (v, y+.105, z), (-v, y+.105, z)]
            roof.quad(*(pts if z > 0 else pts[::-1]), color,
                      'paint' if z > 0 else 'pine')
    for x in (-.442, 0., .442):
        h = (RIDGE-EAVES)*(1-abs(x)/end)
        roof.box((x, EAVES+h/2, -.048), (.036, h, .054),
                 PINE, 'pine', .003)


def roof(f):
    r = f.at(layer='roof')
    pitch = np.arctan(.637/.846)
    c, t = cos(pitch), sin(pitch)
    length = 1.243
    for side in (-1, 1):
        p = r.at((0, RIDGE, 0), axes=[X, [0, c, side*t], [0, -side*t, c]])
        # Under the felt each roof board is visible from the veranda.
        for j in range(12):
            u = side*length*(j+.5)/12
            p.box((0, .013, u), (2.051, .027, length/12-.001),
                  f.rng.choice([(206, 166, 112), (215, 187, 143),
                                (192, 154, 111)]), 'pine', .002)
        for x in (-.512, .512):
            p.box((x, .038, side*length/2), (1.021, .021, length+.006),
                  (80, 77, 80), 'stone')
        for x in (-1.023, 1.023):
            p.box((x, .014, side*length/2), (.038, .074, length+.005),
                  RED, 'paint', .003)
        for x in (-.897, -.378, .272, .91):
            p.box((x, -.032, side*length/2), (.048, .068, length-.024),
                  BEAM, 'pine', .003)
        p.box((.008, .053, side*length/2), (.021, .009, length),
              (104, 102, 102), 'grain')
        for j in range(5):
            z = side*(.106+j*.263)
            p.rod((.008, .055, z), (.008, .061, z), .008, BOLT, 'zinc', 6)
        p.box((0, -.024, side*(length-.021)), (2.035, .066, .047),
              (204, 158, 108) if side < 0 else RED,
              'pine' if side < 0 else 'paint', .003)
        p.box((0, .057, side*.041), (2.044, .014, .093),
              (122, 116, 113), 'zinc', .003)
    r.box((0, RIDGE-.053, 0), (2.072, .096, .052), BEAM, 'pine', .003)


def cabin(f):
    siding(f.at((-.317, 0, .841)), 1.232, (0, True))
    siding(f.at((-.317, 0, -.841), pi), 1.232, (0, False),
           unpainted=True)
    siding(f.at((-.922, 0, 0), pi/2), 1.691, gable=True)
    siding(f.at((.292, 0, 0), -pi/2), 1.691, (.366, False),
           door=True, gable=True)
    # The leaf opens into the cabin, clear of the stair head.
    door = f.at((.254, 0, .744), pi+.07)
    for i in range(6):
        x = i*.096+.047
        door.beam((x, FLOOR+.016, 0), (x, FLOOR+12*RISE-.017, 0),
                  .094, .023, BEAM, 'pine', .003, up=X)
    for h in (1.363, 2.389):
        door.box((.291, h, -.021), (.54, .059, .027), BEAM, 'pine')
        door.rod((0, h-.034, 0), (0, h+.036, 0), .008, BOLT, 'zinc')
    door.beam((.058, 1.392, -.021), (.528, 2.359, -.021),
              .058, .027, PINE, 'pine', .003, up=X)
    door.rod((.512, 1.873, -.012), (.512, 1.873, -.069),
             .017, BOLT, 'iron')
    door.oval((.512, 1.873, -.071), (.031, .031, .026),
              (119, 89, 59), 'pine')
    # A child's folding chair visible through the window.
    chair = f.at((-.644, FLOOR, .326), -.88)
    wood = (143, 92, 63)
    for s in (-1, 1):
        x = s*.148
        chair.beam((x, 0, .134), (x, .546, -.206),
                   .025, .026, wood, 'pine', .002)
        chair.beam((x, 0, -.126), (x, .27, .117),
                   .024, .023, wood, 'pine', .002)
        chair.rod((x, .147, 0), (x+s*.021, .147, 0), .014, BOLT, 'iron')
    for j in range(4):
        chair.box((0, .266, -.114+.074*j), (.334, .021, .065),
                  wood, 'pine', .004)
    chair.box((0, .512, -.178), (.337, .093, .022), wood, 'pine', .004)
    roof(f)


def balcony(f):
    # Slender balustrades, a longer handrail to the east and yellow
    # binding tape on the post immediately above the ladder.
    for s in (-1, 1):
        h = f.at((.917, 0, s*.849))
        h.beam((0, FLOOR, 0), (0, 2.621 if s > 0 else 2.037, 0),
               .064, .068, PINE, 'pine', .005, up=X)
    for j in range(15):
        z = -.781+j*.1116
        f.beam((.91, FLOOR+.019, z), (.91, 1.859, z),
               .031, .037, PINE, 'pine', .003, up=X)
    for j in range(4):
        x = .4+j*.139
        f.beam((x, FLOOR+.021, -.842), (x, 1.849, -.842),
               .034, .032, PINE, 'pine', .003, up=X)
    for y in (FLOOR+.014, 1.863):
        f.beam((.91, y, -.855), (.91, y, .854), .032, .072,
               GREY, 'greywood', .004)
        f.box((.612, y, -.845), (.576, .033, .071), GREY,
              'greywood', .004)
    a = f.at((1.025, 1.686, -.081), pi/2)
    terra = (187, 94, 74)
    a.box((0, .022, 0), (.94, .039, .135), terra, 'brick')
    a.box((0, .134, 0), (.918, .046, .124), (87, 67, 45), 'earth')
    for side in (-1, 1):
        a.box((0, .096, side*.071), (.952, .144, .012), terra,
              'grain', .004)
        a.box((0, .172, side*.074), (.961, .019, .026), terra, 'grain')
        a.box((.469*side, .095, 0), (.014, .147, .144), terra, 'grain')
        x = .283*side
        a.path([(x, .16, -.09), (x, -.007, -.09), (x, -.007, .093),
                (x, .203, .093), (x, .203, .151), (x, .172, .156)],
               .008, (56, 59, 52), 'iron')
    brush = a.at(layer='summer')
    for j in range(17):
        x = -.418+j*.052
        z = f.rng.uniform(-.041, .041)
        h = f.rng.uniform(.045, .211)
        brush.rod((x, .154, z), (x, .159+h, z),
                  .003, (124, 139, 66), 'leaf', 5)
        for b in range(4):
            leaf(brush, (x, .163+.22*h*b, z), j+2.331*b, .053,
                 .011, .018, .014, (133, 149, 71))
        if j % 3:
            color = f.rng.choice([(216, 92, 131), (213, 147, 73),
                                  (245, 231, 207)])
            for k in range(5):
                p = (x, .161+h, z)+.015*radial(k*tau/5)
                brush.oval(p, (.011, .016, .009), color, 'leaf', 5)


def ladder(f):
    for x in (.356, .876):
        a = (x, f.ground(x, 1.736)-.048, 1.736)
        b = (x, FLOOR-.012, .84)
        f.beam(a, b, .092, .053, BEAM, 'pine', .004)
        f.beam((x, .561, 1.743), (x, 1.853, .856),
               .065, .049, BEAM, 'pine', .005)
        f.beam((x, f.ground(x, 1.712)-.046, 1.712), (x, .619, 1.712),
               .063, .061, BEAM, 'pine', .004, up=X)
        f.beam((x, FLOOR-.032, .862), (x, 2.013, .862),
               .057, .061, BEAM, 'pine', .004, up=X)
        for h in (.551, 1.793):
            z = 1.765 if h < 1 else .922
            f.rod((x, h, z-.026), (x, h, z+.014), .011, BOLT, 'zinc', 7)
    foot = f.ground(.616, 1.736)
    for i in range(1, 6):
        u = i/6
        z = 1.736-.894*u
        h = foot+(FLOOR-foot)*u
        f.box((.616, h-.019, z), (.538, .039, .107),
              BEAM, 'pine', .004)
        for s in (-1, 1):
            x = .616+.283*s
            f.rod((x, h-.019, z), (x+.011*s, h-.019, z),
                  .008, BOLT, 'zinc', 6)
    f.path([(.311, 1.817, .879), (.333, 1.849, .829),
            (.392, 1.874, .823), (.398, 1.831, .906),
            (.327, 1.812, .902), (.359, 1.693, .851),
            (.381, 1.434, .794), (.36, 1.308, .749)],
           .016, (236, 177, 42), 'canvas', 6)
    f.obstacle((.616, 1.287), .573, .883, FLOOR, foot)


def chute(f):
    # Use the same crest, change of grade and runout as the on-foot game.
    profile = [(-.69, 1.304), (-.42, 1.29), (-.16, 1.2),
               (1.27, .29), (1.62, .132), (1.99, .11)]
    for s in (-1, 1):
        for i in range(len(profile)-1):
            x, h = profile[i]
            u, k = profile[i+1]
            z = -1.30+s*.321
            f.beam((x, h+.036, z), (u, k+.036, z), .176, .043,
                   GREY, 'greywood', .004)
            f.beam((x, h+.127, z), (u, k+.127, z), .014, .052,
                   (145, 145, 146), 'zinc', .003)
            f.rod((x, h+.046, z), (x, h+.046, z+s*.029),
                  .009, BOLT, 'iron', n=7)
        f.box((1.721, .006, -1.30+.316*s), (.126, .248, .068),
              BEAM, 'greywood')
    # Worn strip down the middle, finger-broad grey side strips.
    for left, right, shade in [(-.308, -.21, 86), (-.21, .21, 101),
                                (.21, .308, 86)]:
        f.surface([[(x, y, -1.3+z) for z in (right, left)]
                   for x, y in profile], (shade, shade-4, shade+4), 'rubber')
    for (x, h), (u, k) in zip(profile, profile[1:]):
        f.beam((x, h-.037, -1.30), (u, k-.037, -1.30),
               .05, .614, (98, 79, 62), 'greywood')
        if h > .34:
            f.obstacle(((x+u)/2, -1.30), u-x, .675, h+.08, k-.08)
    # Plywood panel between the sofa and the upper half of the slide.
    f.box((.036, .594, -.962), (1.71, 1.02, .024), GREY, 'greywood')


def build(yard):
    f = yard.frame(-3.246, -18.022, .067, .633)
    carcass(f)
    cabin(f)
    balcony(f)
    ladder(f)
    chute(f)
    living_room(f)
    sandpit(yard)
    # The short path across the slide exit cuts through two much
    # taller strips of white-flowering weeds along the supports.
    g = f.at((0, 0, 0), layer='summer')
    thicket(g, (1.69, -2.146), (.936, .335), 104, .633, .41)
    thicket(g, (1.416, -.784), (.546, .223), 56, .411, .29)
    thicket(g, (-1.21, -.656), (.211, .469), 44, .422, .27)
    thicket(g, (.849, 1.495), (.218, .37), 25, .237, .12)
    thicket(g, (-.856, 2.118), (.393, .174), 23, .216, .13)
    thicket(g, (.012, 1.403), (.364, .284), 34, .411, .31)
    thicket(g, (-1.184, 2.846), (.518, .614), 68, .458, .26)
    thicket(g, (2.516, 1.174), (.684, .72), 74, .446, .276)
    thicket(g, (2.734, 1.474), (.348, .394), 23, .616, .64)


def cushion(f, centre, radii, color, softness=.47, lean=0, sag=0):
    """Rounded cushions with a dent along the seat and double piping."""
    def rounded(axis):
        return np.sign(axis)*np.abs(axis)**softness

    def ring(v):
        a = np.linspace(0, tau, 23)
        h = rounded(sin(v))
        r = rounded(cos(v))
        x = r*rounded(np.cos(a))
        z = r*rounded(np.sin(a))
        y = h-sag*np.maximum(0, h)*(1-x*x)*(1-z*z)
        xyz = np.stack((x, y, z-lean*h), axis=-1)
        return centre+np.asarray(radii)*xyz

    f.surface([ring(v) for v in np.linspace(-pi/2, pi/2, 13)],
              color, 'canvas', smooth=True)
    for v in (-.72, .72):
        f.path(ring(v), .004, np.array(color)*.782, 'canvas', 4)


def beanbag(f):
    color = (248, 205, 48)
    grid = []
    rng = f.rng
    for i, (rx, ry, z, y) in enumerate([(0, 0, 0, -.024),
                                       (.381, .288, .028, .009),
                                       (.469, .337, .019, .147),
                                       (.474, .332, .008, .238),
                                       (.415, .297, -.014, .356),
                                       (.326, .233, -.087, .429),
                                       (.301, .163, -.149, .483),
                                       (.188, .117, -.191, .552),
                                       (.047, .039, -.229, .599),
                                       (0, 0, -.229, .596)]):
        ring = []
        for j in range(32):
            a = tau*j/32
            tuck = (1+.051*sin(5*a+.326*i)+.014*sin(13*a)
                    +rng.uniform(-.015, .015))
            h = y-.145*max(0, sin(a))*sin(pi*i/9)**3
            ring.append((rx*cos(a)*tuck-.179*y, h, z+ry*sin(a)*tuck))
        grid.append([*ring, ring[0]])
    f.surface(grid, color, 'canvas', smooth=True)
    for j in (0, 9, 17, 26):
        f.path([ring[j] for ring in grid[1:]], .004,
               (201, 147, 32), 'canvas', 5)
    f.path(grid[3], .004, (199, 157, 36), 'canvas', 4)
    f.obstacle((0, 0), .809, .627, .439)


def living_room(f):
    # The 2024 slatted chairs gave way to a burgundy two-seater. It
    # faces down the lawn between the slab and the diagonal bracing.
    rug = (101, 117, 112)
    grid = []
    for x in np.linspace(-.465, .974, 8):
        grid.append([(x, f.ground(x, z)+.013, z)
                     for z in np.linspace(.854, -.833, 10)])
    f.surface(grid, rug, 'canvas')
    sofa = f.at((.215, -.032, -.125))
    claret = (126, 35, 54)
    for s in (-1, 1):
        for q in (-1, 1):
            sofa.box((.546*s, .044, .344*q), (.102, .178, .102),
                     (84, 55, 39), 'greywood', .012)
    cushion(sofa, (0, .145, .034), (.648, .128, .428),
            (98, 29, 46), .32)
    cushion(sofa, (0, .481, -.326), (.649, .369, .126),
            (115, 33, 54), .53, .43)
    for s in (-1, 1):
        cushion(sofa, (.248*s, .318, .095), (.246, .109, .339),
                claret, .56, sag=.32)
        cushion(sofa, (.254*s, .603, -.216), (.272, .253, .118),
                (139, 43, 62), .55, .621)
        cushion(sofa, (.571*s, .369, -.014), (.106, .219, .455),
                claret, .49, .113)
        for j in range(3):
            sofa.oval((s*.251+.147*(j-1), .621, -.104),
                      (.016, .016, .01), (88, 31, 41), 'rubber')
    x, z = -.592, 1.064
    beanbag(f.at((x, f.ground(x, z)+.016, z), -.228))
    # Red inflatable horse in the grass near the sand.
    p = f.at((-.502, f.ground(-.502, 2.466), 2.466), -.76)
    red = (179, 36, 57)
    p.oval((0, .235, 0), (.264, .146, .131), red, 'rubber', 14)
    p.oval((.19, .373, 0), (.132, .157, .121), red, 'rubber', 14)
    p.oval((.283, .371, 0), (.089, .071, .096), red, 'rubber', 10)
    p.rod((-.186, .264, 0), (-.284, .323, 0), .038,
          red, 'rubber', end=.027)
    for s in (-1, 1):
        for q in (-1, 1):
            p.oval((s*.139, .102, q*.083), (.065, .124, .079),
                   red, 'rubber', 9)
        p.path([(.162, .46, .06*s), (.164, .535, .092*s),
                (.14, .579, .107*s)], [.042, .036, .016], red, 'rubber')
        p.oval((.231, .417, s*.104), (.021, .023, .012),
               (254, 226, 179), 'rubber', 8)
        p.oval((.238, .418, s*.115), (.009, .013, .008),
               (53, 46, 39), 'iron', 6)
