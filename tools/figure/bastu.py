"""Sauna porch frame, seats, stump table and handwork for the stove hooks.

Regenerate with Blender -b --factory-startup --python tools/figure/bastu.py.
Export models/bastu.blend with tools/figure/export_model.py -- bastu_model.
All assemblies and sit points use the cabin frame, +Z towards the lake.
The distant assembly sits alongside the porch only in the Blender file.
"""

from math import cos, sin, tau, radians
from pathlib import Path
import sys

import bpy
from mathutils.bvhtree import BVHTree

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path.insert(0, str(HERE))
from shapes import (
    Cage, V, RIGHT, UP, FORWARD, assembly, blender, loft,
    material, part, slab, tube,
)

bpy.ops.wm.read_factory_settings(use_empty=True)
coll = bpy.context.scene.collection
porch = assembly("Lake porch", coll, mesh="porch")
distant = assembly("Lake view", coll, V((3, 0, 0)), mesh="porch_far")
cap = assembly("Sauna hat", coll, mesh="cap")
linen = assembly("Sauna towel", coll, mesh="linen")


def timber(name, colour):
    paint = material(name, colour, roughness=.79)
    paint["moppe_named_paint"] = True
    return paint


iron = material("Dark steel", (.21, .22, .21), metallic=.62, roughness=.47)
bright = material("Worn nickel", (.64, .62, .55), metallic=.84, roughness=.33)
rust = material("Oxide", (.42, .265, .156), metallic=.41, roughness=.69)
rubber = material("Rubber", (.142, .131, .117), roughness=.74)
russet = material("Madder", (.669, .321, .188), sheen=.18)


class Place:
    """Keep parts editable in local axes inside each static assembly."""

    def __init__(self, x, z, degrees=0, group=porch):
        self.at = V((x, 0, z))
        self.yaw = radians(degrees)
        self.group = group

    def far(self):
        other = Place(0, 0)
        other.at, other.yaw, other.group = self.at, self.yaw, distant
        return other

    def put(self, name, cage, mat, *, smooth=False, bevel=0):
        paints = mat if isinstance(mat, list) else None
        obj = part(self.group, name, cage, paints[0] if paints else mat,
                   levels=0, smooth=smooth, bevel=bevel)
        obj.location = blender(self.at)
        obj.rotation_euler.z = self.yaw
        if paints:
            assert len(paints) == len(cage.faces)
            slots = {paints[0]: 0}
            for p, m in zip(obj.data.polygons, paints):
                if m not in slots:
                    slots[m] = len(slots)
                    obj.data.materials.append(m)
                p.material_index = slots[m]
        return obj

    def stock(self, name, centre, size, mat, bevel=0):
        self.put(name, slab(V(centre), V(size) * .5), mat, bevel=bevel)

    def bar(self, name, points, radius, mat, sides=6, ref=None):
        rod = tube(list(map(V, points)), radius, sides=sides, ref=ref)
        self.put(name, rod, mat, smooth=len(points) > 2)


class Cloth:
    """Woven windowpane checks. The crossing threads lighten or darken each
    other. Every cell follows the soft relief of the seat and its seams.
    """

    def __init__(self, name, ground, straw, shadow, vinyl):
        self.warp = {}
        yarn = (ground, straw, shadow)
        for i, a in enumerate(yarn):
            for j, b in enumerate(yarn[:i + 1]):
                colour = tuple((x + y) / 2 for x, y in zip(a, b))
                self.warp[i, j] = self.warp[j, i] = material(
                    f"{name} {i}{j}", colour, roughness=.87, sheen=.16)
        self.vinyl = material(name + " vinyl", vinyl, roughness=.53, coat=.09)
        self.piping = material(name + " piping", ground, roughness=.53)
        self.welt = material(name + " seam", shadow)
        self.thread = material(name + " thread", straw)
        self.scuff = material(name + " wear", tuple(c + .06 for c in vinyl),
                              roughness=.73)


moss = Cloth("Pine", (.404, .448, .330), (.765, .695, .485),
             (.204, .255, .216), (.275, .313, .229))
gold = Cloth("Ochre", (.596, .433, .269), (.832, .715, .488),
             (.348, .287, .215), (.431, .287, .177))


def check(count):
    """Position along the piece and colour of the yarn just before it."""
    yield 0, 2
    for i in range(count):
        for end, thread in ((.167, 2), (.423, 0), (.577, 1), (.833, 0)):
            yield (i + end) / count, thread
    yield 1, 2


def pad(place, cloth, name, origin, along, length, width, repeats, crown,
        taper, sag, depth, head=False):
    """Sweep one closed shell up the back or back from the knee.
    The piping and the stitch line are part of the shell. Only the cloth
    panel needs a vertex at every crossing of warp and weft.
    """
    face = RIGHT.cross(along)
    cage = Cage()
    paints = []
    v, p, w = cloth.vinyl, cloth.piping, cloth.welt
    # From the sunken selvedge over the side roll, then underneath.
    side = [
        (.70, .31), (.83, .404), (.924, .245), (.974, .10),
        (1, -.114), (.964, -.756), (.822, -.974), (.61, -1),
    ]
    cross = list(check(2 if head else 3))
    # Roll the cloth over both ends instead of stopping on the seam.
    stations = [(-.043, .91, -.5, .15, 2), (-.032, .97, -.53, .36, 0)]
    for t, colour in check(repeats):
        tuck = .006 if colour == 2 else 0
        sink = (sag * sin(tau * .5 * t) + tuck) / (2 * depth)
        stations.append((t * length, 1 - t * taper, -.50 - sink,
                         .50 - sink, colour))
    for offset, s, r in ((.029, .97, .37), (.043, .91, .15)):
        stations.append((length + offset, (1 - taper) * s, -.535, r, 2))

    def end_cap(panel, wing, aim, reverse):
        # Do not let a triangulator join three almost collinear points
        # along a check. They can coincide on the exported fixed grid.
        half = len(wing) // 2
        lower_left, lower_right = wing[half], wing[half - 1]
        caps = [wing[:half], wing[half:], [lower_left, *panel[:3]],
                [*panel[-3:], lower_right]]
        mid = [lower_left, *panel[2:-2], lower_right]
        caps.extend([b, a, aim] for a, b in zip(mid, mid[-1:] + mid[:-1]))
        for cap in caps:
            cage.faces.append(cap[::-1] if reverse else cap)
            paints.append(v)

    previous = shell = None
    skipped = []
    for row, (t, scale, centre, radius, weft) in enumerate(stations):
        def point(x, height):
            pos = V(origin) + RIGHT * (x * scale * width) + along * t
            cage.verts.append(pos + face * (depth * height))
            return len(cage.verts) - 1

        top = centre + radius
        panel = [point(-.61, top + .17 * radius * crown),
                 point(-.59, top - .074 * radius)]
        for u, _ in cross:
            x = (2 * u - 1) * .565
            panel.append(point(x, top + radius * (.01 - .163 * x * x)))
        panel.extend([point(.59, top - .074 * radius),
                      point(.61, top + .17 * radius * crown)])
        if previous:
            stitch = cloth.thread if weft == 2 else p
            stripes = [cloth.warp[warp, weft] for _, warp in cross[1:]]
            for j, mat in enumerate([stitch, w, *stripes, w, stitch]):
                cage.faces.append([previous[j], previous[j + 1],
                                   panel[j + 1], panel[j]])
                paints.append(mat)
        previous = panel
        if row > 2 and row < len(stations) - 3 and weft != 2:
            skipped.append(panel)
            continue

        def roll(sign):
            # A little compression where the door-side vinyl has worn.
            wear = .006 * sin(11 * row + sign) / depth
            for x, rise in side:
                h = rise if rise < 0 else rise * crown + wear
                yield point(x * sign, top + 2 * h * radius)

        wing = [panel[-1], *roll(1), *reversed(list(roll(-1))), panel[0]]
        if shell:
            # Close every omitted interval all the way to the seam.
            n = len(wing) - 1
            for j in range(n):
                poly = [shell[j], shell[j + 1]]
                if j == n - 1:
                    poly.extend(s[0] for s in skipped)
                poly.extend([wing[j + 1], wing[j]])
                if j == 0:
                    poly.extend(s[-1] for s in reversed(skipped))
                edge = min(j, n - j - 1)
                worn = (row * 7 + j * 13 + repeats) % 17
                paint = (p if edge == 3 else
                         cloth.scuff if edge < 5 and worn < 3 else v)
                if len(poly) == 4:
                    cage.faces.append(poly)
                    paints.append(paint)
                else:
                    # Fan from the bolster across the extra seam points.
                    if j == 0:
                        poly = poly[1:] + poly[:1]
                    for k in range(1, len(poly) - 1):
                        cage.faces.append([poly[0], poly[k], poly[k + 1]])
                        paints.append(paint)
            skipped.clear()
        else:
            end_cap(panel, wing, point(0, centre), True)
        shell = wing
    end_cap(panel, wing, point(0, centre), False)
    place.put(name, cage, paints, smooth=True)
    return cage


def mechanism(place, side):
    # The seat still runs on its original pair of nested slide rails.
    pine = timber(side + "_skid", (.629, .481, .342))
    fir = timber(side + "_bearer", (.536, .407, .288))
    for sign in (-1, 1):
        x = sign * .216
        place.stock("Runner", (x, .044, 0), (.094, .088, .717), pine, .008)
        place.stock("Bearer", (0, .128, sign * .238),
                    (.534, .08, .104), fir, .006)
        place.bar("Through bolt", [(x, .133, .284), (x, .133, .298)],
                  .019, iron, 8)
        place.bar("Square nut", [(x, .133, .296), (x, .133, .306)],
                  .012, rust, 4)
        place.stock("Rail", (x, .180, -.01), (.055, .024, .578), iron)
        place.stock("Slide", (x, .201, .007), (.04, .019, .541), bright)
        place.stock("Slider rim", (x, .216, 0), (.064, .013, .549), iron)
        place.stock("Tilt plate", (sign * .309, .397, -.192),
                    (.025, .142, .122), iron)
        place.bar("Hinge", [(sign * .248, .421, -.193),
                            (sign * .332, .421, -.193)], .054, iron, 8)
        outside = sign == (-1 if side == "left" else 1)
        if outside:
            place.bar("Adjustment dial", [(sign * .325, .421, -.193),
                                          (sign * .361, .421, -.193)],
                      .061, rubber, 10)
        x = sign * (.359 if outside else .33)
        axle = V((x, .421, -.193))
        tip = RIGHT * sign
        place.bar("Dial boss", [axle, axle + .008 * tip], .03, bright, 8)
        place.bar("Dial spindle", [axle, axle + .012 * tip], .018, iron)
    place.stock("Pan", (0, .256, .024), (.529, .068, .39), rubber, .025)
    place.bar("Slide release", [(-.194, .227, .121), (-.18, .205, .294),
                                (-.144, .193, .329), (.144, .193, .329),
                                (.18, .205, .294), (.194, .227, .121)],
              .009, iron, ref=UP)
    place.bar("Grip", [(-.103, .193, .329), (.103, .193, .329)],
              .016, rubber, 8)


def chair(place, cloth, side):
    mechanism(place, side)
    angle = radians(19 if side == "left" else 17)
    up = V((0, cos(angle), -sin(angle)))
    outward = RIGHT.cross(up)
    seat = pad(place, cloth, "Seat", (0, .462, .31), -FORWARD, .502, .317,
               3, .615, .022, .031, .178)
    base = V((0, .457, -.115))
    pad(place, cloth, "Back", base, up, .513, .312,
        4, 1.12, .077, .012, .15)
    shoulder = base + .534 * up - .06 * outward
    for sign in (-1, 1):
        a = shoulder + RIGHT * (.092 * sign)
        place.bar("Headrest collar", [a, a + .04 * up], .021, rubber, 6)
        place.bar("Headrest pin", [a, a + .125 * up], .011, bright, 6)
    pad(place, cloth, "Head rest", shoulder + up * .082 + outward * .084,
        up, .098, .189, 1, .14, .024, 0, .10, head=True)
    sit = place.at + UP * .431
    view = sit + V((sin(place.yaw), 0, cos(place.yaw)))
    assembly(side + " seat", coll, sit, point=side + "_seat")
    assembly(side + " view", coll, view, point=side + "_view")
    distant_chair(place, cloth, up, side)
    return seat


def vessel(place, name, rings, sides):
    """Turn a section from its foot, over the lip and into the interior.
    A ring function returns a point and the paint below it.
    """
    cage, mats = Cage(), []
    for i, ring in enumerate(rings):
        for j in range(sides):
            pt, paint = ring(j, -tau * j / sides)
            cage.verts.append(pt)
            if i:
                a = (i - 1) * sides
                k = (j + 1) % sides
                cage.faces.append([a + j, a + k, a + k + sides, a + j + sides])
                mats.append(paint)
    a = len(cage.verts) - sides
    count = len(cage.faces)
    for indices in [list(reversed(range(sides))), list(range(a, a + sides))]:
        tip = len(cage.verts)
        centre = sum((cage.verts[k] for k in indices), V()) / sides
        cage.verts.append(centre)
        for last, k in zip(indices[-1:] + indices[:-1], indices):
            cage.faces.append([last, k, tip])
            mats.append(rings[0 if k < sides else -1](0, 0)[1])
    obj = place.put(name, cage, mats, smooth=True)
    for i in range(count, len(cage.faces)):
        obj.data.polygons[i].use_smooth = False
    return obj


def stump(place):
    bark = timber("bark", (.414, .332, .258))
    furrow = material("Bark furrow", (.276, .213, .164))
    flake = material("Loose bark", (.49, .393, .307))
    cambium = material("Bast", (.576, .407, .251))
    sap = material("Sapwood", (.811, .654, .447))
    heart = material("Heartwood", (.704, .495, .307))
    late = material("Latewood", (.622, .437, .269))
    crack = material("Seasoning checks", (.338, .215, .147))
    # Three cuts start between ordinary segments of the trunk. Narrow
    # their sectors toward the heart so they taper as the wood closes.
    sides = 40
    checks = {7: .09, 19: .142, 31: .059}

    def split(i, a, r):
        if i not in checks:
            return a
        delta = max(.007, .095 * (r - checks[i]))
        return a - tau / sides + delta

    # A trunk flares in shallow buttresses at the foot. The plate-like
    # ridges have deep breaks and a subtle left-handed spiral.
    def bark_ring(y, radius, foot, under=None):
        def sample(i, t):
            h = y + .048 * sin(28 * y + 13.41 * i) if 0 < y < .444 else y
            drift = sin(17.39 * i)
            groove = i % 3 == 1
            r = (radius + foot * (.56 + .44 * cos(5 * t + .53))
                 + .006 * drift + .008 * sin(7 * t) + .005 * sin(3 * t + .3)
                 - (.014 if groove else 0))
            angle = t + .130 * h + .037 * drift + .019 * sin(i + y * 8)
            if h >= .491:
                angle = split(i, t + .067, r)
            offset = h * (.011 * sin(t * 3) - .023)
            p = V((r * cos(angle) + offset, h, r * sin(angle)))
            if under:
                return p, under
            if groove and sin(i + 8 * h) < .6:
                return p, furrow
            pale = sin(i * 5 + y * 28) > .671
            return p, flake if pale else bark
        return sample

    def growth(r, paint):
        def ring(i, t):
            a = split(i, t + .067, r) if r > .03 else t + .067
            v = r * (1 + .026 * sin(7 * a) + .028 * sin(3 * a + .3))
            p = V((v * cos(a) - .012, .500, v * sin(a) + .132 * (.20 - r)))
            return p, crack if r > checks.get(i, 1) else paint
        return ring

    rings = [bark_ring(0, .224, .027), bark_ring(.115, .224, .017),
             bark_ring(.301, .225, 0), bark_ring(.491, .224, 0),
             bark_ring(.5, .219, 0, cambium)]
    # Most of the rings are too fine to make out. The narrow dark ones
    # that read from a distance tell of a handful of bad growing years.
    rings.extend(growth(r, p) for r, p in [
        (.18, sap), (.146, heart), (.141, late), (.101, heart), (.093, late),
        (.057, heart), (.051, late), (.018, heart)])
    vessel(place, "Coffee stump", rings, sides)

    # A lopped branch, with a scar over its sawn end.
    axis = V((-.528, .19, .843)).normalized()
    right = UP.cross(axis).normalized()

    def knot(d, r, mat):
        def ring(i, a):
            spread = r * (1 + .11 * sin(7 * i))
            p = (axis * d + right * (spread * cos(a)) +
                 right.cross(axis) * (1.3 * spread * sin(a)))
            return p + UP * .241, mat
        return ring

    vessel(place, "Branch scar", [
        knot(.184, .068, bark), knot(.225, .044, bark),
        knot(.242, .031, flake), knot(.245, .022, cambium),
        knot(.245, .011, heart)], 9)


enamel = material("Milk enamel", (.93, .899, .803), roughness=.294, coat=.25)
sky = material("Blue enamel", (.556, .711, .766), roughness=.294, coat=.25)
cobalt = material("Cobalt rim", (.117, .169, .231), roughness=.306, coat=.25)
coffee = material("Coffee", (.138, .076, .042), roughness=.14, coat=.45)


def mug(place, x, z, angle, paint, fill):
    foot = V((x, .500, z))

    def band(y, r, m):
        return lambda i, t: (foot + V((r * cos(t), y, r * sin(t))), m)

    rings = [band(0, .042, paint), band(.004, .048, paint),
             band(.012, .050, paint), band(.093, .053, paint),
             band(.096, .056, paint), band(.101, .056, cobalt),
             band(.103, .052, cobalt), band(.098, .049, cobalt),
             band(fill, .048, enamel), band(fill - .002, .045, coffee)]
    vessel(place, "Coffee cup", rings, 15)
    place.far().bar("Cup", [foot, foot + .10 * UP], .052, paint, 6)
    radial = V((cos(angle), 0, sin(angle)))
    place.bar("Enamel handle", [
        foot + radial * r + UP * y for r, y in (
            (.051, .084), (.068, .084), (.083, .077), (.089, .064),
            (.087, .048), (.077, .033), (.065, .026), (.0495, .023))
    ], .0068, paint, sides=5, ref=radial.cross(UP))



def hanging(place, name, rows, base):
    """Sew a pleated sheet with separate faces and a closed hem and sides."""
    cage = Cage()
    paints = []
    cols = len(rows[0][0])
    for i, (row, thickness, yarn) in enumerate(rows):
        if i:
            a = (i - 1) * 2 * cols
            b = i * 2 * cols
            for j in range(2 * cols):
                k = (j + 1) % (2 * cols)
                cage.faces.append([a + j, a + k, b + k, b + j])
                paints.append(yarn[j] if j < cols else base)
        cage.verts.extend(row)
        cage.verts.extend(p - thickness for p in reversed(row))
    start = len(cage.verts) - 2 * cols
    for j in range(cols - 1):
        a = 2 * cols - 1 - j
        cap = [a, a - 1, j + 1, j]
        cage.faces.append(cap)
        cage.faces.append([start + k for k in reversed(cap)])
        paints.extend([base, base])
    cloth = place.put(name, cage, paints, smooth=True)
    # The cut edges keep their own normals, particularly below the
    # last pleat where a smooth hem would pinch up the wool.
    for poly in cloth.data.polygons:
        if poly.index >= start or (poly.index + 1) % cols == 0:
            poly.use_smooth = False


def peg(group, z, paint):
    # The hooks in Joinery::hooks() rise to x = 2.12 and y = 1.61.
    # Slip each tab over the thicker knob, resting just behind it.
    place = Place(2.135, z, 180, group)
    place.at.y = .016
    strap = [(-.013, 1.493), (-.032, 1.563), (-.031, 1.588),
             (-.021, 1.605), (0, 1.613), (.021, 1.605),
             (.031, 1.588), (.032, 1.563), (.013, 1.493)]
    place.put("Tab", loft([(V((0, y, d)), .012, .005) for d, y in strap],
                           RIGHT, sides=6), paint, smooth=True)
    return place


def felt_hat():
    felt = material("Birch felt", (.858, .796, .684), roughness=.91, sheen=.24)
    lining = material("Warm grey", (.618, .543, .439), roughness=.88)
    spruce = material("Juniper", (.236, .341, .295), sheen=.19)
    place = peg(cap, .65, felt)

    def cut(y, r, paint, scallop=0):
        def pattern(i, t):
            h = max(0, 1.509 - y) / .30
            crease = cos(4 * t + .33) * .044 + sin(3 * t) * .025
            radius = r * (1 + crease)
            lip = .021 * cos(t + .73) + .008 * sin(3 * t - .81)
            drop = h * h * lip + scallop * (i % 2)
            return V((.056 * h + .747 * radius * cos(t), y + drop,
                      -.026 * h + radius * sin(t))), paint
        return pattern

    # Start under the crown. Follow the lining down inside the bell, then
    # roll the brim outward and work up over the embroidered band.
    hat = vessel(place, "Felt hat", [
        cut(1.476, .038, lining), cut(1.399, .079, lining),
        cut(1.281, .116, lining), cut(1.219, .157, lining),
        cut(1.214, .169, spruce), cut(1.223, .172, spruce),
        cut(1.242, .153, felt), cut(1.268, .140, felt),
        cut(1.274, .134, spruce, .009), cut(1.28, .131, spruce, .009),
        cut(1.296, .125, felt), cut(1.389, .099, felt),
        cut(1.458, .072, felt), cut(1.494, .041, felt),
        cut(1.505, .022, felt)], 18)
    # Fit the eight-pointed rose over the curved bell. Each petal sinks
    # into the felt, leaving only the centre of its stitch proud.
    surface = BVHTree.FromPolygons([v.co for v in hat.data.vertices],
                                   [p.vertices[:] for p in hat.data.polygons])

    def stitch(u, v, relief):
        aim = V((.8, 0, -.6))
        pos = V((.027, 1.371 + v, -.015)) + u * aim.cross(UP)
        hit = surface.ray_cast(blender(pos + .25 * aim), -blender(aim))[0]
        return V((hit.x, hit.z, -hit.y)) + relief * aim

    needlework = Cage()
    for i in range(8):
        a = i * tau / 8
        k = len(needlework.verts)
        for r, cross, lift in [
            (.004, 0, .002), (.021, -.007, .002),
            (.041, 0, .002), (.021, .007, .002),
            (.021, 0, .005), (.021, 0, -.004),
        ]:
            u = r * cos(a) - cross * sin(a)
            v = r * sin(a) + cross * cos(a)
            needlework.verts.append(stitch(u, v, lift))
        for j in range(4):
            q = (j + 1) % 4
            needlework.faces.append([k + q, k + j, k + 4])
            needlework.faces.append([k + j, k + q, k + 5])
    place.put("Wool rose", needlework, spruce)


def bath_towel():
    cream = material("Linen", (.931, .859, .72), roughness=.90, sheen=.23)
    red = material("Turkey red", (.652, .239, .167), roughness=.87)
    blue = material("Dalarna", (.233, .358, .479), roughness=.87)
    place = peg(linen, .18, red)
    rows = []
    cols = 17
    for t, colour in [
        (0, red), (.019, red), (.083, cream), (.261, cream), (.436, cream),
        (.663, cream), (.767, cream), (.79, blue), (.848, cream),
        (.866, red), (.884, cream), (.934, red), (.979, cream), (1, blue),
    ]:
        row, yarn = [], []
        for j in range(cols):
            u = j / (cols - 1)
            phase = tau * (2.59 * u + .10 + .064 * sin(4 * t))
            fullness = 1 - (1 - t) ** 3
            wave = sin(phase) - .28 * cos(phase * 2)
            fold = (.001 + .028 * fullness) * wave
            cast = t * (.071 * cos(3 * u + .76) + .014 * cos(phase + .36))
            cast += .071 * t * max(0, (u - .75) / .25)
            width = .024 + .18 * fullness - .01 * t * t
            row.append(V((.007 + fold, 1.521 - .661 * t + cast,
                          width * (2 * u - 1) + .031 * sin(4 * t))))
            yarn.append(red if j in (1, cols - 3) else colour)
        rows.append((row, .008 * RIGHT, yarn))
    hanging(place, "Hand towel", rows, cream)
    for i, p in enumerate(row):
        start = p - RIGHT * .004 + UP * .004
        end = start + V((.003 * sin(i), -.033 + .006 * cos(i * 3), -.004))
        place.bar("Fringe", [start, end], .004, cream, 4)


def blanket(place, seat):
    """A folded wool rug thrown over the worn edge of the passenger seat.
    Use a thin closed hem. One-sided sheets disappear in an oblique view.
    """
    cushion = BVHTree.FromPolygons(seat.verts, seat.faces)
    wine = material("Madder shade", (.428, .187, .119), sheen=.18)
    straw = material("Unbleached wool", (.913, .743, .528), sheen=.21)
    amber = material("Ochre wool", (.801, .495, .241), sheen=.19)
    twill = material("Wool warp", (.574, .257, .155), sheen=.21)
    # From the rumpled edge on the seat, up over the bolster and down.
    # The folds open at the fringe.
    path = [
        (.046, .449, wine), (.069, .449, amber),
        (.113, .45, russet), (.167, .449, twill), (.195, .469, wine),
        (.212, .485, amber), (.235, .496, russet), (.267, .49, russet),
        (.29, .483, russet), (.313, .467, russet), (.325, .455, russet),
        (.331, .443, wine), (.334, .404, wine), (.339, .361, russet),
        (.339, .329, wine), (.345, .304, amber),
        (.356, .192, russet), (.36, .17, wine), (.362, .159, straw),
        (.362, .139, wine), (.363, .126, amber), (.366, .099, russet),
        (.366, .089, wine),
    ]
    rows = []
    cols = 13
    for i, (x, y, colour) in enumerate(path):
        ax, ay, _ = path[max(i - 1, 0)]
        bx, by, _ = path[min(i + 1, len(path) - 1)]
        out = V((ay - by, bx - ax, 0)).normalized()
        row = []
        drop = max(0, .50 - y) / .411
        crest = max(0, min((x - .15) / .171, 1))
        for j in range(cols):
            u = j / (cols - 1)
            phase = tau * (2.73 * u + .243 * x + .21 * drop)
            folds = (.006 + .016 * drop) * sin(phase) + .004 * cos(phase * 2)
            along = -.076 + u * .346 + .046 * crest + .022 * drop
            skew = (u - .5) * (.023 + .041 * drop) + .01 * sin(phase * .5)
            level = .017 * cos(tau * (u * .6 + .33)) * (1 - crest)
            p = V((x + skew * (1 - crest), y + skew * drop + level, along))
            p += out * folds
            if x < .327:
                q = p - out * .011
                support = cushion.ray_cast(V((q.x, .6, q.z)), -UP)[0]
                if support is not None:
                    p.y += max(0, support.y + .002 - q.y)
            row.append(p)
        yarn = []
        for j in range(cols):
            c = colour
            if colour == russet and j in (1, 4, 5, 9, 11):
                c = twill
            if j == 2 or j == cols - 3:
                c = straw if c in (amber, wine) else amber
            yarn.append(c)
        rows.append((row, out * .011, yarn))
    hanging(place, "Wool blanket", rows, twill)
    for i, p in enumerate(row):
        start = p - out * .005 + UP * .005
        end = start + V((.003 * sin(i), -.041 + .011 * cos(i * 3), .006))
        place.bar("Tassel", [start, end], .0048, straw if i % 4 else amber, 4)


def distant_chair(place, cloth, up, side):
    # At boat distance keep the timber base, dark bolsters and headrests.
    # Average the checks to their base tint.
    place = place.far()
    runner = bpy.data.materials[side + "_skid"]
    for sign in (-1, 1):
        place.stock("Runner", (.214 * sign, .044, 0),
                    (.103, .088, .70), runner)
    place.stock("Cradle", (0, .128, 0), (.52, .08, .55), runner)
    place.stock("Track", (0, .224, 0), (.476, .112, .438), iron)
    centre = cloth.warp[0, 0]

    def simple(at, axis, w, length, depth, roll):
        face = RIGHT.cross(axis)
        cage, paints = Cage(), []
        for end in (0, 1):
            base = V(at) + end * length * axis
            for x, rise in ((-1, roll), (-.58, 0), (.58, 0), (1, roll),
                            (.885, -depth), (-.885, -depth)):
                cage.verts.append(base + RIGHT * (x * w) + face * rise)
        for i in range(6):
            j = (i + 1) % 6
            cage.faces.append([i, j, j + 6, i + 6])
            paints.append(centre if i == 1 else cloth.vinyl)
        cage.faces.extend([list(reversed(range(6))), list(range(6, 12))])
        paints.extend([cloth.vinyl, cloth.vinyl])
        place.put("Cushion", cage, paints)

    simple((0, .443, .33), -FORWARD, .302, .566, .17, .044)
    simple((0, .422, -.105), up, .284, .587, .145, .056)
    simple(V((0, .455, -.088)) + up * .563, up, .178, .173, .095, .005)
    if side == "right":
        place.stock("Rug", (.208, .488, .113), (.31, .038, .341), russet)
        place.stock("Fold", (.34, .274, .113), (.051, .458, .341), russet)


def distant_table(place):
    place = place.far()
    log = tube([V((0, 0, 0)), UP * .50], .224, sides=9)
    bark = bpy.data.materials["bark"]
    place.put("Log", log, [bark] * 10 + [bpy.data.materials["Sapwood"]])


def veranda(far):
    # These timbers leave with the roof, not with the furniture. Keep both
    # versions on the same post centres, including the lifebuoy's west post.
    group = assembly("Veranda distant" if far else "Veranda", coll,
                     V((11 if far else 0, 0, 0)),
                     mesh="veranda_far" if far else "veranda")
    group["moppe_ao_spacing"] = .85 if far else .31
    p = Place(0, 0, group=group)
    post = timber("upright", (.52, .347, .211))
    beam = timber("plate", (.52, .335, .197))
    soffit = timber("soffit", (.65, .446, .283))
    rafter = timber("rafter", (.58, .373, .216))
    cheeks = [timber("west_knee", (.69, .46, .28)),
              timber("east_knee", (.69, .46, .28))]
    ends = timber("oak_end", (.74, .519, .317))
    red = timber("oxblood", (.57, .202, .118))
    edge = 0 if far else .008

    def pin(x, y, z):
        if not far:
            p.bar("Drawbore pin", [(x, y, z - .012), (x, y, z + .012)],
                  .022, ends, 8)

    def knee(x, y, z, side):
        # Scribe a hollow on the lower edge, leaving full shoulders at
        # both mortises. The two square cuts butt against post and plate.
        profile = [(.078, -.66), (.078, -.39), (.468, .006), (.74, .006)]
        if not far:
            profile.extend([(.74, -.051), (.57, -.155), (.40, -.289),
                            (.247, -.45), (.131, -.66)])
        cage = Cage()
        for depth in (-.065, .065):
            cage.verts.extend(V((x + side * u, y + v, z + depth))
                              for u, v in profile)
        n = len(profile)
        cage.faces = [list(range(n)), list(reversed(range(n, 2*n)))]
        for i in range(n):
            j = (i + 1) % n
            cage.faces.append([i, n+i, n+j, j])
        if side < 0:
            for face in cage.faces:
                face.reverse()
        p.put("Hollow knee", cage, cheeks[side > 0], bevel=edge)

    for y, z, posts in ((2.21, 3.4875, [(-4.37, 3.495), (1.57, 3.45),
                                        (4.49, 3.45)]),
                        (2.545, 2.03, [(-4.37, 2.03)])):
        p.stock("Plate", (.08, y + .096, z), (9.38, .192, .205), beam, edge)
        for x, centre in posts:
            p.stock("Post", (x, y/2 + .03, centre),
                    (.17, y - .05, .17), post, edge)
            p.stock("Shoe", (x, .055, centre), (.18, .11, .18), iron, edge)
            pin(x, y - .51, centre + .085)
            for side in (-1, 1):
                if abs(x + side) > 4.5:
                    continue
                knee(x, y, centre, side)
                pin(x + side * .58, y + .078, z + .1025)
            if far:
                continue
            p.stock("Through key", (x, y + .096, z + .108),
                    (.103, .082, .051), ends, .005)
            p.stock("Wedge", (x, y + .096, z + .133),
                    (.009, .082, .012), iron, .002)
            p.stock("Shoe strap", (x, .14, centre + .085),
                    (.106, .22, .014), iron, .004)
            for h in (.146, .213):
                p.bar("Coach bolt", [(x, h, centre + .09),
                                     (x, h, centre + .102)], .015, bright, 6)

    # The local fall and origin match the lean-to's standing seam pans.
    pitch = radians(13)
    fall = FORWARD * cos(pitch) - UP * sin(pitch)
    normal = fall.cross(RIGHT)

    def roof(name, x, h, z, size, paint):
        centre = V((x, 2.925, 1.81)) + h * normal + z * fall
        cage = slab(centre, V(size) / 2, (RIGHT, normal, fall))
        p.put(name, cage, paint, bevel=min(edge, .004))

    roof("Fascia", .10, -.106, 2.115, (9.56, .173, .05), red)
    roof("Drip moulding", .10, -.173, 2.149, (9.57, .034, .033), soffit)
    if far:
        return
    for i in range(13):
        roof("Sarking", .10, -.069, .08 + .16*i, (9.54, .029, .158), soffit)
    for i in range(11):
        roof("Rafter", -4.37 + .886*i, -.157, 1.05, (.131, .152, 2.09),
             [rafter, rafter, rafter, rafter, ends, rafter])


veranda(False)
veranda(True)
left = Place(-3.69, 2.74, 24)
right = Place(-2.045, 2.795, -19)
chair(left, moss, "left")
blanket(right, chair(right, gold, "right"))

table = Place(-2.847, 3.123, -5)
stump(table)
mug(table, -.085, -.053, radians(208), enamel, .076)
mug(table, .087, .028, radians(4), sky, .054)
distant_table(table)
felt_hat()
bath_towel()

bpy.context.preferences.filepaths.save_version = 0
bpy.ops.wm.save_as_mainfile(
    filepath=str(ROOT / "models/bastu.blend"), compress=True)
