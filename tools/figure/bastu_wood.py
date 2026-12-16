"""Birch for the lakeside sauna. A piece is local to its rack slot.

Generate with Blender -b --factory-startup --python tools/figure/bastu_wood.py
then export models/bastu_wood.blend with export_model.py -- bastu_wood_model.
+Z down the fibres, Y up. Round origins on the pith line, split origins on
the supporting face. The separation on the workbench is for Blender only.
"""

from math import cos, exp, sin, pi
from pathlib import Path
from random import Random
import sys

import bpy

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path.insert(0, str(HERE))
from shapes import (
    Cage, V, FORWARD, RIGHT, UP, assembly, loft, material, part,
    slab, tube,
)

bpy.ops.wm.read_factory_settings(use_empty=True)
coll = bpy.context.scene.collection


def paint(name, colour):
    return material(name, colour, roughness=.87)


chalk = paint("Birch | chalk", (.763, .753, .707))
silver = paint("Birch | silver", (.871, .868, .82))
lichen = paint("Birch | lichen", (.626, .622, .558))
curl = paint("Birch | paper curl", (.948, .908, .811))
ochre = paint("Birch | inner bark", (.607, .392, .229))
bruise = paint("Birch | lenticel", (.295, .234, .203))
scar = paint("Birch | branch scar", (.155, .116, .106))
basal = paint("Birch | last winter", (.416, .312, .231))
sap = paint("Birch | sapwood", (.898, .749, .545))
straw = paint("Birch | new wood", (.955, .826, .612))
growth = paint("Birch | latewood", (.749, .502, .296))
knot = paint("Birch | old heart", (.736, .514, .341))
pith = paint("Birch | heart", (.796, .587, .376))
flesh = paint("Birch | amber", (.831, .645, .455))
fibre = paint("Birch | torn fibre", (.969, .875, .686))
coal = paint("Char | checking", (.07, .049, .041))
char = paint("Char | scorched", (.187, .143, .127))
clinker = paint("Char | clinker", (.243, .187, .161))
ash = paint("Char | ash", (.391, .371, .349))

# Reuse the cabin's two fine relief maps in the game. Keep them separate
# from the smooth birch paper, torn lips and coal flecks.
for mat, name in [(chalk, "chalk"), (silver, "silver"), (lichen, "lichen"),
                  (fibre, "fibre"), (straw, "straw"), (flesh, "flesh"),
                  (sap, "sap"), (pith, "pith"), (knot, "knot")]:
    mat.name = name
    mat["moppe_named_paint"] = True


class Billet:
    """One closed skin, including the peeling lips and the end checks."""

    def __init__(self, mesh, number, at, split=False, black=False, far=False):
        self.body = Cage()
        self.paints = []
        self.rng = Random(number)
        self.split = split
        self.black = black
        self.far = far
        self.rise = 87 if black else 88
        self.width = 64 if split else 84
        self.cut = -1 if number % 2 else 1
        self.number = number
        self.sides = 8 if far else (20 if split else 16)
        self.pith_x = self.rng.uniform(-16, 16)
        self.pith_y = 0 if split else self.rng.uniform(-14, 14)
        self.phase = self.rng.uniform(0, 6)
        self.turns()
        self.shell()
        self.finish(mesh, at)

    def point(self, x, y, z):
        x_limit = 66 if self.split else 89
        x = max(-x_limit, min(x_limit, x))
        y = max(0 if self.split else -88, min(self.rise, y))
        self.body.verts.append(V((x, y, z)) * .001)
        return len(self.body.verts) - 1

    def face(self, ids, mat, smooth=False):
        self.body.faces.append(ids)
        self.paints.append((mat, smooth))

    def turns(self):
        # Paired narrow rays let two seasoning checks run through the
        # growth bands. A check on one end needn't go through to the other.
        n = self.sides // 2 if self.split else self.sides
        self.angles = []
        self.check = {}
        sectors = [i for i in range(n) if i % (self.sides // 4) and i < n - 1]
        cuts = [] if self.far else self.rng.sample(sectors, 2)
        for i in range(n + int(self.split)):
            off_axis = i % (self.sides // 4)
            skew = self.rng.uniform(-.046, .046) if off_axis else 0
            a = i * 2 * pi / self.sides + skew
            self.angles.append(a)
            if i in cuts:
                self.check[len(self.angles) - 1] = -1 if i == cuts[0] else 1
                self.angles.append(a + self.rng.uniform(.032, .075))
        self.n = len(self.angles) - int(self.split)

    def section(self, z):
        edge = abs(z) == 190
        ring = []
        for i, a in enumerate(self.angles):
            # Stagger the seam down the length rather than repeating an
            # identical profile from one sawn end to the other.
            if abs(sin(a) * cos(a)) > .01:
                a += .099 * sin(z * .032 + a * 2.4 + self.phase)
            # Preserve the load-bearing line along the crown and the flat
            # contact on cleft pieces, let the sides wander independently.
            rough = 4.1 * sin(3 * a + self.phase) + .012 * z
            rough += 2.1 * cos(5 * a - self.phase + .01 * z)
            rough += self.rng.uniform(-1.6, 1.6)
            chip = edge and self.check.get(i, 0) * z > 0
            if chip:
                rough -= 9 + 2 * cos(a * self.number)
            x = (self.width + rough) * cos(a)
            y = (self.rise + rough) * sin(a)
            if abs(cos(a)) < .001:
                x, y = 0, self.rise * sin(a)
            if abs(sin(a)) < .001:
                y = 0
                if self.split and not self.black and self.cut * x > 0:
                    # An oblique axe split leaves a flat sapwood shoulder
                    # along one side. Expose fibres, not a perfect half.
                    x = self.cut * (39 + 6 * cos(z * .009 + self.phase))
            end = self.rng.uniform(-3, 3) if edge else self.rng.uniform(-5, 5)
            if edge:
                end += 1.9 * sin(a + z * .011 + self.phase)
                if chip:
                    end -= 11 * self.check[i]
            ring.append(self.point(x, y, z + end))
        return ring

    def inset(self, ids, uv, lift, mat):
        # Draw tapering slits across the grain. One curled edge casts a
        # tiny shadow down onto the lenticel or cinnamon underbark.
        a, b, c, d = [self.body.verts[i] * 1000 for i in ids]
        out = (b - a).cross(d - a).normalized()
        rim = []
        for (u, v), h in zip(uv, lift):
            p = a.lerp(b, u).lerp(d.lerp(c, u), v) + h * out
            rim.append(self.point(*p))
        for i in range(4):
            self.face([ids[i - 1], ids[i], rim[i], rim[i - 1]], mat, True)
        return rim

    def paper(self, quad, mat):
        # A strip of bark still attached along one edge. Sweep the narrow
        # root across the surface and curl the tip back, exposing the ochre
        # underside against a light rim. Both sides have real thickness.
        strip = self.inset(quad, [(.17, .14), (.24, .14), (.24, .83),
                                  (.17, .83)], [0, 0, 0, 0], mat)
        a, b, c, d = [self.body.verts[i] * 1000 for i in quad]

        def tip(u, v, h, angle, side):
            left, right = a.lerp(d, v), b.lerp(c, v)
            along = right - left
            out = along.cross(d - a).normalized()
            edge = along.normalized() * cos(angle) - out * sin(angle)
            return self.point(*(left.lerp(right, u) + h * out + side * edge))

        for u, h, angle in [(.29, 3.1, .84), (.55, 5.3, 1.12),
                            (.70, 8.3, .41), (.67, 10.1, -.92),
                            (.56, 10.9, -1.37)]:
            ring = [tip(u, v, h, angle, side)
                    for v, side in ((.14, -.41), (.14, .41),
                                    (.83, .41), (.83, -.41))]
            for k, colour in enumerate((curl, basal, ochre, curl)):
                self.face([strip[k - 1], strip[k], ring[k], ring[k - 1]],
                          colour)
            strip = ring
        self.face(strip, curl)

    def bark(self, quad, i, j):
        r = self.rng
        if self.far:
            self.face(quad, char if self.black else chalk, True)
            return
        if self.black:
            mat = r.choice([char, clinker, char, char])
            if i in self.check:
                mat = coal
            if i in self.check or r.random() < .68:
                self.face(quad, mat, True)
            else:
                t = .16 + .08 * sin(i * 7 + j * 2)
                lip = self.inset(quad, [(.12, t), (.87, .14),
                                        (.74, .49 + t), (.19, .68)],
                                 [.2, .4, .45, .6], char)
                self.face(lip, ash if i % 3 == 0 else clinker)
            return
        if self.split and i == (0 if self.cut > 0 else self.n - 1):
            self.face(quad, straw if j % 3 else sap)
            return
        # The old part of a birch trunk has charcoal seams running beside
        # the silver skin, interrupted by torn scabs of paper.
        mature = self.number in (2, 5)
        mat = r.choice([chalk, chalk, silver, silver, chalk, lichen])
        if (j, i) == self.peel:
            self.paper(quad, mat)
            return
        if i in self.check:
            old = r.choice([basal, scar, bruise, chalk])
            self.face(quad, old if mature and j % 3 == 2 else lichen, True)
            return
        if (j, i) == self.knot:
            eye = self.inset(quad, [(.09, .27), (.76, .12), (.94, .72),
                                    (.23, .86)], [2, 1, 2, 3], mat)
            pit = self.inset(eye, [(.23, .18), (.86, .32), (.83, .77),
                                   (.21, .71)], [1, 2, 2, 1], basal)
            self.face(pit, scar)
            return
        u = r.random()
        if u < (.45 if mature else .56) or j in (0, self.rows - 1):
            self.face(quad, mat, True)
            return
        if u > .938:
            # Curl a flap back from the stem. The exposed reddish edge
            # follows the scar, beyond it the skin is almost white.
            t = r.uniform(.14, .48)
            uv = [(.08, t), (.94, .17), (.87, .55), (.14, .79)]
            rim = self.inset(quad, uv, [0, 0, 2, 5], mat)
            flap = self.inset(rim, [(.09, .26), (.79, .17), (.76, .60),
                                   (.23, .72)], [-.4, -.4, -1.2, -4.2], curl)
            self.face(flap, r.choice([ochre, bruise, basal]))
            return
        v = r.uniform(.21, .64)
        h = r.uniform(.04, .125 if mature else .086)
        a = r.uniform(.10, .29)
        b = r.uniform(.65, .86)
        uv = [(a, v), (b, v + .03), (b - .06, v + h + .02),
              (a + .12, v + h * 1.26)]
        stain = self.inset(quad, uv, [.1, 0, .28, .40], mat)
        self.face(stain, r.choice([scar, bruise, scar]))

    def sawn(self, perimeter, side):
        # Annual growth meanders around an eccentric heart.
        def cut(ids, mat):
            self.face(ids if side > 0 else ids[::-1], mat)

        core = V((self.pith_x, self.pith_y, side * 191))
        outer = perimeter
        waist = self.rng.uniform(.33, .71)
        core_paint = self.rng.choice([pith, flesh, knot])
        if self.far:
            bands = []
        elif self.black:
            bands = [(.86, coal), (.51, clinker)]
        else:
            bands = [(.932, basal), (.805, straw), (waist, sap),
                     (waist - .039, growth), (.174, flesh)]
        left, right = [outer[-1]], [outer[0]]
        for k, (radius, paint) in enumerate(bands):
            inner = []
            for i, (p, angle) in enumerate(zip(perimeter, self.angles)):
                wiggle = .031 * sin(angle * 4 + self.phase + k * .5)
                point = core.lerp(self.body.verts[p] * 1000, radius + wiggle)
                if side in (self.check.get(i), self.check.get(i - 1)):
                    along = V((-sin(angle), cos(angle), 0))
                    point += along * (1.45 * sin(self.phase + k * 2))
                    if side == self.check.get(i):
                        point.z -= side * (1.5 if k < 2 else .6)
                inner.append(self.point(*point))
            for i in range(self.n):
                j = (i + 1) % len(inner)
                check = self.check.get(i) == side
                mat = paint
                if not self.black and k == 0 and i % 4 == 0:
                    mat = ochre
                if check:
                    mat = coal if self.black else scar
                cut([outer[i], outer[j], inner[j], inner[i]], mat)
            left.append(inner[-1])
            right.append(inner[0])
            outer = inner
        centre = self.point(*core)
        for i in range(self.n):
            j = (i + 1) % len(outer)
            colour = char if self.black else core_paint
            cut([outer[i], outer[j], centre], colour)
        return left + [centre] + right[::-1]

    def cleft(self, spine, front, back):
        # Connect both half discs along a ridged fibrous face. Keep the
        # pith and two supporting spines flush on the iron tray.
        rows = [back]
        count = len(back) // 2
        for ring in spine[1:-1]:
            z = self.body.verts[ring[0]].z * 1000
            # The fibres fan around an old branch and meet again. The
            # yielding side of the cleft tears away in long low ridges.
            branch = exp(-((z - 11 * self.cut) / 58) ** 2)
            row = [ring[-1]]
            for i in range(1, count * 2):
                start = self.body.verts[back[i]]
                end = self.body.verts[front[i]]
                t = (z + 190) / 380
                x = start.lerp(end, t).x * 1000
                offset = 9 * branch * self.cut + 3 * sin(t * 11 + self.phase)
                x += offset * max(0, 1 - (x / 40) ** 2)
                y = (0 if abs(i - count) <= 1
                     else 2.1 + 2 * sin(i * 3))
                row.append(self.point(x, y, z + 2 * sin(i * 2)))
            rows.append(row + [ring[0]])
        rows.append(front)
        for j, (a, b) in enumerate(zip(rows, rows[1:])):
            for i in range(2 * count):
                shade = [straw, sap, fibre, straw, flesh, sap][i % 6]
                if self.black:
                    shade = coal if i % 3 else char
                elif not self.far and j == 3 and i == count - self.cut:
                    shade = growth
                self.face([a[i], a[i + 1], b[i + 1], b[i]], shade)

    def shell(self):
        levels = [-190, -164, -87, -32, 19, 83, 165, 190]
        if self.far:
            levels = [-190, 190]
        self.rows = len(levels) - 1
        spine = [self.section(z) for z in levels]
        sectors = [i for i in range(self.n) if i not in self.check]
        self.knot = (self.rng.randrange(1, 4), self.rng.choice(sectors))
        lip = min(sectors, key=lambda i: abs(self.angles[i] - .61))
        self.peel = (2 + self.number % 3, lip)
        for j, (a, b) in enumerate(zip(spine, spine[1:])):
            for i in range(self.n):
                k = (i + 1) % len(a)
                self.bark([a[i], a[k], b[k], b[i]], i, j)
        front = self.sawn(spine[-1], 1)
        back = self.sawn(spine[0], -1)
        if self.split:
            self.cleft(spine, front, back)

    def finish(self, mesh, at):
        group = assembly(mesh, coll, V(at), mesh=mesh)
        base = self.paints[0][0]
        obj = part(group, mesh + " | skin", self.body, base,
                   levels=0, smooth=False)
        slots = {base: 0}
        for polygon, (colour, smooth) in zip(obj.data.polygons, self.paints):
            if colour not in slots:
                slots[colour] = len(slots)
                obj.data.materials.append(colour)
            polygon.material_index = slots[colour]
            polygon.use_smooth = smooth


Billet("round_a", 1, (-.36, .088, .24))
Billet("round_b", 2, (-.12, .088, .24))
Billet("round_c", 3, (.12, .088, .24))
Billet("round_far", 4, (.36, .088, .24), far=True)
Billet("split_a", 5, (-.24, 0, -.24), split=True)
Billet("split_b", 6, (0, 0, -.24), split=True)
Billet("charge", 7, (.24, 0, -.24), split=True, black=True)

Billet("split_far", 8, (.51, 0, -.24), split=True, far=True)
Billet("charge_far", 9, (.71, 0, -.24), split=True, black=True, far=True)


# The old willow cradle and the scoop share the wood's frame, not its
# inventory. The open ends allow the uppermost log to slide out to -X.
willow = [paint("Willow | " + name, colour) for name, colour in (
    ("fawn", (.638, .426, .254)), ("honey", (.713, .493, .292)),
    ("heart", (.601, .386, .224)), ("straw", (.752, .555, .361)),
    ("smoked", (.479, .297, .167)), ("tarnished", (.654, .473, .305)))]
madder = paint("Dyed osier", (.487, .203, .125))
hide = material("Dark leather", (.292, .157, .092), roughness=.56)
cord = paint("Waxed flax", (.736, .565, .363))
blackened = material("Forged strap", (.172, .173, .178),
                     roughness=.65, metallic=.66)
soot = material("Soot", (.201, .183, .162), roughness=.87)
bake = material("Oxidised steel", (.271, .249, .226),
                roughness=.64, metallic=.48)
oil = material("Oiled wood", (.514, .341, .204), roughness=.56)
steel = material("Ash pan", (.319, .324, .321),
                 roughness=.56, metallic=.73)
edge = material("Worn edge", (.549, .528, .477),
                roughness=.41, metallic=.81)
bronze = material("Hammered brass", (.697, .476, .249),
                  roughness=.46, metallic=.72)


class Carrier:
    """Millimetres from floor level above the cabin's wood marker."""

    def __init__(self, far):
        self.far = far
        name = "carrier_far" if far else "carrier"
        at = V((.39 if far else -.39, .36, 1.53))
        self.group = assembly("wicker | " + name, coll, at, mesh=name)
        self.base()
        for side in (-1, 1):
            self.wicker(side)
        self.handle()
        self.scoop()

    def put(self, name, cage, mat, *, smooth=False, bevel=0):
        cage.verts = [(v - UP * 360) * .001 for v in cage.verts]
        paints = mat if isinstance(mat, list) else None
        obj = part(self.group, name, cage, paints[0] if paints else mat,
                   levels=0, smooth=smooth, bevel=bevel * .001)
        if paints:
            assert len(paints) == len(cage.faces)
            slots = {paints[0]: 0}
            for p, colour in zip(obj.data.polygons, paints):
                if colour not in slots:
                    slots[colour] = len(slots)
                    obj.data.materials.append(colour)
                p.material_index = slots[colour]

    def stock(self, name, centre, size, mat, bevel=0):
        self.put(name, slab(V(centre), V(size) * .5), mat,
                 bevel=0 if self.far else bevel)

    def cane(self, name, path, radius, mat, sides=6, ref=None):
        shape = tube(list(map(V, path)), radius, sides=sides, ref=ref)
        self.put(name, shape, mat, smooth=True)

    def strip(self, name, grid, mat, edge_mat=None):
        # A double skin with closed edges. Each point of the grid holds
        # the two sides of the strip. Keep the end grain visible.
        c = Cage()
        previous = None
        edges, tones = [], []
        row_idx = -1
        for line in grid:
            row = []
            for inner, outer in line:
                i = len(c.verts)
                c.verts.extend([inner, outer])
                row.append(i)
            if previous:
                a, b = previous, row
                for j in range(len(row) - 1):
                    # Same diagonal on both skins even on the deep folds
                    # of the shovel. Opposite choices can cross each other.
                    for face in [[a[j], b[j], b[j + 1]],
                                 [a[j], b[j + 1], a[j + 1]]]:
                        c.faces.extend([face[::-1], [k + 1 for k in face]])
                        tone = mat(row_idx, j) if callable(mat) else mat
                        tones.extend([tone, tone])
                edges.extend([(a[0], b[0]), (b[-1], a[-1])])
            else:
                edges.extend(zip(row[1:], row))
            previous = row
            row_idx += 1
        edges.extend(zip(row, row[1:]))
        c.faces += [[a, b, b + 1, a + 1] for a, b in edges]
        # Mirroring the bow on the opposite side also mirrors the winding.
        u, v, w = grid[0][0][0], grid[1][0][0], grid[0][1][0]
        if (v - u).cross(w - u).dot(grid[0][0][1] - u) < 0:
            c.faces = [f[::-1] for f in c.faces]
        self.put(name, c, tones + [edge_mat or tones[0]] * len(edges))

    def base(self):
        # Two short sled runners. The tray planks end exactly on the
        # supporting plane of the bottom tier.
        for s in (-1, 1):
            x = s * 154
            if self.far:
                self.stock("Runner", (x, 30, 0), (49, 60, 396), willow[2])
                continue
            plan = [(-203, 29, 59), (-173, 7, 67), (-129, 0, 67),
                    (133, 0, 67), (178, 7, 67), (207, 32, 59)]
            self.strip("Birch shoe", [
                [(V((x - 23, y, z)), V((x + 23, y, z))) for y in (lo, hi)]
                for z, lo, hi in plan], willow[2], willow[5])
            self.stock("Cradle bearer", (0, 72.5, 151 * s),
                       (426, 11, 57), willow[4], 2)
        if self.far:
            self.stock("Tray", (0, 84, 0), (440, 48, 382), willow[0])
            return
        for j in range(5):
            self.stock("Tray plank", (0, 93, (j - 2) * 76),
                       (440 - j % 3, 30, 74), willow[(j * 5 + 2) % 6], 1.8)
        for s in (-1, 1):
            for z in (-152, 152):
                self.cane("Clinched nail", [(s * 219, 92, z),
                                            (s * 221, 92, z)],
                          4, blackened, ref=UP)

    def wicker(self, side):
        # Two shallow bowed cheeks. The flat willow strips alternate
        # to either side of the stakes, with a little daylight between.
        def point(u, v, dz=0):
            x = u * (181 + 6 * v)
            y = 95 + (250 + 15 * u * u) * v + 1.2 * sin(7 * u + 2 * v)
            z = 179 + 8 * sin(pi * v) + 10 * v + 3 * u * u
            # A handed flare at the open end leaves the low pickup clear.
            if side > 0:
                z += 23 * v * max(0, -u)
            return V((x, y, side * (z + dz)))

        def strip(u, v, dz, half):
            return point(u, v, dz - half), point(u, v, dz + half)

        guide = (-1, 0, 1) if self.far else (-1, -.62, 0, .56, 1)
        if self.far:
            self.strip("Woven panel", [
                [strip(u, v, 0, 4) for v in (0, .70, .8, 1)]
                for u in guide], lambda i, j: madder if j == 1 else willow[0])
        else:
            for i in range(-6, 7):
                path = [[strip((i + a) / 6, v, 0, 1.75)
                         for a in (-.24, .24)]
                        for v in (0, .33, .67, 1)]
                self.strip("Stake", path, willow[(i + 2) % 3])
            tones = [2, 0, 1, 5, 0, 1, 0, 5, 3, 2]
            for j, tone in enumerate(tones):
                row = []
                for i in range(-6, 7):
                    dz = 9 if (j + i) % 2 else -9
                    v = .05 + .1 * j + .004 * sin(i * 5 + j + side)
                    row.append([strip(i / 6, v + t, dz, 1.65)
                                for t in (-.043, .043)])
                tint = madder if j == 7 else willow[tone]
                self.strip("Weft", row, tint, willow[2])
        for u in (-1, 1):
            path = [point(u, v) for v in ((0, 1) if self.far else
                                          (0, .33, .67, 1))]
            self.cane("Corner", path, 13, willow[2])
            if not self.far:
                for v in (.11, .87):
                    self.cane("Rawhide turn", [point(u, v - .04),
                                               point(u, v + .04)], 14.5, hide)
                    self.cane("Rim binding", [point(u, v - .013),
                                              point(u, v + .013)], 15.4, cord)
        self.cane("Bound rim", [point(u, 1) for u in guide], 12, willow[1])
        if not self.far:
            self.cane("Rim strand", [point(u, .974, 10) for u in guide],
                      5.2, willow[4])
            for i in (-4, -2, 3, 5):
                self.cane("Whipping", [point(i / 6 + a, 1)
                                       for a in (-.033, .033)], 13.9, cord)

    def handle(self):
        # A steam-bent hoop offset towards the wall. It stays behind the
        # hand even when the nearest split is the very last in the rack.
        x = 56
        line = [(201, 269), (204, 312), (206, 364), (202, 424),
                (192, 472), (179, 511), (164, 537), (140, 561),
                (113, 580), (89, 591), (62, 596)]
        if self.far:
            line = [(204, 341), (187, 501), (142, 559), (78, 594)]
        hoop = [(x, y, -z) for z, y in line]
        hoop += [(x, y, z) for z, y in reversed(line)]
        self.cane("Handle", hoop, 11.6, willow[1], ref=RIGHT)
        if self.far:
            self.cane("Grip", [(x, 594, -61), (x, 594, 61)], 17, hide)
            return
        for side in (-1, 1):
            self.stock("Blackened strap", (x, 310, 215 * side),
                       (36, 86, 5), blackened, 1)
            for y in (282, 329):
                self.cane("Peened brass", [(x, y, 216 * side),
                                           (x, y, 221 * side)], 5, bronze)
            self.cane("Hoop tie", [(x, 375, 205 * side),
                                   (x, 388, 203 * side)], 13.1, hide)
        grip = loft([(V((x, 596, z)), w, w) for z, w in
                     [(-62, 16), (-53, 17.8), (-39, 17), (9, 15.9),
                      (37, 17), (53, 17.8), (62, 16)]], RIGHT, sides=9)
        self.put("Rolled leather", grip, hide, smooth=True)
        for z in (-55, -46, 46, 55):
            self.cane("Flax tie", [(x, 596, z - 2.4),
                                   (x, 596, z + 2.4)], 18, cord, sides=9)

    def scoop(self):
        # A folded steel ash pan leaning against the birch partition.
        # The mouth rests on the raised slate beside the stove.
        lower = V((146, 34.45 if self.far else 35.64, -699))
        across = V((-.249, 0, -.969)).normalized()
        shaft = V((.2625, .962, -.0675)).normalized()
        front = shaft.cross(across).normalized()

        def p(width, length, relief=0):
            return lower + width * across + length * shaft + relief * front

        blade = []
        sections = [(0, 90, 2), (187, 65, 24)] if self.far else [
            (0, 90, 2), (16, 89, 11), (48, 86, 23), (86, 84, 27),
            (134, 78, 31), (177, 69, 28), (203, 54, 13)]
        for t, w, fold in sections:
            line = []
            for r in (-1, -.78, 0, .78, 1):
                h = fold if abs(r) == 1 else 2 * abs(r)
                length = t
                if 20 < t < 180 and not self.far:
                    length += sin(.13 * t + 4 * r) * 9
                line.append((p(r * w, length, h - 1.6),
                             p(r * w, length, h + 1.6)))
            blade.append(line)
        def patina(i, j):
            if self.far:
                return steel
            if j in (0, 3):
                return soot if i == 2 or i == 3 else bake
            return [steel, bake, soot, soot, bake, steel][i]

        self.strip("Ash scoop", blade, patina, edge)
        self.cane("Tang", [p(0, 153), p(0, 447)], 8.5, blackened)
        if self.far:
            self.cane("Handle", [p(0, 392), p(0, 652)], 16, willow[1])
            return
        for s in (-1, 1):
            self.cane("Stamped rib", [p(s * 36, t, h) for t, h in
                                      [(27, 1), (76, 4), (163, 3),
                                       (184, 1)]], 2.9, edge)
        self.cane("Scraping edge", [p(-86, 1), p(86, 1)], 3, edge)
        for t in (166, 189):
            self.cane("Tang rivet", [p(0, t, 6), p(0, t, 10.5)],
                      4, bronze, ref=UP)
        self.cane("Ferrule", [p(0, 373), p(0, 409)], 13, bronze)
        profiles = [(400, 12), (405, 17), (426, 17), (447, 14),
                    (574, 16), (611, 19), (631, 21), (644, 20),
                    (651, 14)]
        grip = loft([(p(0, t), w, w) for t, w in profiles],
                    across, sides=9)
        bands = [willow[3], willow[1], willow[0], oil, willow[2],
                 willow[0], willow[1], willow[3]]
        self.put("Turned birch", grip,
                 [mat for mat in bands for _ in range(9)] + [oil, willow[1]],
                 smooth=True)
        for t in (412, 422):
            self.cane("Burnished ring", [p(0, t - 2), p(0, t + 2)],
                      17.6, hide, sides=9)


Carrier(False)
Carrier(True)

bpy.context.preferences.filepaths.save_version = 0
bpy.ops.wm.save_as_mainfile(filepath=str(ROOT / "models/bastu_wood.blend"),
                            compress=True)
