"""An old stack of precast pieces reused as a workshop and lookout.

Positions are relative to the red house. The long capstones, the drop at
both ends of the front piece and the battered ends at the slide come from
the measured sections. Furniture and plant cover follow later visits.
"""
from math import cos, pi, sin, tau

import numpy as np

from .concrete import casting, slab, COAL, GREY, PALE, RUST
from .foliage import leaf, radial, thicket, vine
from .geometry import X, Y, Z
from .objects import deadwood

CRIMSON = (134, 44, 58)
BOARD = (145, 130, 110)
DARK = (81, 69, 58)
WIRE = (169, 166, 157)
IRON = (88, 83, 75)
TYRE = (53, 53, 56)


def ledges(f):
    # Three exposed hollows look out just below the cantilever. The
    # cover slab over them projects beyond the foot of the little ladder.
    spine = f.at((-1.101, 0, -1.148), 1.528)
    slab(spine, -.183, .007, 2.735, 1.113, -.28, .214, COAL, -.019,
         rise=-.07)
    slab(spine, -.165, -.015, 2.879, 1.012, .194, .506, GREY, .014,
         cores=4, rise=-.055)
    slab(spine, -.057, .093, 3.04, .885, .483, .734, PALE, -.009,
         cores=4, rise=-.045)
    casting(spine, 1.173,
            [(-1.659, 1.051, 1.291), (-.842, .733, 1.255),
             (.959, .679, 1.192), (1.641, .927, 1.171)], GREY)
    spine.obstacle((-.073, 0), 3.089, 1.101, 1.235, -.03)
    # Roughly rectangular plywood sits over the concrete at the slide lip.
    f.box((-.993, 1.278, -1.426), (1.029, .028, 1.434),
          (124, 92, 82), 'greywood', .006)

    # Sloping cap at the workbench, formerly under the tank. The underside
    # is also chamfered and the black drum fits under the right overhang.
    front = f.at((-3.823, 0, -.152), -.096)
    slab(front, -.129, .052, 1.842, .987, -.182, .324, GREY, -.037,
         rise=.069)
    casting(front, 1.19,
            [(-1.666, .311, .461), (-.805, .297, .827),
             (.887, .374, .895), (1.644, .441, .606)], (154, 145, 126),
            red=-1, bevel=.036)
    front.obstacle((0, 0), 3.308, 1.195, .863, .261)

    # Two tall blocks with a darker ledge project above the low one.
    rear = f.at((-3.817, 0, -1.981), -.051)
    slab(rear, .02, .022, 3.151, 1.072, -.346, .343, COAL, .039)
    slab(rear, -.059, -.031, 3.174, 1.14, .344, .826, GREY, .017)
    slab(rear, .011, .016, 3.257, 1.158, .818, 1.352, PALE, -.03)
    casting(rear, 1.184,
            [(-1.662, 1.36, 1.873), (.837, 1.344, 1.894),
             (1.644, 1.36, 1.57)], (132, 125, 117), red=-1, bevel=.036)
    rear.obstacle((0, .002), 3.271, 1.186, 1.881, -.071)
    for x, z in ((1.461, -.577), (1.283, -.596), (-.468, -.597)):
        rear.rod((x, .847, z), (x+.069, 1.346, z),
                 .011, RUST, 'rust', n=7)

    # Northern run. Its rough hole-punched courses overhang one another.
    # The upper narrow strip on the old scan was replaced with a flatter
    # run of walkway in the more recent aerial views.
    back = f.at((-2.265, 0, -3.755), -.019)
    slab(back, .057, -.115, 5.85, 1.476, -.355, .456, GREY, .041)
    slab(back, -.032, -.036, 5.895, 1.426, .429, .769, PALE, -.005,
         rise=.071, cores=5)
    for x, height in ((-2.013, .79), (.002, .827), (2.144, .845)):
        back.box((x, height+.037, .033), (.211, .093, 1.087),
                 DARK, 'greywood', .014)
    slab(back, -.033, .027, 5.823, 1.274, .855, 1.152, PALE, -.026,
         rise=.101, bevel=.032)
    back.obstacle((0, 0), 5.828, 1.411, 1.224, -.15)
    # A jammed piece leans into the cores by the ivy.
    a = -.36
    stone = back.at((2.979, 0, .316),
                    axes=[(cos(a), sin(a), 0), (-sin(a), cos(a), 0), Z])
    stone.box((-.111, .568, 0), (.201, .817, .312),
              GREY, 'stone', .044)
    return rear, back


def ladder(f):
    # The older bare ladder is in the same position in the recent
    # footage, now with white uprights, yellow noses and a thin top lip.
    p = f.at((-1.309, 0, .461), -.014)
    foot = p.ground(0, .794)
    summit = 1.199
    for s in (-1, 1):
        x = s*.244
        p.beam((x, p.ground(x, .802)-.067, .817),
               (x, summit+.039, -.058), .088, .048,
               (201, 191, 170), 'paint', .005)
        p.beam((x, summit-.054, -.039), (x, summit-.054, -.272),
               .038, .034, IRON, 'iron', .004)
    for i in range(1, 6):
        u = i/5
        h = foot+(summit-foot)*u
        z = .788-.809*u
        p.box((0, h-.019, z), (.486, .04, .122), BOARD, 'pine', .004)
        p.box((0, h-.015, z+.062), (.471, .033, .003),
              (215, 173, 55) if i % 2 else (170, 147, 84), 'paint')
        for s in (-1, 1):
            p.rod((s*.26, h-.017, z+.019), (s*.274, h-.017, z+.019),
                  .008, IRON, n=6)
    p.obstacle((0, .396), .518, .788, summit, foot-.031)


def seat(f):
    """The pair of low red folding seats face one another over the gap."""
    def board(a, b, h=.052, d=.031):
        f.beam(a, b, h, d, CRIMSON, 'paint', .006)

    for s in (-1, 1):
        x = .302*s
        # Both sets of feet incline, the rear pair is almost hidden.
        board((x, -.008, .387), (x, .497, .208))
        board((x, -.006, -.267), (x, .483, -.202))
        board((x, .25, .237), (x, .193, -.263))
        board((x, .483, .285), (x, .505, -.248), .024, .077)
        board((x, .155, -.139), (x, .58, -.282), .04, .034)
        board((x, .112, -.225), (x, .345, .255), .031, .019)
        for z, h in ((.296, .254), (.247, .391), (-.206, .376),
                     (-.232, .203)):
            f.rod((x, h, z), (x+s*.022, h, z), .008, IRON, 'iron')
    for count, back in ((6, True), (7, False)):
        for j in range(count):
            if back:
                h, z, s = .239+j*.062, -.144-.021*j, .021
                direction = [0, .949, -.318]
            else:
                h, z, s = .207+j*.009, -.115+.056*j, .018
                direction = [0, .989, -.149]
            color = np.array(CRIMSON)*f.rng.uniform(.76, 1.069)
            f.beam((-.302, h, z), (.302, h, z),
                   .044 if back else s, s if back else .049,
                   color, 'paint', .004, up=direction)
            for x in (-.277, .277):
                v = np.array([0, .316, .949]) if back else Y
                a = np.array([x, h, z])
                f.rod(a, a+v*.013, .0045, DARK, n=5)
    f.obstacle((0, 0), .687, .641, .57, .186)


def tyre(f, radius=.294, height=.182):
    # Worn tread belts and two recessed sidewall rings.
    contour = [(0, .621), (.048, .894), (.104, .974), (.166, 1),
               (.844, 1), (.931, .95), (1, .842), (.967, .684),
               (.921, .622), (.751, .62), (.138, .62), (0, .621)]
    f.lathe([(h*height, r*radius) for h, r in contour], TYRE, 'rubber', 30)
    for h in (.298, .489, .698):
        f.lathe([(h*height, radius*1.004),
                 (h*height+.006, radius*1.004)], (28, 27, 29), n=30)
    for i in range(34):
        p = f.at(angle=i*tau/34)
        for k in (.194, .666):
            p.beam((radius, height*k, -.012),
                   (radius, height*(k+.174), .009),
                   .007, .005, (38, 38, 39), 'rubber')
    f.lathe([(height*.989, .753*radius), (height*1.004, .779*radius),
             (height*.998, .796*radius)], (69, 65, 66), 'rubber', n=30)


def garden_box(f):
    # Black paired pallet collars. Hinges wrap around both faces and
    # stand a little above the weathered planks.
    for i in range(2):
        h = i*.191
        for sign in (-1, 1):
            c = (69, 64, 58) if i else (58, 52, 48)
            f.box((0, h+.096, .182*sign), (1.088, .186, .024), c,
                  'greywood', .004)
            f.box((.558*sign, h+.096, 0), (.027, .187, .387),
                  (59, 57, 55), 'greywood', .004)
            for s in (-1, 1):
                p = f.at((.575*sign, h, .196*s))
                p.box((-.06*sign, .084, 0), (.121, .163, .006),
                      WIRE, 'zinc', .002)
                p.box((0, .093, -.036*s), (.006, .176, .077),
                      WIRE, 'zinc', .002)
                p.rod((0, .001, 0), (0, .219, 0), .012, WIRE, 'zinc')
                for k in (.034, .09, .142):
                    p.rod((-.041*sign, k, 0), (-.041*sign, k, .009*s),
                          .006, (199, 193, 184), 'zinc', n=6)
    f.box((0, .342, 0), (1.096, .041, .346), (84, 66, 49), 'earth')
    # A red overspray swatch survives on the inward face.
    for i in range(17):
        x = -.272+i*.031
        h = .231+.074*sin(x*10.4)
        f.box((x, h, .1945), (.035, f.rng.uniform(.04, .096), .001),
              (114, 55, 53), 'rust')
    q = f.at(layer='summer')
    rng = q.rng
    for _ in range(60):
        start = np.array([rng.uniform(-.524, .523), .358,
                          rng.uniform(-.153, .152)])
        shoot = rng.uniform(.129, .382)
        a = rng.uniform(0, tau)
        top = start+Y*shoot+.076*radial(a)
        c = rng.choice([(122, 144, 43), (108, 136, 35), (156, 162, 46)])
        q.rod(start, top, .0031, c, n=4, caps=False)
        for i in range(5):
            p = start+(top-start)*(.067+i*.156)
            leaf(q, p, a+i*2.39, .061, .016, .043, .027, c)
        if rng.random() < .48:
            for j in range(5):
                p = top+radial(a+j*tau/5)*.021
                q.oval(p, (.011, .015, .012), (249, 203, 47), 'leaf', 5)
    f.obstacle((0, 0), 1.142, .389, .38)


def rim(a, b, r, steps=4):
    # Counterclockwise in plan, rounded over a different steel radius at
    # the tight bends of the cage and at the moulded corners within.
    pts = []
    for i in range(4):
        x = (1 if i in (0, 3) else -1)*(a-r)
        z = (1 if i in (0, 1) else -1)*(b-r)
        for t in np.linspace(i*pi*.5, (i+1)*pi*.5, steps+1):
            pts.append([x+r*cos(t), 0, z+r*sin(t)])
    return np.array(pts+[pts[0]])


def ibc(f):
    """Blow-moulded black tank on a notched pallet, inside a zinc cage."""
    black, base = (45, 45, 48), (35, 38, 41)
    frame, shining = (146, 151, 155), (185, 190, 197)
    for x in (-.439, 0, .439):
        f.box((x, .011, 0), (.145, .025, 1.191), base, 'rubber', .008)
        for z in (-.518, .035, .519):
            f.box((x, .072, z), (.146, .126, .151), base, 'rubber', .013)
    f.box((0, .117, 0), (1.022, .059, 1.20), base, 'rubber', .018)
    grid = []
    for h, a, b, r in [(.134, .432, .523, .061),
                       (.172, .465, .551, .067),
                       (.224, .474, .565, .086),
                       (.934, .478, .568, .081),
                       (1.011, .472, .554, .083),
                       (1.067, .409, .498, .086)]:
        grid.append(rim(a, b, r, 6)+Y*h)
    f.surface(grid, black, 'rubber', smooth=True)
    # Close the shoulders around the open threaded filler.
    top = grid[-1]
    core = top-Y*1.067
    inside = core*.109/np.linalg.norm(core, axis=1, keepdims=True)
    mouth = inside+Y*1.082
    f.surface([top, mouth], (57, 55, 53), 'rubber')
    f.surface([mouth, inside+Y*.788], (26, 25, 30))
    f.lathe([(.795, .113), (.795, 0)], (26, 29, 34), n=22)
    f.lathe([(1.073, .126), (1.126, .126), (1.132, .119),
             (1.132, .109), (1.08, .109)], (60, 61, 71), 'rubber', 24)
    for y in (1.097, 1.111, 1.123):
        f.lathe([(y-.004, .125), (y, .13), (y+.004, .125)],
                (83, 87, 94), 'rubber', n=24)
    for s in (-1, 1):
        for x in (-.386, -.193, 0, .193, .386):
            f.rod((x, .101, s*.592), (x, 1.144, s*.592),
                  .009, shining, 'zinc', n=7)
        for z in (-.484, -.242, 0, .242, .484):
            f.rod((s*.508, .096, z), (s*.508, 1.143, z),
                  .009, shining, 'zinc', n=7)
        f.rod((s*.489, .096, -.559), (s*.489, 1.145, -.559),
              .009, frame, 'zinc')
        f.rod((s*.489, .096, .559), (s*.489, 1.145, .559),
              .009, frame, 'zinc')
        f.beam((-.475, 1.112, s*.291), (.475, 1.112, s*.291),
               .016, .041, frame, 'zinc', .005)
        f.box((0, 1.113, .291*s), (.016, .024, .053),
              base, 'rubber', .004)
        f.rod((-.274, 1.073, s*.244), (.284, 1.071, s*.244),
              .016, black, 'rubber')
    for h in (.107, .345, .576, .786, 1.006, 1.148):
        f.path(rim(.514, .599, .066)+Y*h,
               .013 if h > 1.1 else .009, frame, 'zinc', n=7)
    for x, y, w, h in [(-.185, .563, .22, .118), (.243, .895, .143, .052)]:
        f.box((x, y, .568), (w, h, .005), (184, 187, 176), 'grain')
        for i in range(5):
            f.box((x, y+h*(i-2)*.134, .571),
                  (w*(.56+.13*(i % 3)), .006, .002),
                  (55, 76, 80) if h < .09 else (104, 97, 88))
    for z, r, h, c in [(.566, .065, .053, base), (.617, .046, .069, WIRE),
                       (.679, .043, .024, (231, 219, 205))]:
        f.rod((0, .22, z), (0, .22, z+h), r, c, 'rubber', 14)
    f.box((.036, .281, .64), (.121, .024, .031), (67, 140, 115),
          'paint', .008)
    f.obstacle((0, 0), 1.031, 1.214, 1.147)


def workshop(yard, f):
    # The table has its own ground datum. Its right front corner carries
    # the shared tap and regulator. Keep the two pipe runs visible below.
    p = yard.frame(-7.186, -16.706)
    rough = (126, 112, 93)
    for s in (-1, 1):
        for x in (-.88, -.077, .912):
            z = .458*s
            p.beam((x, p.ground(x, z)-.062, z),
                   (x+.023*s, .774, z-.026), .089, .116, rough,
                   'greywood', .006, up=X)
            p.box((x, .727, -.154), (.099, .159, 1.418), BOARD,
                  'greywood', .005)
            p.rod((x, .74, .543), (x, .74, .592), .022, IRON, 'rust', n=6)
            p.rod((x, .74, .526), (x, .74, .574), .033, WIRE, 'zinc', n=9)
        p.box((-.016, .738, .531*s), (2.071, .154, .062), rough,
              'greywood', .005)
        p.box((-.011, .312, .473*s), (1.922, .109, .057), rough,
              'greywood', .006)
    p.beam((-.966, .181, .476), (-.486, .692, .468),
           .061, .041, rough, 'greywood')
    p.beam((.94, .141, -.391), (.504, .746, -.416),
           .074, .049, rough, 'greywood')
    for j in range(10):
        p.box((p.rng.uniform(-.02, .014), .837, -.863+j*.151),
              (p.rng.uniform(2.032, 2.101), .054, .147),
              p.rng.choice([(150, 124, 92), rough, (154, 143, 126)]),
              'greywood', .004)
    for j in range(4):
        p.box((-.029, .377, -.248+j*.142),
              (1.923, .039, .135), rough, 'greywood')
    p.box((.685, .751, .568), (.618, .123, .011),
          (124, 67, 63), 'paint', .004)
    for i in range(3):
        q = p.at((.22+i*.099, .711, .559))
        q.rod((0, 0, .013), (0, 0, .113), .017, IRON, 'iron', n=7)
        q.box((0, .054, .053), (.044, .017, .102), WIRE, 'zinc')
    p.obstacle((0, -.18), 2.085, 1.47, .865, .288)

    # The little blue pot and bag below are visible from the kitchen.
    mug = p.at((.479, .866, .285), .411)
    mug.lathe([(0, .059), (.123, .079), (.13, .086), (.143, .086),
               (.146, .073), (.039, .066), (.037, 0)], (47, 105, 154),
              'rubber', n=16)
    mug.rod((0, .124, 0), (.04, .253, .061), .006, BOARD, 'pine')
    rag = p.at((-.298, .492, .364), .328)
    grid = []
    for t in np.linspace(-1, 1, 17):
        ring = []
        for a in np.linspace(0, tau, 26):
            r = (.52+.48*cos(t*1.89))*(1+.11*sin(5*a+2*t)+.06*sin(9*a))
            ring.append((r*.268*cos(a), .133*t+.037*sin(3*a),
                         r*.238*sin(a)+.11*t*t))
        grid.append(ring)
    rag.surface(grid, (169, 166, 157), 'canvas', smooth=True)
    for i in range(3):
        p.box((.313, .417+.051*i, .134), (.575+i*.037, .049, .231),
              BOARD, 'pine', .004)
    # The rack and tank are independent. The tank's footprint is legible
    # on the scan, including the fill opening on the exposed upper face.
    ibc(f.at((-4.102, .903, -.144), -.116))
    for j in (-1, 1):
        f.at((-4.102, 0, -.144), -.116).box(
            (.367*j, .864, 0), (.127, .083, 1.21),
            (85, 77, 68), 'greywood', .004)
    # Vertical drum tucked under the eastern end of the sloping casting.
    x, z = -2.656, .094
    barrel = f.at((x, f.ground(x, z)-.003, z), .254)
    barrel.lathe([(0, .155), (.015, .18), (.454, .19), (.473, .179),
                  (.476, .164), (.036, .153), (.035, 0)],
                 (46, 48, 47), 'rubber', 26)
    for y in (.057, .109, .321, .411):
        barrel.lathe([(y-.012, .18), (y-.006, .195), (y+.009, .196),
                      (y+.014, .181)], (57, 59, 57), 'rubber', n=24)
    for j in range(9):
        x1 = barrel.rng.uniform(-.107, .114)
        barrel.rod((x1, .309, -.038), (x1*.3, .454+.012*j, .092),
                   .011, (117, 87, 67), 'greywood', n=6)


def palmate(f, start, a, scale, color):
    # Five radiating, drooping leaflets on a common petiole.
    for j in range(-2, 3):
        b = a+j*.58
        length = scale*(1-abs(j)*.141)
        leaf(f, start, b, length, length*.218, scale*.187,
             scale*(.83-.144*abs(j)), color*(1+.056*j))


def creeper(f, nodes, thickness, reach, color=(63, 101, 48), density=1.):
    rng = f.rng
    nodes = np.array(nodes)
    lengths = np.linalg.norm(np.diff(nodes, axis=0), axis=1)
    f.path(nodes, np.linspace(thickness, .003, len(nodes)),
           (86, 93, 43), 'leaf', 5)
    for i, length in enumerate(lengths):
        count = max(1, int(length*14*density))
        for j in range(count):
            frac = (j+rng.uniform(.09, .87))/count
            root = nodes[i]+frac*(nodes[i+1]-nodes[i])
            angle = rng.uniform(0, tau)
            p = root+radial(angle)*rng.uniform(.079, .163)*reach/.179
            p += Y*rng.uniform(-.037, .061)
            f.rod(root, p, .0038, (103, 116, 56), 'leaf', 4, caps=False)
            tint = np.array(color)*rng.uniform(.818, 1.269)
            palmate(f, p, angle, reach*rng.uniform(.69, 1.066), tint)


def ivy(f, yard):
    p = f.at(layer='summer')
    rng = p.rng
    # A Virginia creeper runs down the trunk, onto the tyre, then drops
    # into the gap below the planter. Different large and young sprays.
    for j in range(11):
        a = j*tau/11
        x, z = -1.667+cos(a)*.178, -.775+sin(a)*.286
        nodes = [(x, f.ground(x, z), z), (x+.034, .631, z),
                 (x-.028, 1.255, z-.065), (x-.073, 1.923, z),
                 (x-.019, 2.547, z+.123), (x-.178, 3.281, z+.006),
                 (x-.269, 3.917, z+.209)]
        creeper(p, nodes, .022, .177, (60, 94, 47), .89)
    for j in range(4):
        x = -.716-.254*j
        creeper(p, [(x, .152, -2.879), (x-.169, .761, -2.813),
                    (x+.03, 1.185, -2.77), (x-.191, 1.351, -2.416)],
                .011, .16)
    for i in range(9):
        x = -2.016-.337*i
        creeper(p, [(x, .151, -2.646), (x+.12, .793, -2.688),
                    (x-.088, 1.459, -2.642), (x+.083, 1.785, -2.577)],
                .013, .174, (73, 118, 45))
    for i in range(3):
        creeper(p, [(-3.33, .316, .427), (-3.283+i*.237, .61, .489),
                    (-2.915, .762, .398), (-2.317, .603, .494),
                    (-2.114, .26, .507)], .009, .127)
    g = yard.frame(-7.186, -16.706, layer='summer')
    for i in range(3):
        creeper(g, [(-.724, .066, .635), (-.629+i*.171, .308, .643),
                    (-.646+i*.168, .789, .638), (-.717+i*.179, .88, .37)],
                .011, .141)
    for x, z, w, d, h, count in [
            (-2.394, -.881, .747, .359, .89, 46),
            (-2.443, -2.834, 1.989, .314, 1.28, 62),
            (.508, -2.434, .911, .433, .63, 66),
            (1.296, -3.612, .571, 1.264, .667, 72),
            (-1.213, -4.895, 2.246, .626, .846, 97),
            (-1.34, .411, .712, .308, .411, 31),
            (-2.19, 1.551, .431, .713, .447, 32),
            (-4.976, 1.776, .291, .509, .446, 29)]:
        thicket(p, (x, z), (w, d), count, h, .34)
    for i in range(14):
        x, z = rng.uniform(-5.389, -2.797), rng.uniform(-4.901, -4.566)
        vine(p, x, f.ground(x, z), z, rng.uniform(.791, 1.27))


def build(yard):
    f = yard.frame(-3.246, -18.022, .067, .633)
    rear, back = ledges(f)
    ladder(f)
    seat(rear.at((-.469, 1.89, -.052), -1.34))
    seat(back.at((1.956, 1.234, .077), 1.687))
    tyre(f.at((-1.393, 1.253, -1.055)))
    tyre(rear.at((-1.243, 1.878, .08)), .272, .156)
    tyre(f.at((.71, f.ground(.71, -4.435)-.017, -4.435)), .331, .214)
    garden_box(f.at((-1.043, 1.288, -2.456), -.054))
    workshop(yard, f)
    ivy(f, yard)
    scars(f, back)
    crown(f)


def scars(f, back):
    # A couple of small dark anchor holes above the lower, bored course.
    for z in (-.439, .412):
        x = 2.894
        p = back.at((x, 1.041, z-.051))
        p.rod((-.054, 0, 0), (.02, 0, 0), .032,
              (62, 59, 52), 'stone', n=8, end=.026)
        p.rod((0, 0, 0), (.022, 0, 0), .02, (30, 30, 31), 'iron')
    for j in range(27):
        z = back.rng.uniform(-.592, .501)
        y = 1.195+back.rng.uniform(-.034, .016)
        if j < 11:
            y -= .217
        p = back.at((2.865+z*.015, y, z), back.rng.uniform(-.26, .26))
        radius = back.rng.uniform(.018, .046)
        p.oval((0, 0, 0), (radius, radius*.77, radius*1.14),
               back.rng.choice([(116, 105, 88), (172, 164, 148), GREY]),
               'stone', n=5)
    # Sprigs and exposed wire run over the first rough length.
    for i in range(4):
        z = -1.087+.041*i
        f.rod((-1.623, 1.291, z), (-1.437+.08*i, 1.31, z+.029),
              .0071, RUST, 'rust', n=7)
    for i in range(32):
        x = f.rng.uniform(-3.59, -.611)
        z = f.rng.uniform(-3.069, -2.803) if i < 16 else f.rng.uniform(
            -.071, .426)
        h = f.ground(x, z)
        p = f.at((x, h+.018, z), f.rng.uniform(-pi, pi))
        p.oval((0, 0, 0), (.027, .031, f.rng.uniform(.03, .112)),
               f.rng.choice([COAL, PALE, (146, 98, 70)]), 'stone', 5)


def crown(f):
    g = f.at(layer='summer')
    rng = g.rng
    # The upper crown fans out above the tank. The slim trunk emerges
    # again from the tyre at the top of the landing.
    for i in range(8):
        u = rng.uniform(-.086, .086)
        x = -1.529+u
        z = -1.021+u
        b = radial(2.36*i)
        start = np.array([x, 1.306, z])
        a = start+Y*.64+.163*b
        m = a+Y*.749+.208*b-X*.219
        top = m+Y*.994+.297*b-X*.186
        end = top+Y*.628+.434*b
        deadwood(f, [start, a, m, top, end],
                 [.027, .022, .021, .014, .009], (92, 83, 60), n=6)
        for q in range(4):
            t = q*.249
            off = radial(i+1.559*q)
            begin = a+(end-a)*t
            stem = begin+.213*off+Y*.241
            tip = stem+Y*rng.uniform(.139, .777)+off*rng.uniform(.163, .61)
            creeper(g, [begin, stem, tip], .012, .194, (71, 111, 63), 1.34)
    for j in range(14):
        along = -.93-j*.298
        xx = -1.722-.176*cos(j)
        creeper(g, [(xx, .631, along), (xx-.073, 1.336, along),
                    (xx-.137, 1.393, along+.164)], .011, .139)
    for i in range(7):
        x = -3.711-.174*i
        z = -2.595
        creeper(g, [(x, .33, z), (x+.207, 1.31, z-.043),
                    (x+.027, 1.923, z+.027), (x-.087, 1.921, z+.156)],
                .019, .193)
    # Late-summer bramble creeping past the lower seat.
    for j in range(6):
        x, z = -1.69-j*.487, -4.441
        creeper(g, [(x, .538, z-.331), (x+.269, 1.09, z-.118),
                    (x+.064, 1.294, z+.093), (x-.066, 1.249, z+.327)],
                .013, .164, density=.96)
