"""The low brick landings, half-barrel grill and soft green tunnel."""
from math import cos, pi, sin, tau

import numpy as np

from .foliage import maize, thicket, vine
from .geometry import X
from .objects import deadwood, pail, watering_can

IRON = (93, 73, 62)
WIRE = (146, 136, 117)
BRICKS = [(176, 122, 91), (163, 109, 72), (177, 154, 105),
          (141, 134, 101), (168, 139, 103), (125, 110, 97)]


def grill(yard):
    f = yard.frame(8.67, -23.49, .095)
    rng = f.rng
    # The pad shows through the grass in the spring pictures. The four
    # feet sit on the same datum even where the lawn drops away.
    for j in range(7):
        for i in range(5+(j % 2)):
            end = i in (0, 5) and j % 2
            x = (i-2-.5*(j % 2))*.264
            if end:
                x -= np.sign(x)*.063
            z = (j-3)*.131
            if (j, i) in [(0, 0), (6, 4), (5, 0), (1, 5)]:
                continue
            brick = f.at((x, -.014+rng.uniform(-.004, .004), z),
                         rng.uniform(-.035, .035))
            brick.box((0, 0, 0), (.132 if end else .254, .119, .123),
                      rng.choice(BRICKS), 'brick', .01)
    f.obstacle((0, 0), 1.13, .52, .72, .449)
    for s in (-1, 1):
        for q in (-1, 1):
            foot = (.469*s, .04, .204*q)
            top = (.423*s, .608, .158*q)
            f.beam(foot, top, .036, .038, IRON, 'rust', .005)
            f.box((.469*s, .053, .204*q), (.084, .012, .066), IRON, 'iron')
        f.beam((.451*s, .172, -.196), (.451*s, .172, .196),
               .024, .023, IRON, 'iron')
        f.beam((-.453, .172, .192*s), (.453, .172, .192*s),
               .021, .023, IRON, 'rust')

    # A thin cut cylinder with buckled ends, swaged rings and folded lips.
    y = .72
    angles = np.linspace(-pi/2, pi/2, 23)

    def shell(x, r):
        return [(x+.003*sin(4*t+12*x), y-r*cos(t)+.008*sin(12*x+t),
                 r*sin(t)+.005*cos(9*x+2*t)) for t in angles]

    stations = np.linspace(-.594, .594, 14)
    f.surface([shell(x, .271) for x in stations],
              (118, 79, 63), 'rust')
    colors = np.array([(121, 72, 60) if abs(t) > .88 else
                       (78, 58, 46) if abs(t) > .51 else
                       (54, 51, 46) for t in angles])
    f.surface([shell(x, .264)[::-1] for x in stations],
              np.tile(colors[::-1], (len(stations), 1)), 'rust')
    for s in (-1, 1):
        pts = shell(.594*s, .272)
        f.path(pts, .011, (117, 76, 57), 'iron')
        # Convex portions only. The end plate bends over the rim.
        end = [(.594*s, y-.047, 0), *pts]
        fan = [(0, j, j+1) for j in range(1, len(pts))]
        if s < 0:
            fan = [v[::-1] for v in fan]
        uv = [(.5+z/.56, .06+(y-h)/.32) for x, h, z in end]
        f.faces(end, fan, (118, 76, 56), 'rust', uv)
        f.path([pts[0], (.572*s, y-.042, -.115),
                (.565*s, y-.047, .067), pts[-1]], .009, IRON, 'iron')
        f.path([shell(x, .268)[0 if s < 0 else -1] for x in stations],
               .006, (151, 119, 97), 'iron')
        x = .243*s
        f.surface([shell(x-.014, .276), shell(x+.014, .276)],
                  (107, 60, 45), 'iron')
        f.path([(.52*s, y-.106, -.249), (.535*s, y-.01, -.244),
                (.54*s, y+.059, -.22), (.546*s, y+.086, -.155),
                (.546*s, y+.082, .19), (.533*s, y+.063, .224),
                (.511*s, y-.005, .238), (.497*s, y-.097, .244)],
               .006, WIRE, 'iron')
    # Char, a film of pale ash and a few splinters of unburnt kindling.
    f.oval((0, .471, 0), (.57, .025, .117), (83, 75, 69), 'earth', 14)
    for _ in range(43):
        x, z = rng.uniform(-.51, .51), rng.uniform(-.107, .107)
        c = rng.choice([43, 62, 86, 115, 145, 172])
        f.oval((x, .491, z), (.043, rng.uniform(.009, .029), .03),
               (c, c*.965, c*.878), 'stone', 6)
    for i in range(6):
        x, z = rng.uniform(-.32, .32), rng.uniform(-.092, .092)
        p = f.at((x, .511+i*.011, z), rng.uniform(-.7, .7))
        p.box((0, 0, 0), (.24, .025, .048),
              (187, 141, 81) if i % 2 else (59, 45, 37), 'pine', .004)
    # A broken red pot by the downhill foot.
    p = f.at((.73, f.ground(.73, .41), .41))
    p.lathe([(0, .067), (.124, .103), (.129, .097), (.009, .057)],
            (163, 82, 57), 'brick', 15, (.6, 5.84))


def potting_table(yard):
    f = yard.frame(2.31, -26.69, .177)
    red = (162, 46, 61)
    for s in (-1, 1):
        for q in (-1, 1):
            x, z = s*.34, q*.483
            foot = (x*1.04, f.ground(x*1.04, z*1.06)-.031, z*1.06)
            f.beam(foot, (x, .716, z), .073, .067,
                   (125, 102, 83) if s == 1 and q == -1 else red,
                   'paint', .003, up=X)
            f.rod((x, .667, z+.029*q), (x, .667, z+.038*q),
                  .012, WIRE, 'zinc')
        f.box((0, .657, s*.48), (.638, .109, .032), red, 'paint', .003)
        f.beam((s*.343, .656, -.451), (s*.343, .656, .451), .111, .032,
               red, 'paint', .004)
    f.box((0, .723, 0), (.915, .022, 1.235), (137, 122, 114),
          'greywood', .004)
    f.box((0, .735, .354), (.925, .004, .014), (212, 203, 188), 'zinc')
    pail(f.at((.183, .736, -.261), .12), handle=(237, 233, 217),
         wire=.009, bottom=(205, 185, 90))
    f.obstacle((0, 0), .91, 1.23, .734, .609)
    # A white perforated crate peeks through the weeds behind the table.
    x, z = .31, -1.353
    p = f.at((x, f.ground(x, z)-.042, z), -.146)
    white = (211, 210, 192)
    p.box((0, .021, 0), (.476, .046, .344), white, 'rubber')
    for s in (-1, 1):
        for h in (.074, .131, .189, .232):
            p.box((0, h, s*.163), (.47, .022, .015), white, 'rubber')
            p.box((s*.231, h, 0), (.014, .022, .343), white, 'rubber')
        for u in np.linspace(-1, 1, 9):
            p.box((.227*u, .138, s*.161), (.012, .218, .013),
                  white, 'rubber')
            p.box((.231*s, .138, .161*u), (.012, .218, .013),
                  white, 'rubber')
    for i in range(3):
        pot = p.at((i*.136-.157, .044, .044))
        pot.lathe([(0, .048), (.164, .068), (.169, .082), (.18, .082),
                   (.184, .067), (.08, .052)], (82, 61, 51), 'iron')


NET = (70, 172, 137)
HEM = (39, 114, 94)
STEEL = (166, 170, 160)
PINE = (226, 190, 135)
R = .993
EAVE = 1.17
HALF = 1.51


def hoops(f):
    r = f.at(layer='roof')
    for x in np.linspace(-HALF, HALF, 4):
        for s in (-1, 1):
            z = s*R
            f.rod((x, f.ground(x, z)-.053, z), (x, EAVE, z),
                  .019, STEEL, 'zinc', 9)
            f.rod((x, EAVE-.09, z), (x, EAVE+.02, z),
                  .025, (110, 117, 109), 'zinc')
        r.path([(x, EAVE+R*sin(t), -R*cos(t))
                for t in np.linspace(0, pi, 23)], .019, STEEL, 'zinc')
    r.rod((-HALF, 2.155, 0), (HALF, 2.155, 0), .017, STEEL, 'zinc')
    for s in (-1, 1):
        for h in (.06, .48, EAVE):
            f.rod((-HALF, h, R*s), (HALF, h, R*s), .013, STEEL, 'zinc')
        f.rod((.65, .025, s*.978), (1.51, 1.16, s*.978),
              .012, STEEL, 'zinc')
        f.rod((-1.5, 0, .53*s), (-1.5, 1.89, .53*s),
              .015, HEM, 'paint')
        # Two raised growing rails leave the metre-wide centre path open.
        f.obstacle((0, .775*s), 3.03, .511, .244 if s > 0 else .19, -.1)
    f.wall((1.51, -1), (1.51, 1))


def cover(f):
    roof = f.at(layer='roof')
    net = f.at(layer='roof-cloth')
    cloth = f.at(layer='cloth')
    xs = np.linspace(-HALF, HALF, 37)

    def skin(x, a):
        wave = sin(3*pi*(x+HALF)/(2*HALF))**2
        sag = .05*wave*sin(a)**2
        rad = R+.029+.006*cos(43*x+3*a)+.006*sin(19*a+6*x)
        return x, EAVE+rad*sin(a)-sag, -rad*cos(a)

    # The span between hoops drops at the crown. A darker hem follows
    # every hoop. Join the panels at the two eaves.
    for i in range(3):
        a = np.linspace(0, pi, 21)
        xspan = xs[i*12:i*12+13]
        net.surface([[skin(x, t) for t in a] for x in xspan], NET, 'mesh')
    for x in xs[::12]:
        roof.path([skin(x, a) for a in np.linspace(0, pi, 29)],
                  .009, (107, 181, 141), 'canvas', 6)
    for s in (1, -1):
        def wall(x, h):
            d = (.007*sin(24*x+6*h)+.013*cos(14*h+3*x)
                 +.004*sin(43*x+23*h))
            g = f.ground(x, s*R)-.024
            t = max(0, 1-h/.28)
            return x, h+t*g, s*(R+.03+d+.062*t*t)

        def strip(left, right, low, high, nx, ny):
            a = np.linspace(left, right, nx)
            heights = np.linspace(low, high, ny)
            if s < 0:
                a = a[::-1]
            cloth.surface([[wall(x, h) for h in heights] for x in a],
                          NET, 'mesh')

        strip(-HALF, HALF, 0, .479, 38, 6)
        strip(-HALF, HALF, .994, EAVE+.01, 38, 3)
        f.path([wall(x, .054) for x in xs], .014, HEM, 'canvas', 5)
        f.path([wall(x, EAVE) for x in xs], .013, HEM, 'canvas', 5)
        left = -HALF
        for x in (-.958, 0, .958):
            strip(left, x-.334, .479, .994, 6, 6)
            left = x+.334
            # One flap rolls up. The matching mesh panels stay closed.
            opened = x == 0 and s > 0
            c = (132, 194, 161) if opened else (66, 153, 125)
            pane = np.array([[wall(t, h) for h in np.linspace(.479, .994, 6)]
                             for t in np.linspace(x-.334, x+.334, 9)])
            if not opened:
                pane[:, 0, 2] += .026*s
                pane[:, 1, 2] += .012*s
            cloth.surface(pane if s > 0 else pane[::-1], c, 'mesh')
            for i in (0, -1):
                f.path(pane[i], .011, HEM, 'canvas')
            f.path(pane[:, 0], .014, HEM, 'canvas')
            f.path(pane[:, -1], .033 if opened else .011, HEM, 'mesh')
            if opened:
                for q in (-.25, .25):
                    f.rod((q, .928, s*1.058), (q, 1.046, s*1.067),
                          .008, WIRE, 'canvas', n=5)
        strip(left, HALF, .479, .994, 5, 6)
        # Zipped door tapes. The lower fabric flares at the soil.
        for x in (-1.519, 1.519):
            f.path([(x, h, s*(R+.019)) for h in (0, .42, EAVE)],
                   .014, HEM, 'canvas')
        cloth.quad((-1.528, -.136, .54*s), (-1.528, -.125, 1.048*s),
                   (-1.528, EAVE, 1.023*s), (-1.528, EAVE, .54*s),
                   NET, 'mesh')
        roof.path([(-1.531, EAVE, s*.54), (-1.531, 1.90, s*.54),
                   (-1.531, 1.926, 0)], .012, HEM, 'canvas')
        f.rod((-1.531, -.069, s*.54), (-1.531, EAVE, s*.54),
              .012, HEM, 'canvas')
    # Rear gable and front overdoor. The arch is a set of vertical strips
    # to avoid triangulating a concave outline through the opening.
    cloth.quad((1.524, -.129, R), (1.524, -.129, -R),
               (1.524, EAVE, -R), (1.524, EAVE, R), NET, 'mesh')
    for x in (-1.53, 1.523):
        for a, b in [(-1, -.54), (-.54, .54), (.54, 1)]:
            low = 1.924 if x < 0 and a == -.54 else EAVE
            grid = [[(x, low, z), (x, EAVE+(1.035**2-z*z)**.5, z)]
                    for z in np.linspace(a, b, 13)]
            net.surface(grid if x < 0 else grid[::-1], NET, 'mesh')
    # Hold the rolled door above the opening with two loose ties.
    roof.path([(-1.561, 1.935-.066*cos(pi*z), z)
               for z in np.linspace(-.54, .54, 14)],
              .057, (102, 160, 125), 'mesh', 11)
    for s in (-1, 1):
        roof.path([(-1.5, 1.972, .371*s), (-1.61, 1.978, .371*s),
                   (-1.629, 1.86, .367*s), (-1.51, 1.846, .371*s),
                   (-1.575, 1.761, .397*s)], .009, HEM, 'canvas')


def build(yard):
    grill(yard)
    potting_table(yard)
    f = yard.frame(7.094, -29.046, -.049, 1.036)
    hoops(f)
    cover(f)
    interior(f)
    border(yard)
    log_edge(yard)
    weather(yard)


def interior(f):
    wood = (131, 105, 78)
    soil = (91, 62, 42)
    summer = f.at(layer='summer')
    # The low black trough on the north side and a rough pine rack
    # opposite it. Keep the entrance end free for watering cans.
    for s, x, length, height in [(-1, .024, 2.67, .164),
                                 (1, .235, 2.08, .227)]:
        z = s*.751
        color = wood if s == 1 else (69, 64, 54)
        q = f.at((x, 0, z))
        q.box((0, (height-.144)/2, 0), (length, height+.144, .368),
              soil, 'earth')
        for side in (-1, 1):
            q.box((0, (height-.119)/2, .198*side),
                  (length+.067, height+.183, .033), color, 'greywood', .006)
            q.box((side*(length+.034)/2, (height-.116)/2, 0),
                  (.032, height+.191, .371), color, 'greywood', .004)
            if s > 0:
                q.box((0, .824, .204*side), (length+.153, .119, .028),
                      PINE, 'pine', .004)
        for j in range(7):
            px = x+length*(j-3)/7.2
            vine(summer, px, height, z+sin(43*j)*.055,
                 f.rng.uniform(.27, .73) if s < 0 else
                 f.rng.uniform(.49, .85))
        if s < 0:
            continue
        for px in (-.835, .241, 1.312):
            for dz in (-.174, .174):
                # Stop the outer posts short of the curved cover.
                h = 1.63 if dz == -.174 else 1.32
                f.beam((px, -.152, z+dz), (px, h, z+dz),
                       .052, .063, PINE, 'pine', .004, up=X)
            f.box((px, .741, z), (.061, .044, .415),
                  (197, 153, 93), 'pine', .003)
            f.box((px, .221, z), (.053, .101, .464), PINE, 'pine', .004)
            for y in (.212, .807, .848, 1.554):
                f.rod((px, y, .566), (px, y, .524), .0075, IRON, 'iron')
        f.box((.238, 1.562, .544), (2.233, .122, .028), PINE, 'pine', .003)
        f.box((.238, 1.255, .945), (2.233, .088, .026), PINE, 'pine', .002)
        for j in range(6):
            px = -.618+j*.339
            f.rod((px, 1.536, .558), (px+.061, .235, .75), .0027,
                  (207, 189, 142), 'canvas', n=4, caps=False)
    for x, z, a, green in [(-1.309, .747, .56, (44, 80, 55)),
                            (-.967, .743, .04, (47, 72, 66)),
                            (-.89, .363, -1.087, (33, 127, 77))]:
        watering_can(f.at((x, f.ground(x, z), z), a), green)
    # Reused sacks, mulch, one short hose loop and a flat stepping stone.
    for i in range(2):
        x, z = 1.208, .236-i*.361
        p = f.at((x, f.ground(x, z)+.065, z), -.23+i*.4)
        p.oval((0, 0, 0), (.225, .123, .177), (209, 195, 106), 'canvas')
        p.rod((-.158, .058, 0), (-.238, .117, .046), .047,
              (188, 176, 88), 'canvas', end=.022)
    hose = []
    for t in np.linspace(.4, 2.4*pi, 27):
        x, z = -1.549+.241*cos(t), .25+.167*sin(t)
        hose.append((x, f.ground(x, z)+.017+t*.002, z))
    f.path(hose, .013, (141, 65, 41), 'rubber')
    f.rod(hose[-2], hose[-1], .026, (45, 93, 72), 'rubber')
    grid = []
    for x in np.linspace(-1.595, 1.486, 17):
        grid.append([(x, f.ground(x, z)+.014, z)
                     for z in np.linspace(.513, -.513, 7)])
    f.surface(grid, (121, 97, 63), 'earth')
    f.at((-1.348, f.ground(-1.348, -.235), -.235), -.19).box(
        (0, .012, 0), (.347, .05, .296), (175, 177, 154), 'stone', .012)
    for _ in range(91):
        x, z = f.rng.uniform(-1.58, 1.45), f.rng.uniform(-.48, .48)
        p = f.at((x, f.ground(x, z)+.021, z), f.rng.uniform(0, tau))
        p.quad((-.051, 0, 0), (0, .004, .011), (.036, .007, 0),
               (0, .003, -.012), f.rng.choice(BRICKS), 'grain')


def border(yard):
    f = yard.frame(8.67, -23.49, .095, layer='summer')
    for s in (-1, 1):
        thicket(f, (s*.751, .035), (.34, .72), 41, .361)
        thicket(f, (.032, s*.55), (.76, .27), 43, .292)
    thicket(f, (1.34, -.94), (.81, .62), 53, .673, .29, True)
    p = yard.frame(2.31, -26.69, .177, layer='summer')
    thicket(p, (-.55, .082), (.72, 1.65), 82, .543, .35)
    thicket(p, (.17, -1.17), (.953, .62), 54, .447, .22)
    thicket(p, (.532, .42), (.318, .573), 29, .367, .17)
    q = yard.frame(7.094, -29.046, -.049, layer='summer')
    thicket(q, (2.124, .417), (.336, 1.081), 85, .848)
    thicket(q, (-1.88, -1.48), (.754, .824), 72, .796, .27)
    # Maize and clover on the middle landing are seasonal markers.
    m = yard.frame(7.88, -26.075, -.224, layer='summer')
    for j in range(2):
        for i in range(7):
            maize(m, .238*(i-3)+f.rng.uniform(-.079, .079),
                  .197*(j-.5)+f.rng.uniform(-.04, .04),
                  f.rng.uniform(1.055, 1.574))
    thicket(m, (0, .341), (1.315, .336), 92, .269, .42)
    thicket(m, (-1.825, .318), (.614, .446), 70, .426, .24, True)
    thicket(m, (-2.903, .572), (.733, .982), 109, .41)


def log_edge(yard):
    f = yard.frame(5.36, -26.24)
    curve = [(-.566, -1.279, .101), (-.115, -1.048, .157),
             (.122, -.828, .22), (.106, -.596, .142),
             (.142, -.316, .107), (.043, .115, .106),
             (.081, .431, .115), (.039, .981, .084),
             (-.043, 1.316, .054)]
    points = [(x, f.ground(x, z)+h, z) for x, z, h in curve]
    deadwood(f, points,
             [.093, .179, .203, .164, .148, .154, .107, .083, .066],
             (132, 124, 112), hollow=True)
    p = np.array(points[2])
    deadwood(f, [p, p+(.14, .088, .027), p+(.168, .17, .157)],
             [.142, .15, .16], (111, 104, 96), hollow=True)
    deadwood(f, [points[-3], (-.16, -.063, .667), (-.27, -.114, .89)],
             [.062, .046, .032], (144, 128, 99))
    # A strip of reused brick and the plank holding the lower face.
    m = yard.frame(7.88, -26.075, -.224)
    for i in range(8):
        x = (i-3.5)*.24
        z = -.252+f.rng.uniform(-.02, .02)
        p = m.at((x, m.ground(x, z), z), f.rng.uniform(-.066, .066))
        p.box((0, -.024, 0), (.233, .181, .111), f.rng.choice(BRICKS),
              'brick', .009)
    m.box((.008, -.047, .243), (1.987, .224, .034),
          (207, 165, 111), 'greywood', .003)
    m.box((0, -.053, .012), (1.892, .192, .425), (96, 69, 53), 'earth')
    # Straightening the tool here would miss the lean of the old stake.
    f.rod((-.436, -.143, -.665), (-.311, 1.325, -.622),
          .021, (157, 125, 86), 'greywood', end=.014)
    for i in range(17):
        x, z = f.rng.uniform(-1.04, -.44), f.rng.uniform(-1.914, -1.678)
        p = f.at((x, f.ground(x, z)+f.rng.uniform(0, .058), z),
                 f.rng.uniform(0, tau))
        p.oval((0, 0, 0), (.115, .102, .096),
               f.rng.choice([(167, 162, 155), (187, 176, 157),
                             (157, 143, 125)]), 'stone', 6)


def weather(yard):
    rng = yard.rng
    for south, width, depth, rim in ((0, 2.023, .521, .325),
                                      (2.682, 1.697, .587, .279)):
        f = yard.frame(6.925-sin(.114)*south, -27.434+cos(.114)*south,
                       .114)
        z = depth/2+.011
        # A weather face on the downhill side, leaving the plan's soil
        # and the full planting footprint free for saved crops.
        for j in range(2):
            h = rim-.078-j*.156
            f.box((0, h, z), (width-.104, .151, .023),
                  (177-j*11, 144-j*10, 104-j*11), 'greywood', .004)
            for s in (-1, 1):
                for dh in (-.034, .034):
                    x = s*(width/2-.099)
                    f.rod((x, h+dh, z+.01), (x, h+dh, z+.018),
                          .008, WIRE, 'zinc', 6)
        for s in (-1, 1):
            x = s*(width/2-.03)
            f.box((x, rim*.48, z), (.056, rim+.003, .026),
                  IRON, 'rust', .004)
        t = f.at(layer='summer')
        for s in (-1, 1):
            thicket(t, (s*(width/2+.235), z), (.197, .305), 19, .261)
    # Tall seed heads continue beyond the pad, with a shorter track
    # crossing in front of it. They thin out on the approach from below.
    v = yard.frame(7.05, -24.24, layer='summer')
    thicket(v, (2.481, 1.245), (.915, 1.063), 92, .439, .26)
    thicket(v, (1.674, 1.51), (1.053, .611), 62, .315, .17, True)
    thicket(v, (-1.566, 1.225), (1.258, .613), 77, .225, .29, True)
    thicket(v, (-3.82, -4.911), (1.517, .637), 93, .638, .41)
    thicket(v, (-5.172, -3.584), (.758, .457), 99, .792, .37)
    thicket(v, (-4.084, -2.662), (.645, .81), 48, .423)
    thicket(v, (-2.61, -.883), (.662, 1.915), 78, .421)
    thicket(v, (1.716, -2.527), (.441, 1.635), 79, .462, .26)
    for _ in range(34):
        x, z = rng.uniform(-5.4, 3.2), rng.uniform(-2.8, 1.8)
        if abs(x) > 2.1 or z > .54:
            if abs(x+4.14+.68*z) < .68:
                continue
            thicket(v, (x, z), (.45, .34), 9, rng.uniform(.14, .39), .17)
