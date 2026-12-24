"""Dārzs' silver estate. Metres from the axle midpoint; +X is driver's
left and +Z forward. Like caddy.py, heights are from the road.

blender -b --factory-startup -P tools/figure/estate.py
blender -b models/estate.blend -P tools/figure/export_model.py -- estate_model
"""

import os
import sys
from math import cos, pi, sin, sqrt

import bpy

sys.path.insert(0, os.path.dirname(__file__))
from bodywork import (M, Shell, arch_samples, bezel, clamp, decal, end_samples,
                      lathe, lettering, make_material, plate, samples,
                      smoothstep)
from shapes import (FORWARD, RIGHT, UP, V, assembly, blob, loft, part, slab,
                    torus, tube)

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), '..', '..'))
R = .345
AXLE = 1.46
TRACK = .8
SEAT = .395
NOSE, TAIL = 2.34, -2.445
COWL, HATCH = 1.135, -2.275
ARCH = .385


def P(x, h, z):
    return V((x, h - R, z))


def materials():
    def paint(name, colour, **finish):
        M[name] = make_material(name, colour, **finish)

    paint('silver', (.709, .729, .761), metallic=.47, roughness=.32, coat=1)
    paint('bright', (.87, .88, .90), metallic=.85, roughness=.18, coat=.6)
    paint('alloy', (.79, .80, .81), metallic=.65, roughness=.28, coat=.5)
    paint('brake', (.32, .31, .30), metallic=.7, roughness=.5)
    paint('gap', (.26, .275, .30))
    paint('ink', (.042, .043, .048), roughness=.25, coat=.45)
    paint('tyre', (.084, .081, .08), roughness=.88)
    paint('under', (.055, .055, .058))
    paint('glass', (.13, .185, .22), tint=(.78, .87, .88),
          transmission=1, roughness=.035)
    paint('privacy', (.062, .092, .125), tint=(.25, .34, .41),
          transmission=.64, roughness=.055, coat=.42)
    paint('garnet', (.51, .035, .05), roughness=.21, coat=1)
    paint('red', (.95, .06, .045), emission=.65, unlit=True, coat=1)
    paint('white', (.96, .98, 1), emission=.9, unlit=True)
    paint('plate', (.93, .94, .94))
    paint('blue', (.06, .26, .53))
    paint('dash', (.14, .145, .16), roughness=.66)
    paint('hide', (.22, .215, .21), roughness=.65, sheen=.25)
    paint('insert', (.36, .345, .32), sheen=.45)
    paint('wood', (.36, .21, .115), roughness=.35, coat=.6)
    paint('display', (.23, .68, .84), emission=.65, unlit=True)
    M['hide']['moppe_surface'] = 'leather'
    M['insert']['moppe_surface'] = 'twill'


def grid(shell, rows, mat, normal):
    start = shell.mark()
    shell.grid(rows, mat)
    shell.orient(start, lambda c: normal)


def pad(body, name, centre, half, mat, bevel, axes=(RIGHT, UP, FORWARD)):
    part(body, name, slab(centre, half, axes), M[mat], bevel=bevel)


def line(body, path, mat, radius, ref=None):
    part(body, mat, tube(path, radius, ref), M[mat], levels=0)


def belt(z):
    return (.978 - .041 * z - .155 * max(0, (z - COWL) / (NOSE - COWL))**2
            - .046 * smoothstep(2.05, 2.445, -z))


def width(z):
    # The rounded corners in plan roll continuously into the two fascias.
    d = max(0, z - NOSE + .32, TAIL + .32 - z)
    return .927 - .32 + sqrt(max(0, .32**2 - d*d))


def bottom(z):
    d = abs(abs(z) - AXLE)
    if d <= ARCH:
        return R + sqrt(ARCH**2 - d*d)
    return .177 + .066 * smoothstep(1.92, 2.44, abs(z))


def profile(z):
    b = belt(z)
    return [(.177, -.088), (.192, -.036), (.23, -.019), (.253, -.018),
            (.28, -.037), (.33, -.045), (.375, -.038), (.5, -.016),
            (b-.19, -.003), (b-.134, .002), (b-.122, .004),
            (b-.109, -.003), (b-.057, -.026), (b-.018, -.061), (b, -.084)]


def section(z, h):
    p = profile(z)
    for (a, x), (b, y) in zip(p, p[1:]):
        if h <= b:
            return x + (y-x) * clamp((h-a)/(b-a))
    return p[-1][1]


def skin(s, z, h, lift=0):
    radius = sqrt((abs(z)-AXLE)**2 + max(h-R, 0)**2)
    flare = 1 - smoothstep(ARCH+.024, ARCH+.112, radius)
    x = width(z) + section(z, h) * (1-flare) + .018 * flare
    return P(s * (x + lift), h, z)


def flanks(shell, body, s):
    zs = samples(TAIL, NOSE, .044, end_samples(TAIL, .32, -1) +
                 end_samples(NOSE, .32, 1) + [COWL, HATCH] +
                 [z for a in (-AXLE, AXLE) for z in
                  arch_samples((a, R, ARCH), ARCH+.024, ARCH+.112)])
    rows = []
    for z in zs:
        low = bottom(z)
        heights = [low, low+.014, low+.033, low+.069, low+.11]
        heights += [max(low, h) for h, _ in profile(z)]
        rows.append([skin(s, z, h) for h in sorted(heights)])
    grid(shell, rows, 'silver', RIGHT*s)
    # Turn the flanges under the arches into the dark liners and floor.
    lip = [row[0] for row in rows]
    fold = [p - RIGHT*s*.022 for p in lip]
    grid(shell, [lip, fold], 'silver', -UP)
    grid(shell, [fold, [P(0, p.y+R, p.z) for p in lip]], 'under', -UP)
    for a in (-AXLE, AXLE):
        rim = [skin(s, a + ARCH*cos(t), R + ARCH*sin(t), .001)
               for t in (i*pi/48 for i in range(49))]
        line(body, rim, 'silver', .007, RIGHT)
        pad(body, 'wheelhouse', P(s*.53, .444, a), (.05, .27, .38),
            'under', .04)
    for z, slope, low in [(1.0, .028, .24), (-.195, .046, .24),
                          (-1.16, -.11, .644)]:
        seam = [skin(s, z+slope*(belt(z)-h), h, .002)
                for h in samples(low, belt(z), .021)]
        if z < -1:
            seam = [skin(s, -.997, .24, .002),
                    skin(s, -1.01, .373, .002),
                    skin(s, -1.053, .486, .002),
                    skin(s, -1.13, .59, .002)] + seam
        line(body, seam, 'gap', .0036)
    for z in (.002, -.988):
        h = belt(z)-.177
        p = skin(s, z, h)
        part(body, 'finger pocket', blob(p, (.009, .028, .104)), M['gap'])
        pad(body, 'pull', p+RIGHT*s*.021+UP*.009, (.022, .018, .106),
            'silver', .012)
    line(body, [skin(s, z, belt(z)-.141, .005)
                for z in samples(.79, 1.24, .03)], 'bright', .009)
    line(body, [skin(s, z, .229, .004) for z in samples(-.97, .97, .08)],
         'bright', .008)
    line(body, [P(s*.822, .985, .822), P(s*.98, 1.026, .813)], 'ink', .031)
    pad(body, 'mirror', P(s*1.00, 1.061, .805), (.112, .062, .079),
        'silver', .049)
    pad(body, 'mirror shoe', P(s, 1.022, .802), (.111, .029, .073),
        'ink', .021)
    pad(body, 'mirror glass', P(s, 1.059, .735), (.097, .049, .008),
        'bright', .007)
    line(body, [P(s*x, 1.04, z) for x, z in [(.97, .73), (1.07, .74),
                                             (1.108, .792)]], 'white', .005)


def edge(end, t):
    if end > 0:
        return COWL - .674*t - .118*t*t - .116*t**7
    return HATCH + .298*t + .15*t*t


def cabin(z, t, s):
    crown = 1.424 - .019*(z+.65)**2
    h = belt(z)*(1-t) + crown*t
    x = width(z)-.084 - .091*t - .054*t*t
    return P(s*x, h, z)


def windows(shell, glass, body, s):
    # The pillars narrow toward the cant rail. The quarterlight tapers
    # faster than the hatch, leaving a substantial painted D-post.
    def strips(t):
        a = edge(-1, t)
        d = a+.228+.186*t**6+.078*(1-t)**12
        c = -1.136+.17*t
        b = -.177+.075*t
        f = edge(1, t)
        return [a, d, d+.028, c-.029, c+.029, b-.073, b+.073,
                f-.118-.083*t**6, f-.08, f]

    ts = samples(0, 1, .08, [.025, .065, .886, .925, .954])
    for i, mat in enumerate(['silver', 'ink', 'privacy', 'ink', 'privacy',
                             'ink', 'glass', 'ink', 'silver']):
        for lo, hi, finish in [(0, .025, 'bright'), (.025, .065, 'ink'),
                               (.065, .886, mat), (.886, .925, 'ink'),
                               (.925, .954, 'bright'), (.954, 1, 'silver')]:
            if i in (0, 8):
                finish = 'silver'
            rows = []
            for t in ts:
                if lo <= t <= hi:
                    a, b = strips(t)[i:i+2]
                    rows.append([cabin(a+(b-a)*j/8, t, s) for j in range(9)])
            target = glass if finish in ('glass', 'privacy') else shell
            grid(target, rows, finish, RIGHT*s)
    for i in (1, 8):
        line(body, [cabin(strips(t)[i], t, s) for t in ts if t <= .954],
             'bright', .006, RIGHT)
    rail = [cabin(z, 1, s) - RIGHT*s*.108 + UP*h for z, h in
            [(-1.795, .011), (-1.72, .025), (-1.53, .029), (-1.05, .031),
             (-.45, .031), (.04, .028), (.151, .024), (.222, .012)]]
    line(body, rail, 'alloy', .016, UP)


def screen(end, u, t):
    p = cabin(edge(end, t), t, u)
    p.y += (.045-.007*t)*(1-u*u)
    p.z += end*(.121-.035*t)*(1-u*u)
    return p


def greenhouse(shell, glass, body):
    us = samples(-1, 1, .066, [-.965, -.918, .918, .965])
    for e in (-1, 1):
        ts = samples(0, 1, .067, [.048, .109, .876, .944])
        def finish(i, j):
            side = abs((us[j]+us[j+1])/2)
            if side > .965 or ts[i] < .048 or ts[i] >= .944:
                return 'silver'
            if side > .918 or ts[i] < .109 or ts[i] >= .876:
                return 'ink'

        panes = [[screen(e, u, t) for u in us] for t in ts]
        grid(shell, panes, finish, UP + FORWARD*e)
        grid(glass, panes, lambda i, j: None if finish(i, j) else
             ('glass' if e == 1 else 'privacy'), UP + FORWARD*e)
        # Hood and tailgate shoulder meet the bowed foot of each screen.
        rows = []
        start, end = (COWL, NOSE) if e > 0 else (HATCH, TAIL)
        for z in samples(min(start, end), max(start, end), .026,
                         end_samples(end, .32, e)):
            k = (z-start)/(end-start)
            rows.append([P(u*(width(z)-.084), belt(z)+.045*(1-u*u),
                           z+e*(.121-.052*k)*(1-u*u)) for u in us])
        grid(shell, rows, 'silver', UP)
        for s in (-1, 1):
            line(body, [row[3 if s < 0 else -4] for row in rows],
                 'gap', .003)
    rows = []
    for z in samples(edge(-1, 1), edge(1, 1), .085):
        t = (z-edge(-1, 1))/(edge(1, 1)-edge(-1, 1))
        rows.append([cabin(z, 1, u) + (UP*.038+FORWARD*(2*t-1)*.086)*(1-u*u)
                     for u in us])
    grid(shell, rows, 'silver', UP)
    pad(body, 'roof spoiler', P(0, 1.415, -1.91), (.72, .035, .107),
        'silver', .033)
    pad(body, 'high stop', P(0, 1.396, -2.011), (.315, .012, .009),
        'red', .007)
    part(body, 'aerial', loft([(P(0, 1.442, -1.524), .033, .091),
                               (P(0, 1.512, -1.58), .009, .022)], RIGHT),
         M['silver'])
    for e, a, b in [(-1, .07, -.69), (1, -.22, -.87), (1, .47, -.17)]:
        line(body, [screen(e, a+(b-a)*j/10, .144+.04*j/10)+UP*.012
                    for j in range(11)], 'ink', .009)
        line(body, [screen(e, a, .09)+UP*.01,
                    screen(e, (a+b)/2, .164)+UP*.022], 'ink', .012)


def fascia(shell, body, e):
    z = NOSE if e > 0 else TAIL
    out = FORWARD*e
    us = samples(-1, 1, .06)
    rows = []
    for h in [bottom(z)] + [h for h, _ in profile(z) if h > bottom(z)]:
        w = width(z)+section(z, h)
        rows.append([P(u*w, h+.045*(1-u*u)*smoothstep(belt(z)-.12, belt(z), h),
                       z+e*.069*(1-u*u)) for u in us])
    grid(shell, rows, 'silver', out)

    # Distance along the face, continuing around the radiused corners.
    def face(x, h, lift=.011):
        s = 1 if x > 0 else -1
        a = max(0, (abs(x)-.607)/.32)
        if a == 0:
            w = width(z)+section(z, h)
            return P(x*w/.607, h, z+e*(lift+.069*(1-(x/.607)**2)))
        k = z-e*.32*(1-cos(min(a, pi/2))+max(0, a-pi/2))
        return skin(s, k, h, lift*sin(a)) + out*(lift*max(0, cos(a)))

    def panel(outline, mat, lift=.011):
        decal(shell, outline, lambda x, h: face(x, h, lift), mat, steps=10,
              outward=lambda p: out+RIGHT*p.x)

    def strip(points, mat, r, lift=.023):
        path = []
        for (x, h), (y, k) in zip(points, points[1:]):
            n = max(1, int(abs(y-x)/.022))
            path.extend(face(x+(y-x)*i/n, h+(k-h)*i/n, lift) for i in range(n))
        line(body, path+[face(*points[-1], lift)], mat, r, out)

    if e > 0:
        grille = [(-.511, .32), (-.567, .516), (-.433, .687), (.433, .687),
                  (.567, .516), (.511, .32)]
        panel(grille, 'ink')
        strip(grille+[grille[0]], 'bright', .013)
        for i in range(8):
            h = .349+.043*i
            w = .544-abs(h-.512)*(.72 if h > .512 else .25)
            strip([(-w, h), (w, h)], 'gap', .006)
    else:
        strip([(-.674, .562), (-.607, .524), (.607, .524), (.674, .562)],
              'gap', .005, .004)
        strip([(-.68, .85), (.68, .85)], 'bright', .011)
        panel([(-.955, .30), (-.82, .392), (.82, .392), (.955, .30),
               (.87, .248), (-.87, .248)], 'under', .021)
        strip([(-.87, .398), (.87, .398)], 'bright', .009, .03)
        lettering(shell, 'E S T A T E', .043, .002, face(-.39, .615, .016),
                  -RIGHT, UP, 'bright')
    for s in (-1, 1):
        def side(points):
            return [(s*x, h) for x, h in points]

        if e > 0:
            panel(side([(.45, .688), (.957, .704), (1.077, .694),
                        (.842, .562), (.551, .552)]), 'ink')
            strip(side([(.491, .669), (.758, .657), (.834, .611),
                        (.945, .659)]), 'white', .011)
            for x in (.59, .69):
                panel(side([(x-.036, .585), (x+.035, .585),
                            (x+.036, .625), (x-.036, .625)]), 'bright', .023)
            panel(side([(.576, .315), (.613, .481), (.889, .49),
                        (.82, .31)]), 'ink')
            strip(side([(.608, .347), (.79, .347), (.85, .453)]), 'alloy', .01)
        else:
            strip(side([(.674, .56), (.702, .838), (.64, .994)]), 'gap', .004)
            panel(side([(.248, .854), (.889, .909), (1.19, .911),
                        (1.092, .789), (.434, .757), (.326, .773)]), 'ink')
            panel(side([(.281, .848), (.885, .897), (1.165, .9),
                        (1.081, .799), (.433, .766), (.335, .783)]),
                  'garnet', .021)
            strip(side([(.318, .835), (.662, .856), (.748, .823),
                        (1.053, .834), (1.13, .883)]), 'red', .011, .034)
            strip(side([(.413, .789), (.597, .797)]), 'alloy', .008, .034)
            for x in (.77, .834, .898, .962):
                strip(side([(x, .86), (x+.036, .885)]), 'red', .007, .034)
            strip(side([(.564, .456), (.929, .482)]), 'garnet', .014)
            bezel(shell, P(s*.526, .32, TAIL-.052), -RIGHT, UP, .237, .073,
                  .031, [(.009, .006, 'alloy'), (.014, .009, 'bright')], 'ink')
    # A fictional plate, and the family mark: a diamond within a circle.
    centre = face(0, .452 if e > 0 else .68, .043 if e > 0 else .02)
    pad(body, 'plinth', centre-out*.016, (.273, .066, .017), 'ink', .009)
    plate(shell, centre+out*.003, RIGHT*e, out, 'D A R Z S')
    pad(body, 'blue band', centre-RIGHT*e*.214+out*.005, (.013, .042, .002),
        'blue', .001)
    badge = face(0, .599 if e > 0 else .938, .04 if e > 0 else .017)
    part(body, 'roundel', torus(badge, out, UP, .046, (.006, .006)),
         M['bright'], levels=0)
    part(body, 'diamond', torus(badge, out, UP, .035, (.006, .006), 4),
         M['bright'], levels=0)


def wheels(coll):
    wheel = assembly('wheel', coll, V((-TRACK, 0, AXLE)), mesh='wheel',
                     point='wheel_fr')
    shell = Shell()
    tread = [(.238, -.098), (.268, -.119), (.307, -.122), (.332, -.11),
             (.343, -.094), (R, -.085)]
    for x in (-.068, -.023, .023, .068):
        tread.extend([(R, x-.005), (R-.007, x-.003), (R-.007, x+.003),
                      (R, x+.005)])
    tread.extend([(r, -x) for r, x in reversed(tread[:6])])
    lathe(shell, tread, 'tyre', 64)
    lathe(shell, [(.242, .098), (.246, .106), (.239, .113), (.224, .112),
                  (.221, .103), (.225, .085), (.228, -.09), (.237, -.098)],
          'alloy', 64)
    for mat, r, depth in [('brake', .18, .055), ('gap', .083, .08),
                          ('alloy', .073, .098), ('ink', .036, .101),
                          ('bright', .025, .103)]:
        start = shell.mark()
        lathe(shell, [(0, depth-.05), (r, depth-.05), (r, depth-.004),
                      (r-.004, depth), (0, depth)], mat, 48)
        shell.orient_closed(start)
    shell.build(wheel, 'rim and tyre')
    for i in range(5):
        a = i*2*pi/5
        radial = UP*cos(a)+FORWARD*sin(a)
        tangent = RIGHT.cross(radial)
        # A shallow dish at the hub; a machined ridge on each swept blade.
        part(wheel, 'spoke', loft([(radial*r-RIGHT*x+tangent*t, w, d)
                                   for r, x, t, w, d in
                                   [(.045, .081, 0, .042, .015),
                                    (.084, .099, 0, .041, .018),
                                    (.17, .103, .011, .033, .016),
                                    (.221, .095, .022, .05, .019),
                                    (.237, .092, .024, .045, .017)]],
                                  tangent), M['alloy'])
        line(wheel, [radial*.078-RIGHT*.112,
                     radial*.17-RIGHT*.118+tangent*.011,
                     radial*.224-RIGHT*.11+tangent*.021], 'bright', .005)
        lug = (radial*cos(pi/5)+tangent*sin(pi/5))*.052-RIGHT*.094
        line(wheel, [lug, lug-RIGHT*.011], 'gap', .011)
    for tag, x, z in [('fl', TRACK, AXLE), ('rl', TRACK, -AXLE),
                      ('rr', -TRACK, -AXLE)]:
        other = assembly('wheel_'+tag, coll, V((x, 0, z)), point='wheel_'+tag)
        if x > 0:
            other.rotation_euler.z = pi
        for child in wheel.children:
            copy = child.copy()
            coll.objects.link(copy)
            copy.parent = other


def cockpit(coll, body, shell):
    def point(name, p):
        assembly(name, coll, p, point=name)

    point('seat_driver', P(SEAT, .39, .104))
    point('door_left', P(1.34, 0, .305))
    up = (UP-FORWARD*.18).normalized()
    front = RIGHT.cross(up)
    pad(body, 'carpet', P(0, .252, 0), (.819, .042, 1.042), 'under', .03)
    pad(body, 'luggage cover', P(0, .891, -1.707), (.787, .044, .48),
        'dash', .035)
    for s in (-1, 1):
        pedal = P(SEAT+s*.104, .336, .801)
        point('pedal_left' if s > 0 else 'pedal_right', pedal)
        pad(body, 'pedal', pedal, (.045, .065, .015), 'gap', .01)
        pad(body, 'door card', P(s*.807, .604, -.148), (.065, .325, 1.16),
            'dash', .06)
        pad(body, 'elbow rest', P(s*.75, .655, .21), (.064, .036, .363),
            'hide', .025)
        pad(body, 'inlay', P(s*.74, .817, .247), (.011, .028, .424),
            'wood', .009)
        for x, z in [(s*SEAT, .104), (s*.356, -.873)]:
            pad(body, 'cushion', P(x, .347, z+.084), (.244, .049, .244),
                'hide', .041)
            back = P(x, .703, z-.168)
            pad(body, 'seat back', back, (.232, .324, .064), 'hide', .06,
                (RIGHT, up, front))
            pad(body, 'centre panel', back+front*.058, (.143, .269, .012),
                'insert', .009, (RIGHT, up, front))
            for d in (-1, 1):
                pad(body, 'bolster', back+front*.044+RIGHT*d*.173,
                    (.058, .277, .064), 'hide', .051, (RIGHT, up, front))
                line(body, [back+up*t+RIGHT*d*.065 for t in (.294, .413)],
                     'alloy', .009)
            pad(body, 'headrest', back+up*.456, (.129, .104, .077),
                'hide', .055)

    pad(body, 'dashboard', P(0, .756, .923), (.802, .149, .219), 'dash', .061)
    pad(body, 'fascia', P(0, .79, .705), (.745, .044, .016), 'wood', .012)
    pad(body, 'binnacle', P(SEAT, .887, .752), (.196, .076, .107), 'dash', .05)
    pad(body, 'tunnel', P(0, .448, .365), (.141, .154, .509), 'dash', .06)
    pad(body, 'armrest', P(0, .593, .054), (.135, .051, .22), 'hide', .04)
    pad(body, 'selector', P(0, .642, .471), (.046, .05, .067), 'ink', .026)
    for x in (SEAT-.085, SEAT+.085):
        c = P(x, .88, .637)
        part(body, 'dial', torus(c, FORWARD, RIGHT, .06, (.004, .004)),
             M['alloy'], levels=0)
        for i in range(13):
            a = (i-6)*pi/9
            d = UP*cos(a)+RIGHT*sin(a)
            line(body, [c+d*.046, c+d*.053], 'white', .0018, FORWARD)
        line(body, [c, c+UP*.032-RIGHT*.026], 'red', .002)
    bezel(shell, P(0, .791, .678), -RIGHT, UP, .298, .168, .016,
          [(.004, .004, 'bright'), (.012, .006, 'dash')], 'ink')
    for i, w in enumerate([.164, .108, .126, .083]):
        line(body, [P(.112-d, .835-i*.026, .67) for d in (0, w)],
             'display', .003)
    for x in (-.582, -.266, .665):
        for i in range(4):
            line(body, [P(x+d, .793+i*.01, .683) for d in (-.065, .065)],
                 'ink', .004)
    pad(body, 'rearview', P(0, 1.304, .503), (.128, .046, .022), 'ink', .018)
    pad(body, 'rearview glass', P(0, 1.304, .481), (.119, .04, .005),
        'bright', .004)
    line(body, [P(0, 1.305, .52), P(0, 1.377, .47)], 'dash', .011)

    hub = P(SEAT, .87, .503)
    axis = (FORWARD-UP*.39).normalized()
    down = RIGHT.cross(axis)
    point('steering_column', hub+axis)
    point('grip_left', hub+RIGHT*.18)
    point('grip_right', hub-RIGHT*.18)
    line(body, [hub, hub+axis*.291], 'dash', .042)
    wheel = assembly('steering_wheel', coll, hub, mesh='steering_wheel',
                     point='steering_hub')
    part(wheel, 'rim', torus(V(), axis, RIGHT, .18, (.017, .018), 40),
         M['hide'], levels=0)
    for d in (RIGHT, -RIGHT, down):
        line(wheel, [axis*.028+d*.042, d*.179], 'dash', .025, axis)
        line(wheel, [d*.05, d*.155-axis*.019], 'alloy', .005, axis)
    pad(wheel, 'airbag', axis*.016, (.079, .065, .033), 'dash', .026,
        (RIGHT, down, axis))
    part(wheel, 'roundel', torus(-axis*.018, axis, UP, .021, (.003, .003)),
         M['bright'], levels=0)


def build():
    bpy.ops.wm.read_factory_settings(use_empty=True)
    coll = bpy.data.collections.new('estate')
    bpy.context.scene.collection.children.link(coll)
    materials()
    body = assembly('body', coll, mesh='body')
    shell, glass = Shell(), Shell()
    for s in (-1, 1):
        flanks(shell, body, s)
        windows(shell, glass, body, s)
        fascia(shell, body, s)
    greenhouse(shell, glass, body)
    cockpit(coll, body, shell)
    shell.build(body, 'coachwork')
    glass.build(assembly('glass', coll, mesh='glass'), 'glazing')
    wheels(coll)
    bpy.context.preferences.filepaths.save_version = 0
    bpy.ops.wm.save_as_mainfile(filepath=os.path.join(ROOT, 'models',
                                                      'estate.blend'),
                                compress=True)


if __name__ == '__main__':
    build()
