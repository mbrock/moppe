"""Bedding, a brass window and dry-room furnishings for the bathhouse.

Rebuild with blender -b --factory-startup --python tools/figure/bastu_loft.py
then blender -b models/bastu_loft.blend --python tools/figure/export_model.py
-- bastu_loft_model. All dimensions in metres, cabin axes, +Z to the lake.
In Blender the alternate quilts, gear and coarser studies are set aside.
The window is an actual clear bore. The game places the glass independently.
"""

from math import cos, exp, pi, radians, sin, tau
from pathlib import Path
import sys

import bpy

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path.insert(0, str(HERE))
from shapes import (
    Cage, V, RIGHT, UP, FORWARD, assembly, loft, material,
    merge, part, slab, torus, tube,
)

bpy.ops.wm.read_factory_settings(use_empty=True)
scene = bpy.context.scene
FLOOR = 2.46
TOP = FLOOR + .14
BED = (-1.43, -.17)
CENTRE = V((-.50, 3.32, 1.83))


def group(title, key, study=0):
    """Location of a study in the workshop does not affect the export."""
    location = V((3.45 * study, 0, 0))
    return assembly(title, scene.collection, location, mesh=key)


def put(parent, label, cage, paints, *, smooth=True, bevel=0):
    """Keep the per-face yarn, edge binding and patina in the model."""
    many = isinstance(paints, list)
    base = paints[0] if many else paints
    obj = part(parent, label, cage, base, levels=0,
               smooth=smooth, bevel=bevel)
    if many:
        assert len(paints) == len(cage.faces)
        slots = {base: 0}
        for face, paint in zip(obj.data.polygons, paints):
            if paint not in slots:
                slots[paint] = len(slots)
                obj.data.materials.append(paint)
            face.material_index = slots[paint]
    return obj


def cloth(name, rgb, sheen=.18):
    return material(name, rgb, roughness=.88, sheen=sheen)


def pair(name, a, b):
    return cloth(name, tuple((x + y) / 2 for x, y in zip(a, b)))


# Flax comes through the dyes. Pair the warmer berth with a dark plaid,
# the cold berth with a white star border.
flax = cloth("Unbleached flax", (.875, .76, .585))
bone = cloth("Bleached linen", (.965, .91, .794))
oat = cloth("Mattress twill", (.768, .635, .478))
shade = cloth("Cotton underfold", (.578, .452, .33))
straw = cloth("Flax cord", (.978, .802, .469))
gold = cloth("Cloudberry", (.826, .518, .181))


class Wool:
    def __init__(self, label, ground, low, high, tartan):
        self.body = cloth(label + " wool", ground, .26)
        self.fold = cloth(label + " fold", high, .19)
        self.seam = cloth(label + " needle line",
                          tuple(c * .943 for c in ground), .24)
        self.welt = cloth(label + " welt", low)
        self.tack = pair(label + " knot", high, (.90, .70, .45))
        self.ticking = pair(label + " ticking", ground, (.86, .78, .65))
        self.check = {}
        for i, a in enumerate(tartan):
            for j, b in enumerate(tartan[:i + 1]):
                paint = pair(f"{label} sett {i}{j}", a, b)
                self.check[i, j] = self.check[j, i] = paint


red = Wool("Lingon", (.724, .256, .19), (.379, .137, .129),
           (.825, .377, .224),
           ((.312, .105, .092), (.644, .23, .144),
            (.23, .223, .238), (.933, .73, .40)))
blue = Wool("Lake", (.189, .368, .42), (.098, .20, .252),
            (.286, .489, .53),
            ((.196, .318, .401), (.413, .561, .553),
             (.115, .218, .277), (.847, .802, .652)))


class ClothMesh:
    """Surface follows a rectangular cutting pattern. Go around the hem
    once per roll of the folded selvedge, then close the under-panel.
    """

    def __init__(self):
        self.cage = Cage()
        self.paints = []

    def point(self, value):
        index = len(self.cage.verts)
        self.cage.verts.append(value)
        return index

    def face(self, indices, paint):
        self.cage.faces.append(indices)
        self.paints.append(paint)

    def cut(self, cross, length, point, paint, down=False):
        rows = [[self.point(point(u, v)) for u in cross] for v in length]
        for j, (a, b) in enumerate(zip(rows, rows[1:])):
            for i, u in enumerate(cross[1:]):
                cell = [a[i], b[i], b[i + 1], a[i + 1]]
                if down:
                    cell[1:] = cell[:0:-1]
                ink = paint(u, length[j + 1])
                if isinstance(ink, tuple):
                    p, q, diagonal = ink
                    if diagonal:
                        cell = cell[1:] + cell[:1]
                    self.face(cell[:3], p)
                    self.face([cell[0], cell[2], cell[3]], q)
                else:
                    self.face(cell, ink)
        return rows

    @staticmethod
    def rim(rows):
        return (rows[0][:-1] + [r[-1] for r in rows[:-1]]
                + rows[-1][:0:-1] + [r[0] for r in rows[:0:-1]])

    def join(self, a, b, ink):
        assert len(a) == len(b)
        for i in range(len(b)):
            self.face([a[i - 1], a[i], b[i], b[i - 1]], ink)

    def back(self, cross, length, point):
        """Keep all the stitches round the edge of the liner. Between
        them, one face backs four quilt patches. Insert fan centres at
        the boundary so the lining cannot take a shortcut through a fold.
        """
        nx, nz = len(cross) - 1, len(length) - 1
        verts = {}

        def at(i, j):
            if (i, j) not in verts:
                verts[i, j] = self.point(point(cross[i], length[j]))
            return verts[i, j]

        for j in range(0, nz, 2):
            for i in range(0, nx, 2):
                loop = [at(i, j)]
                if j == 0:
                    loop.append(at(i + 1, j))
                loop.append(at(i + 2, j))
                if i == nx - 2:
                    loop.append(at(i + 2, j + 1))
                loop.append(at(i + 2, j + 2))
                if j == nz - 2:
                    loop.append(at(i + 1, j + 2))
                loop.append(at(i, j + 2))
                if i == 0:
                    loop.append(at(i, j + 1))
                if len(loop) == 4:
                    self.face(loop, flax)
                else:
                    c = at(i + 1, j + 1)
                    for k, b in enumerate(loop):
                        self.face([loop[k - 1], b, c], flax)
        return self.rim([[verts.get((i, j)) for i in range(nx + 1)]
                         for j in range(nz + 1)])

    def anchor_diagonals(self):
        # Keep the same triangle corners as the sleeper raises the quilt.
        faces, paints = self.cage.faces, self.paints
        self.cage.faces, self.paints = [], []
        for face, paint in zip(faces, paints):
            for i in range(2, len(face)):
                self.face([face[0], face[i - 1], face[i]], paint)

    def keep(self, parent, label):
        obj = put(parent, label, self.cage, self.paints)
        # A sharp fold at a hem should not light the underside like the top.
        obj.data.set_sharp_from_angle(angle=radians(75))
        return obj


def samples(n):
    return [2 * i / n - 1 for i in range(n + 1)]


def pad(parent, side, level, pillow):
    """The pillow is gathered in a French seam with ticking at one end.
    The wider channel below it is a cord sewn into the futon's boxing.
    """
    dye, x = (blue if side else red), BED[side]
    hand = 1 if side else -1
    phase = side * 3.7
    if pillow:
        span, reach = .327, .203
        centre = V((x + hand * .023, TOP, -1.02))
        turn = radians(-6 if side else 4)
        counts = ((20, 12), (9, 6), (4, 3))
    else:
        span, reach = .469, .988
        centre = V((x, FLOOR, -.34))
        turn = 0
        counts = ((14, 24), (6, 10), (4, 4))
    cloth_shape = ClothMesh()

    def at(u, v, h, lip=0):
        ax, az = abs(u), abs(v)
        pin = max(ax, az)
        a = u * span * (1 - (.046 if pillow else .038) * az**8)
        b = v * reach * (1 - (.067 if pillow else .018) * ax**8)
        if pillow and level == 0:
            # One corner twists up, the diagonal seam pulls the other in.
            a += .006 * sin(7 * v + phase) * ax + .005 * v
            b += .008 * cos(5 * u - phase) * az
            h += .009 * pin**3 * sin(6 * u + 2 * v - phase)
        if lip:
            d = V((u**5, 0, v**5)).normalized()
            a += lip * d.x
            b += lip * d.z
        return centre + V((a * cos(turn) - b * sin(turn), h,
                           b * cos(turn) + a * sin(turn)))

    def top(u, v):
        if pillow:
            height = .059 + .068 * (1 - u**4) * (1 - v**2)
            height -= .045 * exp(-5 * u**2 - 3 * v**2)
            height += (.010 * sin(16 * u + phase) * v**2
                       + .008 * sin(11 * v - phase) * u**2)
            height += .010 * v * sin(5 * u + phase)
        else:
            height = .14 - .012 * (u**8 + v**12)
            if not level:
                # The batting gathers around a staggered row of buttons.
                height += .002 * cos(9 * u - 21 * v + phase)
                height -= .007 * (cos(1.5 * tau * u) *
                                  cos(3 * tau * v))**8
        return at(u, v, height)

    def weave(u, v):
        if pillow and not level:
            band = (u - .05) * hand
            if .71 < band < .79:
                return dye.ticking
            if .61 < band < .69:
                return flax
            if band > .90:
                return oat
        return bone if pillow else flax

    nx, nz = counts[level]
    us, vs = samples(nx), samples(nz)
    edge = list(zip(us[:-1], [vs[0]] * nx))
    edge += list(zip([us[-1]] * nz, vs[:-1]))
    edge += list(zip(us[:0:-1], [vs[-1]] * nx))
    edge += list(zip([us[0]] * nz, vs[:0:-1]))
    rows = cloth_shape.cut(us, vs, top, weave)
    outer = cloth_shape.rim(rows)
    if pillow:
        roll = [(.012, .050, bone), (.024, .044, flax),
                (.026, .039, dye.ticking), (.013, .033, flax),
                (.005, .020, bone), (-.025, .007, flax)]
    else:
        roll = [(.022, .120, flax), (.029, .113, oat),
                (.032, .106, bone), (.031, .099, dye.ticking),
                (.027, .088, shade), (.031, .053, oat),
                (.029, .031, oat), (.032, .021, dye.welt),
                (.027, .013, oat), (.004, .001, shade)]
    if level:
        roll = ([roll[1], roll[-1]] if level == 2
                else [roll[0], roll[2], roll[-2], roll[-1]])
    for offset, height, ink in roll:
        loop = [cloth_shape.point(at(u, v, height, offset)) for u, v in edge]
        cloth_shape.join(outer, loop, ink)
        outer = loop
    middle = cloth_shape.point(centre + UP * (.002 if pillow else .001))
    for i, corner in enumerate(outer):
        cloth_shape.face([outer[i - 1], corner, middle],
                         flax if pillow else shade)
    cloth_shape.keep(parent, "Linen pillow" if pillow else "Tufted mattress")


def ease(lo, hi, x):
    t = max(0, min((x - lo) / (hi - lo), 1))
    return t * t * (3 - 2 * t)


def braid(u, v, dye):
    """Eight-point snow flowers. Split each woven cell along the diagonal
    following its petal so the motif stays angular even on a large fold.
    """
    x, z = (u - 1) % 8 - 4, v - 34

    def stitch(a, b):
        a, b = abs(3 * x + a), abs(3 * z + b)
        i, j = sorted((a // 3, b // 3))
        if not i and not j:
            return gold if a + b < 3 else dye.welt
        if not i:
            petal = abs(a - b) > 3 and a + b < 12
        else:
            petal = j <= 2 and a + b > 9 and abs(a - b) < 3
        return bone if petal else dye.welt

    lo, hi = 1, 2  # Triangle centroids in thirds of a stitch.
    a, b = stitch(lo, hi), stitch(hi, lo)
    if a != b:
        return a, b, False
    a, b = stitch(hi, hi), stitch(lo, lo)
    return (a, b, True) if a != b else a


def silhouette(x, z):
    """A closed coverlet over a sleeper. Two rising ankles, a slack valley
    over the knees and a broader ridge across the ribs and forearms.
    """
    rib = .263 + .035 * cos(4 * (z + .54))
    hip = ease(-.43, .22, z)
    thigh = .184 + .048 * cos(8 * (z - .09))
    toes = .151 * exp(-((z - .616 - .083 * x) / .144)**2)
    span = .408 - .119 * hip
    body = (1 - hip) * rib + hip * (thigh + toes)
    body *= 1 - ease(span * .54, span * 1.16, abs(x))
    body -= .036 * hip * exp(-((x - .01) / .080)**2)
    return max(0, body) * (1 - ease(.679, .778, z))


def quilt(parent, side, level, asleep=False):
    """Map the same cutting pattern onto either still or sleeping folds."""
    x0 = BED[side]
    dye = blue if side else red
    phase = (1.2, 4.1)[side]
    cross = [list(range(-20, 21)),
             [-20, -18, -16, -12, -8, -4, 0, 4, 8, 12, 16, 18, 20],
             [-20, -17, -10, 0, 10, 17, 20]][level]
    length = [list(range(45)),
              [0, 2, 5, 6, 9, 14, 20, 26, 29, 34, 38, 41, 44],
              [0, 5, 11, 24, 35, 40, 44]][level]

    def position(u, v):
        # The pattern ends with quarter rolls, then a soft hanging edge.
        i, j = max(abs(u) - 16, 0), max(v - 38, 0)
        x = .45 * min(abs(u) / 16, 1)
        x += (0, .032, .063, .083, .095)[i]
        x *= 1 if u >= 0 else -1
        z = -.713 + .0335 * min(v, 38)
        z += (0, .034, .068, .102, .138, .166, .184)[j]
        across, end = i / 4, j / 6
        sag = (.017, .011)[side] * sin(z * 10 + phase)
        skew = .022 * sin(x * 7 - phase) + .035 * x
        z += skew * (1 - ease(1, 21, v))
        # A lifted corner has less excess cloth below the rail.
        heel = (.024 * cos(x * 7 + phase) - .025 * across)
        z += end * heel * .36
        x += .012 * sin(z * 6 + phase) + .005 * sin(z * 12 - phase)
        x *= 1 - .047 * end**3
        y = TOP + .035
        lateral = (0, .010, .037, .081, .114)[i]
        foot = (0, 0, .004, .019, .044, .079, .116)[j]
        # At a corner the same cloth hangs over two edges, not twice as far.
        y -= max(lateral, foot) + .05 * min(lateral, foot)
        y += sag * across * (1 - .5 * end)
        y += heel * end * (1 - .82 * across)
        if asleep:
            y += silhouette(x, z)
        # Loose cotton drawn into quilted channels. The stitch line itself
        # stays below the tuft knots. Ripples run out from the lifted lip.
        cell = abs(sin(pi * u / 8) * sin(pi * (v - 6) / 6))**.55
        y += .038 * cell * (1 - ease(23, 28, v)) * (1 - .5 * across)
        y += .008 * cos(12 * x - z * 4 + phase)
        y += .006 * sin(z * 12 + x * 7 - phase) * (1 - across)
        y += .008 * sin(x * 25 + z * 7 + phase) * (.28 + end)
        y += .005 * sin(x * 35 + v / 4 + phase) * (1 - ease(4, 19, v))
        y += .014 * ease(26, 28, v) * (1 - ease(38, 40, v))
        if v < 7:
            y += (.013, .031, .035, .031, .024, .023, .009)[v]
        # A long crease draws down towards the side where the sleeper
        # would get in. The two sides of the crease catch different light.
        line = x - .078 * sin(1.7 * z + phase) + .28 * z
        y += (.013 * exp(-((line - .215) / .042)**2)
              - .010 * exp(-((line - .264) / .044)**2)) * (1 - across)
        y += .007 * sin(x * 13 + z * 8 + phase) * sin(4 * z)
        return V((x0 + x, max(y, FLOOR + .036), z))

    def pattern(u, v):
        if level == 2:
            return flax if v == 5 else dye.body
        if v <= 5:
            if v == 4:
                return dye.ticking
            return bone if v < 5 else flax
        if v == 6 or v == 39:
            return dye.welt
        if level:
            return dye.welt if v == 34 else dye.body
        if 28 <= v <= 38:
            if v in (28, 38):
                return gold if side else straw
            if v == 29:
                return dye.welt
            if side:
                return braid(u, v, dye)
            yarn = [2, 1, 1, 0, 3, 0, 1, 2]
            return dye.check[yarn[u % 8], yarn[(v - 29) % 8]]
        if (u % 8 in (0, 1) or v % 6 in (0, 1)) and 6 < v < 28:
            return dye.seam
        return dye.body

    cloth_shape = ClothMesh()
    cut, rim = cloth_shape.cut, cloth_shape.rim
    top = cut(cross, length, position, pattern)
    edge = rim(top)
    coords = rim([[(u, v) for u in cross] for v in length])
    if not level:
        # Welt in relief. The satin cord has two faces along its length.
        for lip, drop, ink in ((.006, .007, dye.fold),
                               (.006, .013, dye.tack), (0, .020, dye.welt)):
            course = []
            for u, v in coords:
                out = V((u / 20 * ease(16, 20, abs(u)), 0,
                         ease(41, 44, v) - ease(3, 0, v)))
                q = position(u, v) + out.normalized() * lip - UP * drop
                course.append(cloth_shape.point(q))
            cloth_shape.join(edge, course, ink)
            edge = course

    def underside(u, v):
        return position(u, v) - .029 * UP

    if level:
        lower = rim(cut(cross, length, underside, lambda u, v: flax, True))
    else:
        lower = cloth_shape.back(cross, length, underside)
    cloth_shape.join(edge, lower, dye.welt)
    if not level:
        cloth_shape.anchor_diagonals()
    name = "Snow flowers" if side else "Autumn tartan"
    cover = cloth_shape.keep(parent, name)
    if level:
        return
    # Short, visible tassels at the ends of the transverse blanket.
    fringe = []
    for u in (-20, 20):
        s = 1 if u > 0 else -1
        for v in range(28, 39):
            a = position(u, v) + V((s * .004, -.01, 0))
            b = a + V((s * .006, -.009, .004 * cos(v)))
            c = b + V((s * .002, -.023 + .006 * sin(v), .008 * cos(v)))
            fringe.append(loft([(a, .008, .004), (b, .005, .004),
                                (c, .010, .003)], FORWARD, sides=4))
    put(parent, "Twisted fringes", merge(*fringe), flax)
    # Pairs of sunk stitches hold the batting at the channel crossings.
    knots = []
    for v in (12, 18, 24):
        for u in (-8, 0, 8):
            c = position(u, v)
            for d in (-1, 1):
                p = c + V((0, 0, d * .006))
                t = V((.010, 0, d * .001))
                knots.append(tube([p + t - UP * .002, p + UP * .010,
                                   p - t - UP * .002],
                                  .0032, sides=4, ref=FORWARD))
    put(parent, "Tuft knots", merge(*knots), dye.tack)
    return cover.data


def bedding():
    for level, suffix in enumerate(("", "_mid", "_far")):
        beds = group(("Futons", "At the doorway", "From the lake")[level],
                     "beds" + suffix, level)
        for side, label in enumerate(("left", "right")):
            pad(beds, side, level, False)
            pad(beds, side, level, True)
            if level:
                quilt(beds, side, level)
                continue
            key = "quilt_" + label
            title = ("Red", "Blue")[side]
            low = quilt(group(title + " cover", key), side, 0)
            high = quilt(group(title + " at rest", key + "_sleep", -1),
                         side, 0, asleep=True)
            # Match split normals too. The game interpolates the two meshes.
            for a, b in zip(low.edges, high.edges, strict=True):
                assert a.key == b.key
                a.use_edge_sharp = b.use_edge_sharp = (
                    a.use_edge_sharp or b.use_edge_sharp)
            assembly(title + " pillow", scene.collection,
                     V((BED[side], TOP + .08, -1.02)), point=label + "_head")
            assembly(title + " futon", scene.collection,
                     V((BED[side], TOP, -.34)), point=label + "_bed")


# The scuttle is dimensioned in millimetres. Cast, blackened and burnished
# surfaces stay separate, including on the fittings only seen from a boat.
tar = material("Pitch in the rebate", (.097, .082, .071), roughness=.87)
enamel = material("Stove black", (.158, .185, .19),
                  metallic=.61, roughness=.42, coat=.19)
gunmetal = material("Gunmetal", (.245, .255, .241),
                    metallic=.75, roughness=.51)
oxide = material("Blue-green patina", (.261, .405, .353),
                 metallic=.31, roughness=.71)
old = material("Weathered red brass", (.483, .316, .19),
               metallic=.69, roughness=.56)
copper = material("Copper flange", (.722, .408, .217),
                  metallic=.81, roughness=.42)
brass = material("Cast yellow brass", (.823, .593, .297),
                 metallic=.78, roughness=.386)
bright = material("Handled brass", (.937, .755, .50),
                  metallic=.86, roughness=.274)


# Copper goes through deeper browns on the way to a blue-green patina.
# The same sunken streak dulls the brass below a polished outer bead.
cast = (old, material("Salt wash", (.453, .340, .241),
                     metallic=.57, roughness=.56),
        material("Tarnish", (.398, .365, .278), metallic=.52, roughness=.60),
        material("Sea stain", (.336, .396, .316), metallic=.41,
                 roughness=.64), oxide)
rose = (copper, material("Rose brass", (.668, .409, .234),
                         metallic=.77, roughness=.45),
        material("Brown brass", (.608, .402, .225), metallic=.72,
                 roughness=.474), old, cast[1])


def weather(ink, a, r):
    wet = (.29 + .134 * sin(5 * a + .073 * r) + .12 * cos(9 * a)
           + .078 * cos(14 * a + .086 * r) - .342 * sin(a))
    if ink == old or ink == copper:
        return (cast if ink == old else rose)[round(min(1, max(0, wet)) * 4)]
    if ink == brass and wet > .82:
        return rose[1]
    return ink


def ring(parent, name, section, steps, hood=False):
    """Turn a radial section around the clear axis. The leading rim of the
    rain eyebrow stands further proud of the wall above the glass.
    """
    rim, tints = Cage(), []
    count = len(section)
    for i in range(steps + int(hood)):
        u = i / steps
        a = radians(16 + 148 * u) if hood else tau * u
        out = RIGHT * cos(a) + UP * sin(a)
        for radius, z, ink in section:
            if hood:
                z += max(0, z - 90) * .81 * sin(pi * u)
            rim.verts.append(CENTRE + (out * radius + FORWARD * z) * .001)
    for i in range(steps):
        a = i * count
        b = (i + 1 if hood else (i + 1) % steps) * count
        for j, (r, _, ink) in enumerate(section):
            k = (j + 1) % count
            cell = [a + j, b + j, b + k, a + k]
            front = weather(ink, tau * i / steps, r)
            back = weather(ink, tau * (i + .66) / steps, section[k][0])
            if front != back:
                rim.faces.extend([cell[:3], [cell[0], cell[2], cell[3]]])
                tints.extend([front, back])
            else:
                rim.faces.append(cell)
                tints.append(front)
    if hood:
        cap = list(range(count))
        rim.faces += [cap, [steps * count + q for q in reversed(cap)]]
        tints += [old, old]
    obj = put(parent, name, rim, tints)
    # Keep genuinely sharp shoulders and draw the highlights from the
    # hand-turned section, without splitting normals at every colour.
    for e in obj.data.edges:
        i, j = e.vertices
        if i % count != j % count:
            e.use_edge_sharp = hood and (i < count or i >= steps * count)
            continue

        def delta(k):
            a, b = section[k % count], section[(k - 1) % count]
            return V((a[0] - b[0], a[1] - b[1])).normalized()
        e.use_edge_sharp = delta(i).dot(delta(i + 1)) < .65


def disc(group, name, at, axis, ref, profile, ink, sides=10, turn=0):
    """A pin, screw or washer about an arbitrary axis."""
    cage = Cage()
    rows = [cage.ring(at + axis * (.001 * z), axis, ref,
                      r * .001, r * .001, sides, turn) for z, r in profile]
    for a, b in zip(rows, rows[1:]):
        for i in range(sides):
            cage.faces.append([a[i - 1], a[i], b[i], b[i - 1]])
    cage.faces.extend([rows[0][::-1], rows[-1]])
    obj = put(group, name, cage, ink, smooth=sides >= 10)
    if sides >= 10:
        obj.data.polygons[-1].use_smooth = False
        obj.data.polygons[-2].use_smooth = False


def casting(parent, title, at, dims, ink, axes, chamfer=.003):
    return put(parent, title, slab(at, .0005 * V(dims), axes),
               ink, bevel=chamfer, smooth=bool(chamfer))


def bolt_circle(parent, level):
    for i in range(12):
        a = radians(i * 30 + 15)
        axis = RIGHT * cos(a) + UP * sin(a)
        for side in (-1, 1):
            # Leave two holes to take the paired leaves of the hinge.
            if side < 0 and i in (5, 6):
                continue
            normal = FORWARD * side
            at = CENTRE + .372 * axis + normal * .083
            if level == 0:
                disc(parent, "Spring washer", at, normal, axis,
                     [(-2, 20), (3, 20), (5, 18)],
                     oxide if i % 4 == 0 else gunmetal)
                disc(parent, "Coach bolt", at, normal, axis,
                     [(4, 14), (13, 14), (15, 11)],
                     bright if i % 3 else brass, sides=6, turn=i * .42)
                disc(parent, "Thread", at, normal, axis,
                     [(14, 8), (18 + i % 3, 8)], old, sides=7)
            else:
                disc(parent, "Bolts", at, normal, axis,
                     [(0, 17), (13, 14)], brass, sides=6)


def lock(parent, direction, turn, level):
    """The clamp pivots on a pin. Its bridge bears on the inner bronze
    frame, held by a captive stud and a thick cast butterfly nut.
    """
    angle = radians(direction)
    r = RIGHT * cos(angle) + UP * sin(angle)
    tangent = FORWARD.cross(r)
    axes = r, tangent, FORWARD
    def at(x, z):
        return CENTRE + (r * x + FORWARD * z) * .001
    if level:
        casting(parent, "Clamp", at(345, -105), (81, 43, 46),
                copper, axes, 0)
        casting(parent, "Turn key", at(363, -139), (25, 82, 30),
                brass, axes, 0)
        return
    casting(parent, "Heel plate", at(366, -95),
            (54, 53, 26), old, axes, .005)
    casting(parent, "Foot", at(366, -107),
            (41, 40, 35), copper, axes, .005)
    casting(parent, "Clamping bridge", at(345, -120),
            (77, 29, 21), brass, axes, .005)
    casting(parent, "Bridge cushion", at(317, -110),
            (19, 26, 8), tar, axes)
    disc(parent, "Shoulder pin", at(373, -116), tangent, r,
         [(-24, 9), (-21, 11), (-18, 8), (18, 8), (21, 11), (24, 9)],
         bright, sides=10)
    disc(parent, "Thrust washer", at(356, 0), -FORWARD, r,
         [(129, 16), (133, 16)], gunmetal)
    disc(parent, "Cap nut", at(356, 0), -FORWARD, r,
         [(133, 14), (149, 18), (155, 16), (157, 13)], brass)
    disc(parent, "Stud", at(356, 0), -FORWARD, r,
         [(156, 8), (161, 8)], old, sides=8)
    for s in (-1, 1):
        across = tangent * cos(turn) + r * sin(turn)
        wing = []
        for u, z, h, w in [(10, 142, 8, 8), (24, 146, 8, 9),
                           (41, 156, 12, 12), (47, 159, 11, 10),
                           (51, 160, 7, 7)]:
            p = at(356, -z) + s * u * .001 * across
            wing.append((p, h * .001, w * .001))
        put(parent, "Burnished wing", loft(wing, r, sides=8), bright)


def hinge(parent, level):
    def at(x, y, z):
        return CENTRE + .001 * V((-x, y, z))
    axes = RIGHT, UP, FORWARD
    if level:
        casting(parent, "Hinge", at(348, 0, -104), (78, 196, 46),
                brass, axes, 0)
        return
    for s in (-1, 1):
        casting(parent, "Hinge plate", at(356, 68 * s, -92),
                (53, 65, 24), old, axes)
        casting(parent, "Knuckle", at(356, 56 * s, -110),
                (39, 39, 45), copper, axes)
        disc(parent, "Pivot screw", at(357, 91 * s, -103),
             -FORWARD, UP, [(-3, 11), (5, 10)], brass, sides=6)
    pin = at(350, 0, -129)
    disc(parent, "Hinge pin", pin, UP, RIGHT, [(-98, 11), (98, 11)], gunmetal)
    for y, h, paint in [(-62, 24, brass), (0, 35, copper), (62, 24, brass)]:
        disc(parent, "Pivot", pin + y * .001 * UP, UP, RIGHT,
             [(-h, 15), (-h + 3, 18), (h - 3, 18), (h, 15)], paint, 12)
    for s in (-1, 1):
        disc(parent, "Peened end", pin, UP * s, RIGHT,
             [(86, 13), (89, 15), (96, 15), (99, 11)], bright)
    casting(parent, "Sash tab", at(327, 0, -118),
            (46, 61, 31), brass, axes, .006)


def scuttle(parent, level):
    # The through-wall liner fits in a 315 mm radius, 48-sided cut.
    # Bore radius 292 mm. Glass overlaps the reveal at z=1.81.
    if level == 2:
        section = [(290, -89, brass), (407, -89, old),
                   (407, -69, tar), (310, -69, tar),
                   (310, 69, tar), (407, 69, old),
                   (407, 90, copper), (291, 90, tar)]
    elif level == 1:
        section = [(292, -103, brass), (323, -103, copper),
                   (334, -84, enamel), (399, -84, brass),
                   (410, -77, old), (410, -68, tar),
                   (312, -68, enamel), (312, 68, tar),
                   (410, 68, old), (410, 81, copper),
                   (339, 84, old), (327, 97, brass),
                   (293, 97, copper), (292, 63, enamel)]
    else:
        section = [
            (294, -35, old), (302, -53, enamel), (304, -76, copper),
            (314, -85, tar), (333, -85, gunmetal), (338, -82, enamel),
            (386, -82, old), (389, -85, brass), (393, -85, old),
            (396, -82, enamel), (404, -82, copper), (409, -77, tar),
            (409, -68, tar), (313, -68, enamel), (313, 68, tar),
            (412, 68, old), (412, 78, copper), (408, 83, old),
            (400, 86, oxide), (394, 86, old), (390, 82, copper),
            (346, 82, old), (341, 86, brass), (331, 86, gunmetal),
            (325, 84, tar), (322, 92, copper), (318, 96, brass),
            (303, 96, old), (295, 89, old), (293, 65, enamel),
            (296, -12, tar), (292, -14, tar), (292, -27, gunmetal),
        ]
    ring(parent, "Hull flange and sleeve", section, (48, 32, 16)[level])
    if level == 2:
        return
    if not level:
        ring(parent, "Opening sash",
             [(292, -86, enamel), (292, -102, brass), (296, -108, bright),
              (300, -111, brass), (306, -111, copper), (309, -109, old),
              (315, -109, copper), (319, -111, bright), (324, -111, brass),
              (329, -107, brass), (332, -100, copper), (332, -92, old),
              (329, -86, tar), (304, -83, enamel)], 48)
        ring(parent, "Drip hood",
             [(391, 84, old), (414, 79, copper), (419, 91, old),
              (422, 122, copper), (419, 129, brass), (410, 129, oxide),
              (404, 123, old), (409, 118, old), (404, 93, old)],
             24, hood=True)
    else:
        ring(parent, "Drip hood",
             [(392, 80, old), (418, 80, copper), (419, 124, brass),
              (403, 124, old)], 12, hood=True)
    bolt_circle(parent, level)
    hinge(parent, level)
    for angle, turn in ((60, .12), (-30, -.31), (-120, .25)):
        lock(parent, angle, turn, level)


def port():
    for level, suffix in enumerate(("", "_mid", "_far")):
        scuttle(group("Ship window" + suffix, "port" + suffix, level), level)
    assembly("Pane centre", scene.collection, V((-.5, 3.32, 1.81)),
             point="glass")


def timber(name, rgb, roughness):
    grain = material(name, rgb, roughness=roughness)
    grain["moppe_named_paint"] = True
    return grain


ash = (timber("seat", (.838, .658, .462), .591),
       timber("rack", (.697, .489, .298), .636),
       timber("slat", (.778, .586, .379), .538))
post = timber("leg", (.526, .309, .182), .66)
crossbar = timber("bearer", (.609, .392, .229), .611)
birch = material("Birch peg", (.781, .604, .425), roughness=.571)
cream = cloth("Waffle linen", (.939, .910, .845), .32)
waffle = cloth("Waffle dimples", (.913, .887, .819), .284)
towelling = cloth("Deep hem", (.824, .763, .658), .25)
navy = cloth("Baltic piping", (.101, .19, .301), .068)


def shoe_rack(parent, level):
    # The lower shelf accepts muddy boots. The 455 mm seat and shelf stay
    # inside the existing 1750 by 430 mm lobby collider.
    def board(name, centre, span, ink):
        casting(parent, name, V(centre), span, ink, (RIGHT, UP, FORWARD),
                0 if level else .004)

    if level == 2:
        board("Seat", (2.99, .417, -1.44), (890, 76, 410), ash[2])
        for x, h in ((2.61, 190), (3.375, 190), (4.231, 82)):
            board("Trestle", (x, h * .001, -1.44), (66, h * 2, 352), post)
        board("Shelf", (3.86, .203, -1.44), (854, 82, 410), ash[1])
        return
    for i, x in enumerate((2.61, 3.375, 4.231)):
        height = 406 if i < 2 else 198
        for sign in (-1, 1):
            board("Leg", (x, height * .0005, -1.44 + sign * .149),
                  (54, height, 54), post)
        board("Bearer", (x, (height - 1) * .001, -1.44),
              (65, 40 if i < 2 else 38, 389), crossbar)
        if i == 1:
            board("Housed bearer", (x + .057, .197, -1.44),
                  (62, 38, 389), crossbar)
    for i in range(4):
        z = -1.599 + i * .106
        board("Seat slat", (2.988, .44, z), (874, 30, 94), ash[i % 3])
        board("Boot slat", (3.866, .23, z), (854, 28, 94), ash[(i + 1) % 3])
    if level:
        return
    for i in range(3):
        board("Lower slat", (2.991, .117, -1.55 + i * .11),
              (700, 22, 99), ash[1])
    for x in (2.64, 3.344):
        board("Rail", (x, .092, -1.44), (25, 30, 363), crossbar)
    board("Back stretcher", (3.8, .15, -1.589), (837, 42, 27), ash[1])
    for i, x in enumerate((2.61, 3.375, 4.231)):
        for y in (.057, .328 if i < 2 else .149):
            disc(parent, "Dowel", V((x, y, -1.264)), FORWARD, RIGHT,
                 [(-2, 8), (2, 7)], birch, sides=8)


def courses(parent, name, rows, ink, split=64):
    """Horizontal courses from the bottom up, starting on the lake side.
    Fan the ends into the cloth instead of drawing a chord across folds.
    """
    skin = ClothMesh()
    strips = [[skin.point(q) for q in row] for row in rows]
    n = len(strips[0])
    for j, (a, b) in enumerate(zip(strips, strips[1:])):
        for i in range(n):
            skin.face([a[i - 1], a[i], b[i], b[i - 1]], ink(i, j))
    for j, edge in ((0, strips[0][::-1]), (-1, strips[-1])):
        c = skin.point(sum(rows[j], V((0, 0, 0))) / n)
        for i in range(n):
            skin.face([edge[i - 1], edge[i], c], ink(i, j))
    obj = put(parent, name, skin.cage, skin.paints)
    obj.data.set_sharp_from_angle(angle=radians(split))
    return obj


def wick(parent, name, points, width, depth, ink, *, ref=RIGHT, sides=6):
    shape = loft([(p, width, depth) for p in points], ref, sides=sides)
    obj = put(parent, name, shape, ink)
    obj.data.polygons[-1].use_smooth = False
    obj.data.polygons[-2].use_smooth = False
    return obj


def robe(parent, level):
    # A robe on a peg gathers towards the neck. Below the sash, gravity
    # pulls the hem down in a few broad uninterrupted pleats.
    centre = V((3.766, 0, -1.56))
    count = (48, 20, 10)[level]
    angles = [i * tau / count for i in range(count)]
    hem = .600
    loop = 1.834
    waist = 1.209
    depth = (.0041, 0, 0)[level]
    if level == 2:
        heights = [hem, .667, waist, 1.582, loop]
    elif level == 1:
        heights = [hem, .634, .650, .947, 1.17, 1.223, 1.33, 1.409, 1.524,
                   1.644, 1.724, loop]
    else:
        heights = [hem, .61, .626, .634, .647] + [
            .657 + i * .028 for i in range(42)] + [loop]

    def opening(y):
        return 1.43 * ease(1.145, 1.847, y) - .434 + .04 * sin(11 * y)

    def at(a, y, rise=0):
        s, c = sin(a), cos(a)
        gather = ease(1.605, 1.867, y)
        flare = ease(1.23, .62, y)
        tuck = exp(-((y - waist) / .084)**2)
        small = a + .1 * sin(4.5 * y - 2 * a) + .27 * sin(y * 3)
        flute = (.016 * cos(7 * small) + .008 * sin(12 * a + y * 5)
                 + .006 * sin(3 * a + 1.1 * y))
        weave = depth * cos(24 * a) * cos(pi * (y - .657) / .028)
        fold = (.006 * sin(y * 29 + 2.5 * a) * (1 - flare) + flute + weave)
        # Creases run out from the draw of the waist across the ribs.
        fold += .011 * cos(4 * a + y * 24) * exp(-((y - 1.407) / .161)**2)
        fold += .008 * sin(y * 14 + 4 * a) * ease(1.34, 1.56, y)
        fold *= (1 - gather) * (1 - .63 * tuck)
        r = .157 + .043 * flare - .032 * tuck - .103 * gather
        d = .096 + .012 * flare - .026 * tuck - .056 * gather
        throat = opening(y) - abs((a + pi) % tau - pi)
        hollow = ease(.04, .39, throat)
        fold -= min(.045, d * .57) * hollow
        y -= hollow * ease(1.701, loop, y) * .023
        x = (r + fold + rise) * s + .011 * sin(y * 4.9)
        z = (d + fold + rise) * c + .012 * cos(y * 5.2)
        y += ease(1.136, .589, y) * (.034 * sin(3 * a + .15) + .029 * s)
        y += ease(1.619, loop, y) * .017 * c
        return centre + V((x, y, z))

    def fabric(i, j):
        if j == -1:
            return towelling
        if heights[j] < .652:
            return navy if .632 <= heights[j] < .642 else towelling
        a = abs((angles[i] - pi / count + pi) % tau - pi)
        if a < opening(heights[j]) - .034:
            return towelling
        return waffle if not level and i % 2 and j % 2 else cream

    rows = [[at(a, y) for a in angles] for y in heights]
    courses(parent, "Waffle robe", rows, fabric)
    for sign in (-1, 1):
        sleeve(parent, centre, sign, level)

    if level == 2:
        casting(parent, "Distant peg", V((centre.x, 1.934, -1.618)),
                (49, 39, 224), birch, (RIGHT, UP, FORWARD), 0)
        casting(parent, "Distant loop", centre + UP * 1.881,
                (28, 146, 19), navy, (RIGHT, UP, FORWARD), 0)
        return
    if not level:
        pocket(parent, at)
    # Lapels meet just above the belt. The overlap continues to the hem.
    for sign in (-1, 1):
        path = [y for y in heights if sign == 1 or y > 1.39]
        # Sew the braid directly into the rollover so it cannot disappear
        # inside a crease when the collar doubles back at the neck.
        profile = [(-33, -7), (-32, 13), (-21, 20), (-11, 22), (12, 22),
                   (21, 20), (32, 14), (33, -7), (0, -16)]
        rows = []
        for y in path:
            a = opening(y) * sign
            rise = .012 if sign == 1 else .002
            rise -= .020 * exp(-((y - waist) / .044)**2)
            c = at(a, y, rise)
            out = RIGHT * sin(a) + FORWARD * cos(a)
            along = RIGHT * cos(a) - FORWARD * sin(a)
            rows.append([c + .001 * (x * along + z * out) for x, z in profile])
        ink = 3 if sign == 1 else 5
        courses(parent, "Shawl lapel", rows,
                lambda i, j: navy if i == ink else bone)

    # A fifth, permanent peg. Keep the pack hooks on the other wall free.
    pin = V((centre.x, 1.905, -1.733))
    axis = (FORWARD + .258 * UP).normalized()
    disc(parent, "Rose", pin, FORWARD, RIGHT,
         [(0, 53), (13, 53), (22, 48)], old, sides=14)
    disc(parent, "Turned peg", pin, axis, RIGHT,
         [(14, 29), (36, 27), (48, 18), (198, 17), (213, 23),
          (224, 25), (233, 21)], birch, sides=10)
    if not level:
        disc(parent, "Peg cap", pin, axis, RIGHT,
             [(231, 15), (235, 13)], brass, sides=10)
        for x in (-.039, .039):
            disc(parent, "Peg screw", pin + x * RIGHT, FORWARD, UP,
                 [(20, 5), (24, 5)], old, sides=6)
    arch = [(-.037, 1.804), (-.027, 1.927), (-.023, 1.954), (-.014, 1.971),
            (0, 1.972), (.014, 1.97), (.023, 1.954), (.028, 1.93),
            (.035, 1.801)]
    loop_path = [centre + V((x, y, .002 - .026 * ease(1.89, 1.8, y)))
                 for x, y in arch]
    wick(parent, "Hanging loop", loop_path, .011, .005, navy, ref=FORWARD)
    sash(parent, centre, at, angles, waist, level)


def pocket(parent, at):
    # A patch pocket follows the same pleats below the waist. Only the
    # mouth stands away. Turn and stitch the navy top binding under.
    angles = [1.045 - .115 * i for i in range(8)]
    levels = (.799, .821, .854, .893, .925, .949, .960, .971, .978)
    patch = ClothMesh()

    def front(a, y):
        t = (a - .64) / .404
        h = y + .02 * t + .022 * t**4 * ease(.866, .799, y)
        return at(a, h, .009 + .016 * ease(.815, .971, y))

    outer = patch.cut(angles, levels, front,
                      lambda a, y: navy if y == .971 else cream)

    def back(a, y):
        return front(a, y) - .014 * V((sin(a), 0, cos(a)))
    inner = patch.cut(angles, levels, back, lambda a, y: towelling, True)
    patch.join(patch.rim(outer), patch.rim(inner), bone)
    patch.keep(parent, "Patch pocket")


def sleeve(parent, centre, sign, level):
    # Elbows sag closer to the body. Stagger cuffs and pull one forward.
    phase = sign * .5
    bottom = .947 + .027 * sign
    sides = (16, 10, 6)[level]

    def ring_at(y, offset=0):
        t = (y - bottom) / (1.746 - bottom)
        cap = ease(.808, 1.06, t)
        x = sign * (.215 - .045 * t - .090 * cap) + .008 * sin(7 * y)
        x += .015 * sin(5 * y + phase) + .009 * sin(7 * y + .5)
        z = .054 - .075 * t + .017 * sin(y * 10 + phase)
        cuff = ease(.17, .086, t)
        width = .058 + .009 * t - .035 * cap + .012 * cuff + offset
        sleeve = centre + V((x, y, z))
        row = []
        for i in range(sides):
            a = i * tau / sides
            u, v = sin(a), cos(a)
            ripple = sin(5 * a + phase + 1.27 * t) + .5 * sin(8 * a - t)
            elbow = sin(42 * y + 3 * a) * exp(-((t - .56) / .23)**2)
            r = width + .007 * ripple + .01 * elbow
            slope = (-.031 * sign * u + .018 * v) * (1 - .93 * cap)
            row.append(sleeve + V((.86 * r * u, slope, r * v)))
        return row

    edge = ([0, .009, .029, .04, .066, .081, .093],
            [0, .028, .047], [0, .035])[level]
    rows = [ring_at(bottom + y) for y in edge]
    if not level:
        rows[:0] = [ring_at(bottom + .043, -.023),
                    ring_at(bottom + .004, -.012)]
    count = (13, 5, 2)[level]
    rows.extend(ring_at(bottom + .094 + (1.751 - bottom - .094) * i / count)
                for i in range(count + 1))

    def cuff(i, j):
        if j == -1:
            return cream
        if level:
            return navy if j == (1 if level == 1 else 0) else cream
        if j < 8:
            return (navy, towelling, navy, bone, navy, bone, bone, navy)[j]
        return waffle if i % 2 and j % 2 else cream
    courses(parent, "Hanging sleeve", rows, cuff)


def sash(parent, centre, at, angles, waist, level):
    # The belt pinches cloth all around the waist. The free ends twist
    # in opposite directions and hang unequal distances from the knot.
    def belt(a, y):
        p = at(a, waist + y, .023)
        p.y += .011 * sin(a + .4)
        return p

    course = [-.034, -.026, .025, .032] if not level else [-.038, .034]
    colours = (navy, bone, navy) if not level else (towelling,)
    courses(parent, "Sash", [[belt(a, y) for a in angles] for y in course],
            lambda i, j: colours[j])
    cross = centre + V((-.018, waist, .13))
    for sign in (-1, 1):
        tip = .292 + sign * .068
        n = 9 if not level else 4
        points = []
        for i in range(n):
            u = i / (n - 1)
            x = sign * (.012 + .053 * u) - .014 * sin(u * 6 + sign)
            points.append(cross + V((x, -u * tip, .014 * sin(1 + u * 6))))
        section = [(-26, -.006), (-27, .003), (-20, .007), (-13, .009),
                   (13, .009), (20, .007), (27, .003), (26, -.006)]
        rows = [[p + V((x * .001, 0, z)) for x, z in section]
                for p in reversed(points)]
        courses(parent, "Bound belt end", rows,
                lambda i, j: navy if i == (3 if sign < 0 else 5) else cream)
    # Fold one band over the other. The ends come out at different angles.
    for sign in (-1, 1):
        folds = [(-.079, .008, -.055), (-.056, .019, -.027),
                 (-.039, .030, -.009), (-.015, .034, .012), (.012, .015, .019),
                 (.025, -.009, .013), (.029, -.033, .003)]
        path = [cross + V((x * sign, y * sign, z + .009 * sign))
                for x, y, z in folds]
        wick(parent, "Tied sash", path, .018, .024, bone, ref=FORWARD)
        if not level:
            wick(parent, "Tail piping", [p + .016 * FORWARD for p in path],
                 .003, .003, navy, ref=FORWARD, sides=5)


sole = material("Soot rubber", (.115, .101, .088), roughness=.921)
rand = material("Abraded toe", (.225, .185, .156), roughness=.728)
wax = material("Oiled leather", (.423, .199, .101), roughness=.461)
suede = material("Russet suede", (.535, .287, .155), roughness=.687)
wear = material("Scuffed hide", (.588, .332, .19), roughness=.81)
buff = material("Bruised rand", (.27, .222, .19), roughness=.79)
sewn = material("Frayed linen thread", (.652, .41, .201), roughness=.84)
heel = material("Dark gusset", (.255, .129, .086), roughness=.477)
stitch = material("Oiled welt", (.701, .46, .23), roughness=.594)
lace = cloth("Waxed lace", (.838, .55, .243), .082)
tongue = cloth("Red tape", (.636, .204, .113), .16)


def boot(parent, hand, level):
    # A bent toe spring, narrow arch and turned heel on a right or left last.
    turn = radians(hand * 10 + 3)
    across = RIGHT * cos(turn) - FORWARD * sin(turn)
    ahead = RIGHT * sin(turn) + FORWARD * cos(turn)
    origin = V((3.832 + hand * .116, .244, -1.44 + hand * .017))
    count = (24, 12, 8)[level]
    angles = [tau * i / count for i in range(count)]

    def at(x, y, z):
        return origin + across * x + UP * y + ahead * z

    def last(a, y, front, back, width, shift=0):
        s, c = sin(a), cos(a)
        u = s / max(.45, abs(s)**.15)
        v = c / max(.48, abs(c)**.14)
        z = (front + back + v * (front - back)) / 2
        foot = ease(.116, .057, y)
        arch = .147 * exp(-((z + .046) / .053)**2)
        arch += .115 * ease(-.05, -.126, z)
        x = width * u * (1 - foot * arch)
        x += .007 * hand * (1 - u**2) * ease(.113, .154, z)
        x += shift * sin(3 * a + hand)
        h = y + .015 * ease(.079, .163, z) * ease(.103, .052, y)
        z += shift * cos(2 * a + hand)
        return at(x, h, z)

    # Each course gives its height, toe, heel and half width in millimetres.
    # Roll the padded collar under, leaving an actual open, sunken throat.
    upper = [(0 if level else 8, 151, -143, 67, sole),
             (19, 155, -147, 70, sole),
             (28, 155, -146, 70, rand), (32, 154, -146, 69, stitch),
             (36, 152, -145, 68, heel), (39, 148, -143, 66, wax),
             (56, 144, -142, 63, suede), (72, 131, -140, 62, suede),
             (82, 112, -138, 59, wax), (91, 65, -137, 55, heel),
             (106, 28, -136, 49, heel), (119, 17, -134, 51, heel),
             (136, 10, -137, 54, suede), (148, 8, -144, 52, suede),
             (165, 6, -142, 57, wax), (177, 6, -143, 57, heel),
             (193, 5, -145, 59, heel), (201, 2, -143, 57, heel),
             (205, -2, -137, 50, sole), (202, -9, -132, 44, sole),
             (181, -14, -129, 42, sole), (122, -24, -109, 29, sole)]
    if level == 2:
        upper = [upper[i] for i in (0, 5, 7, 11, 17)]
    elif level == 1:
        upper = [upper[i] for i in (0, 2, 4, 6, 8, 10, 13, 16, 18, 19, 21)]

    def edge(a, h, f, b, w, _):
        crease = .0032 * sin(h * .16) if 49 < h < 171 else 0
        # The crease at the instep and the droop of the open cuff differ.
        if 110 < h < 166:
            crease += .0011 * sin(7 * a + hand)
        h += 5 * ease(87, 130, h) * sin(2 * a + hand * .79)
        dip = 16 * ease(142, 187, h) * (sin(a)**2 + .4 * cos(a))
        return last(a, (h - dip) / 1000, f / 1000, b / 1000, w / 1000,
                    crease)

    def skin(i, j):
        if j == -1:
            return sole
        h, _, _, _, colour = upper[j]
        front = cos(angles[i] - pi / count)
        if 35 < h < 80 and front > .60:
            # Burnishing on the toe, with leather exposed above the rand.
            if h == 72:
                return wear if front < .88 else suede
            if h == 56 and sin(2 * angles[i] + hand) > .3:
                return buff
            return rand
        if not level and 47 < h < 85 and front > .31:
            return wear if (i + j + hand) % 4 == 0 else suede
        if 90 < h < 168 and abs(front) < .44:
            return wax if h < 110 else suede
        return colour

    rows = [[edge(a, *row) for a in angles] for row in upper]
    courses(parent, "Walking boot", rows, skin, split=51)
    if level == 2:
        return
    if not level:
        blocks = []
        for j in range(7):
            z = -.12 + j * .035
            for sign in (-1, 1):
                blocks.append(slab(at(sign * .023, .005, z),
                                   (.021, .005, .012), (across, UP, ahead)))
        put(parent, "Sole lugs", merge(*blocks), sole, smooth=False)

        # A waxed thread follows the leather seam around the toe. Bring
        # the two heel-counter seams up just behind the ankle hinge.
        welt = [edge(i * tau / count, *upper[7]) + UP * .0014
                for i in range(-4, 5)]
        wick(parent, "Toe seam", welt, .0014, .0016, heel, ref=UP, sides=5)
        for side in (-1, 1):
            stitches = []
            sidewall = [edge(side * (1.45 + .072 * i), *upper[i])
                        + across * (side * .0008) for i in range(5, 16)]
            for a, b in zip(sidewall, sidewall[1:]):
                stitches.append(tube([a.lerp(b, .14), a.lerp(b, .86)],
                                     .00135, ref=across, sides=4))
            put(parent, "Counter stitching", merge(*stitches), sewn)

    # A free tongue and two side pieces pulled apart when the knots loosen.
    rise = [(.082, .076, .023), (.093, .057, .028), (.111, .036, .031),
            (.15, .026, .035), (.191, .032, .036), (.212, .041, .032)]
    flap = [at(.003 * hand + .008 * hand * ease(.14, .21, y),
               y, z + .009 * hand * ease(.152, .212, y))
            for y, z, _ in rise]
    profile = loft([(p, r[2], .011) for p, r in zip(flap, rise)],
                   across, sides=8 if not level else 5)
    put(parent, "Padded tongue", profile, heel)
    wick(parent, "Strip of tape", [p + .009 * ahead for p in flap[2:]],
         .009, .004, tongue, ref=across, sides=4)
    if level:
        for i in (-1, 1):
            lace_path = [at(-.04, .102 + .011 * i, .059), at(0, .109, .069),
                         at(.04, .102 - .011 * i, .059)]
            wick(parent, "Laces", lace_path, .004, .004, lace, ref=UP, sides=4)
        return
    loop = [at(0, y, z) for y, z in
            ((.151, -.138), (.191, -.151), (.214, -.148), (.221, -.139),
             (.219, -.124), (.205, -.12), (.179, -.126))]
    wick(parent, "Heel pull", loop, .011, .004, tongue, ref=across)
    holes = []
    for side in (-1, 1):
        centres = [at(side * x, y, z) for x, y, z in
                   ((.028, .077, .081), (.034, .094, .061),
                    (.036, .115, .032), (.04, .134, .017),
                    (.042, .158, .016), (.043, .18, .018))]
        wick(parent, "Facing", centres, .014, .014, wax, ref=across)
        normal = (.82 * ahead + side * .56 * across).normalized()
        eyes = [p + .013 * normal for p in centres[1:]]
        eyelets = [torus(p, normal, UP, .0055, (.0019, .0024), 8, 4)
                   for p in eyes]
        put(parent, "Brass eyelets", merge(*eyelets), brass)
        # Dark punches stay visible even when the laces are out.
        for p in eyes[2:]:
            disc(parent, "Punch", p, normal, UP, [(-2, 4), (1, 4)],
                 sole, sides=6)
        holes.append(eyes)
        tip = at((.082 + hand * .007) * side, .004, .031 + .084 * hand * side)
        loose = [eyes[1], eyes[1] + .011 * ahead + .003 * UP,
                 at(side * .056, .112, .064), at(side * .072, .097, .065),
                 at(side * .079, .066, .056),
                 at(side * .081, .028, .038),
                 at(side * .084, .011, .037 + .008 * hand * side),
                 at(side * .088, .004, .036 + .018 * hand * side),
                 at(side * .094, .004, .036 + .042 * hand * side), tip]
        wick(parent, "Untied lace", loose, .0027, .0027, lace,
             ref=across, sides=5)
        wick(parent, "Aglet", [tip, tip + hand * side * .009 * ahead],
             .003, .003, old, ref=UP, sides=5)
    for i, j in ((0, 0), (0, 1), (1, 0)):
        a, b = holes[0][i], holes[1][j]
        mid = at(0, .107 + (i + j) * .013, .075 - (i + j) * .012)
        wick(parent, "Lace", [a, mid + ahead * (.004 * i), b], .0024,
             .0024, lace, ref=UP, sides=5)


heather = cloth("Dappled wool", (.725, .689, .623), .49)
wool = cloth("Undyed wool", (.757, .734, .661), .48)
red_wool = cloth("Red rib", (.651, .198, .168), .38)


def stocking(parent, hand, level):
    # After the walk. The cuffs still lie on the seat, the toes droop
    # over the edge toward the boot shelf. One sock has slipped farther.
    if level == 2:
        return
    row = [(3.126, .481, 0, 40, 20, navy),
           (3.119, .48, 0, 47, 22, heather),
           (3.116, .481, 0, 55, 24, cream),
           (3.13, .484, 0, 59, 27, cream),
           (3.16, .48, 0, 58, 24, red_wool),
           (3.169, .478, 0, 57, 22, cream),
           (3.181, .479, 0, 56, 23, red_wool),
           (3.19, .478, 0, 56, 22, cream),
           (3.206, .475, 0, 54, 19, heather),
           (3.228, .472, 0, 48, 16, wool),
           (3.249, .479, 0, 46, 22, heather),
           (3.275, .475, 0, 44, 19, wool),
           (3.33, .475, 0, 42, 19, wool),
           (3.374, .478, 0, 45, 22, wool),
           (3.409, .478, 0, 51, 22, wool),
           (3.434, .474, 26, 54, 26, wool),
           (3.452, .456, 58, 53, 26, heather),
           (3.454, .431, 82, 50, 20, wool),
           (3.448, .404, 90, 47, 19, wool),
           (3.448, .371, 90, 48, 19, wool),
           (3.45, .35, 90, 51, 19, red_wool),
           (3.456, .326, 90, 48, 18, red_wool),
           (3.458, .306, 90, 39, 14, red_wool),
           (3.463, .296, 90, 24, 11, red_wool)]
    if level:
        row = [row[i] for i in (2, 4, 6, 8, 12, 14, 16, 20, 23)]
    sides = 8 if level else 20

    def loop(j, x, y, angle, width, thickness, _):
        front = hand > 0
        angle = radians(angle)
        centre = -1.438 + hand * .078
        centre += .013 * sin(13 * x + hand * 1.52)
        centre += .019 * ease(.458, .326, y) * hand
        if not front:
            x -= .061 * ease(3.399, 3.285, x)
            y += .046 * ease(.461, .30, y)
            x += .025 * ease(.431, .314, y)
        normal = -UP * cos(angle) - RIGHT * sin(angle)
        ring = []
        for i in range(sides):
            a = tau * i / sides
            rib = .002 * (-1)**i if 3 <= j <= 9 and not level else 0
            depth = thickness * .001 + rib
            # A heel patch and a bunched toe.
            if 13 <= j <= 16 and cos(a) < 0:
                depth += .027 * cos(a)**2 * sin((j - 12) * pi / 5)
            if j > 7 and cos(a) < 0:
                fold = .006 * sin(4 * a + j * 2.4 + hand)
                depth += fold * ease(.424, .497, y)
            p = V((x, y, centre)) + normal * (cos(a) * depth)
            if j > 16:
                p.y += .008 * hand * sin(a)
            ring.append(p - FORWARD * (width * .001 * sin(a)))
        return ring

    def colour(i, j):
        if not level and 13 <= j <= 16 and (
                cos((i - .5) * tau / sides) < -.18 - .25 * abs(j - 14.5)):
            return red_wool
        base = row[j][-1]
        if level or base not in (wool, heather):
            return base
        return heather if (3 * i + j) % 5 == 0 else wool

    courses(parent, "Rag wool", [loop(i, *t) for i, t in enumerate(row)],
            colour, split=58)


def dry_room():
    for level, suffix in enumerate(("", "_mid", "_far")):
        rack = group("Washroom" + suffix, "dry_gear" + suffix, level + 2)
        shoe_rack(rack, level)
        robe(rack, level)
        for hand in (-1, 1):
            boot(rack, hand, level)
            stocking(rack, hand, level)


bedding()
port()
dry_room()
bpy.context.preferences.filepaths.save_version = 0
bpy.ops.wm.save_as_mainfile(
    filepath=str(ROOT / "models/bastu_loft.blend"), compress=True)
