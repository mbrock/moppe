"""The vermilion trail bike, split at its working joints.

    blender -b --factory-startup --python tools/figure/bike.py
    blender -b models/bike.blend --python tools/figure/export_model.py \\
        -- bike_model

Model space is in metres about the midpoint of the two axles. +Y is up
and +Z points down the track. Keep the 1.22 m wheelbase, 290 mm rolling
radius and the full bump envelope of trail90_rig. The game places the
rider and the moving parts from the same hardpoints exported here.
"""

import itertools
import math
import os
import sys

import bpy

sys.path.insert(0, os.path.dirname(__file__))
from shapes import (Cage, V, RIGHT, UP, FORWARD, assembly, loft,  # noqa
                    material, merge, part, slab, torus, tube)

OUT = os.path.abspath(os.path.join(os.path.dirname(__file__),
                                   "../../models/bike.blend"))
ORIGIN = V((0, 0, 0))
FRONT = V((0, 0, .61))
REAR = V((0, 0, -.61))
HEAD = V((0, .511, .354))
FORK = (HEAD - FRONT).normalized()
PIVOT = V((0, .066, -.118))
SHOCK_FOOT = V((0, .091, -.301))
SHOCK_TOP = V((0, .468, -.171))
SHOCK_AXIS = (SHOCK_FOOT - SHOCK_TOP).normalized()
SPRING_TOP = SHOCK_TOP + SHOCK_AXIS * .059
SPRING_FOOT = SHOCK_FOOT - SHOCK_AXIS * .052
SEAT = V((0, .557, -.195))
PEG = V((.18, -.012, -.102))
GRIP = V((.333, .777, .174))
LIGHT = V((0, .568, .492))
EXHAUST = V((.153, .512, -.806))
MUFFLER = V((.153, .415, -.485))
JET = V((.142, -.036, -.211))
GRAB = V((.099, .574, -.69))
YOKE = HEAD + FORK * .113 + RIGHT * .095

# The enamel skin and its shaded returns follow the garage colour. Keep
# the unpainted hardware neutral so that even a white repaint reads well.
PAINT = {
    # display colour, metal, roughness, clear coat
    "tangerine": ("e43c12", 0, .27, .78),
    "undercut": ("bb2711", 0, .36, .49),
    "signal": ("ffb316", .08, .29, .45),
    "porcelain": ("ffedd0", 0, .32, .50),
    "ink": ("102443", .22, .31, .47),
    "foam": ("412c26", 0, .56, .08),
    "grip": ("352e2a", 0, .67, 0),
    "rubber": ("252424", 0, .78, 0),
    "lug": ("49433b", 0, .69, 0),
    "charcoal": ("13171c", .05, .72, 0),
    "resin": ("303540", .08, .42, .22),
    "visor": ("216480", .64, .13, 1.0),
    "glass": ("152b34", .53, .14, .98),
    "frame": ("36404c", .69, .34, .27),
    "cast": ("74777b", .58, .48, .07),
    "alloy": ("b8c0c6", .82, .29, .18),
    "steel": ("dfe3e9", .90, .20, .19),
    "titanium": ("807976", .83, .39, .09),
    "magnesium": ("857b69", .67, .42, .10),
    "brass": ("dba353", .80, .28, .25),
    "bronze": ("9a613e", .84, .40, .12),
    "rim": ("99958d", .82, .28, .18),
    "headlamp": ("fff4d2", .08, .18, .68),
    "stop": ("fc2915", .15, .20, .62),
    "readout": ("9decf8", .08, .16, .52),
}


def paints():
    lit = {"headlamp", "stop", "readout"}
    return {
        name: material(name, tuple(ch / 255 for ch in bytes.fromhex(rgb)),
                       metallic=metal, roughness=rough, coat=coat,
                       coat_roughness=.16 if coat > .3 else .24,
                       emit=name in lit, sheen=.12 if name == "foam" else 0)
        for name, (rgb, metal, rough, coat) in PAINT.items()
    }


class Group:
    """Keep parts editable, with a single local frame per suspension link."""

    def __init__(self, coll, mats, name, centre=ORIGIN, point=None):
        self.body = assembly(name, coll, centre, mesh=name, point=point)
        self.origin = centre
        self.mats = mats

    def add(self, name, colour, cage, bevel=0, smooth=True, levels=0):
        cage.verts = [p - self.origin for p in cage.verts]
        return part(self.body, name, cage, self.mats[colour], levels=levels,
                    smooth=smooth, bevel=bevel)

    def bar(self, name, colour, path, r, sides=8, ref=None):
        self.add(name, colour, tube([V(p) for p in path], r, ref, sides))

    def box(self, name, colour, c, size, bevel=0, axes=(RIGHT, UP, FORWARD)):
        self.add(name, colour, slab(V(c), V(size) * .5, axes), bevel,
                 smooth=bool(bevel))


def skin(rows, close=True):
    """Join aligned contours, keeping sharp creases at the section edges."""
    cage = Cage()
    n = len(rows[0])
    for i, row in enumerate(rows):
        assert len(row) == n
        cage.verts += list(row)
        if i:
            for j in range(n):
                a, b = (i - 1) * n + j, (i - 1) * n + (j + 1) % n
                cage.faces.append([a, b, b + n, a + n])
    if close:
        k = len(cage.verts)
        cage.faces += [list(reversed(range(n))), list(range(k - n, k))]
    # A mirrored or a reversed sweep reverses the winding of the solid.
    volume = 0.
    for face in cage.faces:
        a, *rest = [cage.verts[i] for i in face]
        for b, c in itertools.pairwise(rest):
            volume += a.dot(b.cross(c))
    if volume < 0:
        cage.faces = [f[::-1] for f in cage.faces]
    return cage


def plate(outline, out, thickness):
    """A stamped plate, specified by its visible face."""
    return skin([[p - out * thickness for p in outline], outline])


def sections(rows):
    """Tapered plastics use (z, centre height, half width, half depth)."""
    return skin([[V((w * u, h + v * d, z)) for u, v in [
        (-.78, -1), (.78, -1), (1, -.62), (1, .42), (.82, .86), (.56, 1),
        (-.56, 1), (-.82, .86), (-1, .42), (-1, -.62)]]
        for z, h, w, d in rows])


def radial(a):
    return UP * math.cos(a) + FORWARD * math.sin(a)


def ring(c, radius, depth, width, n=36, sides=6):
    return torus(c, RIGHT, UP, radius, (depth, width), n, sides)


def drum(c, profile, segments=14):
    return loft([(c + RIGHT * x, r, r) for x, r in profile], UP,
                sides=segments)


def wheel(coll, mat, front, far=False):
    """A slender front hoop and a deep rear balloon on crossed spokes."""
    at = FRONT if front else REAR
    end = "front" if front else "rear"
    g = Group(coll, mat, end + ("_wheel_far" if far else "_wheel"), at,
              None if far else end + "_axle")
    rim = .207 if front else .186
    width = .042 if front else .052
    centre = (.272 + rim) / 2
    if far:
        # Merge the tread into the rolling envelope. Keep open spokes and
        # the disc silhouette, but omit the nipples, slots and chain teeth.
        g.add("Tyre", "rubber", ring(at, centre, .287 - centre, width, 32, 8))
        g.add("Rim", "rim", ring(at, rim, .012, .66 * width, 32, 6))
        g.add("Hub", "rim", drum(at, [(-.058, .037), (.058, .037)], 10))
        g.add("Spokes", "steel", merge(*[
            tube([at + RIGHT * (-.032 if i % 2 else .032),
                  at + radial(i * math.tau / 16) * rim], .003, sides=3)
            for i in range(16)]))
        g.add("Disc", "steel", ring(at + RIGHT * (-.062 if front else .062),
                                    .106 if front else .085, .012, .005, 20, 4))
        if not front:
            g.add("Sprocket", "titanium", ring(at - RIGHT * .078, .081,
                                               .012, .005, 20, 4))
        for obj in g.body.children:
            # Keep axle transforms evaluated for the exporter.
            obj.hide_render = True
            obj.hide_set(True)
        return
    g.add("Carcass", "rubber", ring(at, centre, .277 - centre, width, 48, 12))
    # Motocross blocks stand off the shoulders. Stagger the pairs and
    # alternate their rake, leaving a deep chevron channel for the mud.
    shoulder, centre_blocks = [], []
    for i in range(36):
        for s in (-1, 1):
            for outer in (False, True):
                a = (i + (.45 if outer else .0)) * math.tau / 36
                out = radial(a)
                tangent = RIGHT.cross(out)
                tilt = s * (.81 if outer else .23)
                u = RIGHT * math.cos(tilt) - out * math.sin(tilt)
                v = RIGHT * math.sin(tilt) + out * math.cos(tilt)
                phi = s * (.26 if i % 2 else -.15)
                dx = u * math.cos(phi) + tangent * math.sin(phi)
                fwd = dx.cross(v)
                r = .249 if outer else .274
                offset = width * s * (.90 if outer else .32)
                c = at + out * r + RIGHT * offset
                half = (.24 if outer else .27) * width
                # A broad base, a flat wear surface and a clipped biting
                # edge. Three rings per lug instead of a bevel modifier.
                rows = []
                height = .015 if outer else .013
                for level, scale in ((-.012, 1.07), (.009, 1), (height, .78)):
                    rows.append([c + v * level + dx * (x * half * scale) +
                                 fwd * (z * .014 * scale)
                                 for x, z in [(-1, -1), (1, -1), (1, 1),
                                              (-1, 1)]])
                (shoulder if outer else centre_blocks).append(skin(rows))
    g.add("Shoulder knobs", "rubber", merge(*shoulder), smooth=False)
    blocks = g.add("Drive blocks", "rubber", merge(*centre_blocks),
                   smooth=False)
    # Only the contact faces collect pale road dust, not the tread grooves.
    blocks.data.materials.append(mat["lug"])
    for face in blocks.data.polygons:
        if all(i % 12 >= 8 for i in face.vertices):
            face.material_index = 1
    g.add("Anodised rim", "rim", ring(at, rim, .011, .66 * width, 48, 8))
    g.add("Bead lips", "alloy", merge(*[
        ring(at + RIGHT * s * width * .60, rim + .002, .0031, .0028, 40, 4)
        for s in (-1, 1)]))
    g.add("Sidewall bead", "rubber", merge(*[
        ring(at + RIGHT * s * width * .95, centre - .012, .003, .0024, 40, 4)
        for s in (-1, 1)]))
    g.add("Spool", "rim", drum(at, [
        (-.058, .026), (-.042, .029), (-.038, .047), (-.031, .047),
        (-.027, .025), (.027, .025), (.031, .047), (.038, .047),
        (.042, .029), (.058, .026)], 18))
    spokes, nipples = [], []
    for i in range(32):
        s = 1 if i % 2 else -1
        a = i * math.tau / 32
        b = a + (.59 if i % 4 < 2 else -.59)
        socket = at + RIGHT * (s * .035) + radial(a) * .040
        tip = at + RIGHT * (s * .006) + radial(b) * (rim - .006)
        spokes.append(tube([socket, tip], .0022, sides=4, ref=RIGHT))
        nipples.append(tube([tip, tip.lerp(socket, .094)], .0039,
                            sides=5, ref=RIGHT))
    g.add("Crossed spokes", "steel", merge(*spokes))
    g.add("Nipples", "brass", merge(*nipples))
    rotor(g, at, front)
    if not front:
        sprocket(g, at, .091, 32, rear=True)


def rotor(g, at, front):
    # Scalloped stainless disc on six arms. The hub, carrier and edge
    # rotate, while the caliper stays with the corresponding axle.
    side = -1 if front else 1
    r = .117 if front else .096
    centre = at + RIGHT * (side * .062)
    track, arms, bolts = [], [], []
    for i in range(72):
        a = i * math.tau / 72
        wr = r - (.005 if i % 6 in (0, 1) else 0)
        track.append([centre + radial(a) * radius + RIGHT * x
                      for radius, x in [(r - .021, -.003), (wr, -.003),
                                        (wr, .003), (r - .021, .003)]])
        if i % 12 == 0:
            hub = centre + radial(a) * .029
            edge = centre + radial(a + .36) * (r - .017)
            arms.append(plate([hub - .012 * radial(a + 1.57),
                               hub + .012 * radial(a + 1.57),
                               edge + .009 * radial(a + 1.95),
                               edge - .009 * radial(a + 1.95)],
                              RIGHT, .006))
            p = at + radial(a) * .035
            bolts.append(tube([p + RIGHT * (.052 * side),
                               p + RIGHT * (.069 * side)],
                              .005, ref=UP, sides=6))
    g.add("Rotor", "steel", skin(track + [track[0]], False), smooth=False)
    # Punched ventilation slots are recessed marks on the visible face.
    slots = []
    for i in range(24):
        a = (i + .5) * math.tau / 24
        out = radial(a)
        c = centre + out * (r - .012) + RIGHT * (.0036 * side)
        slots.append(slab(c, (.001, .0035, .006),
                          (RIGHT, out, RIGHT.cross(out))))
    g.add("Rotor vents", "frame", merge(*slots), smooth=False)
    g.add("Disc spider", "titanium", merge(*arms, ring(
        centre, .032, .011, .005, 24, 5)))
    g.add("Rotor bolts", "alloy", merge(*bolts), smooth=False)


def sprocket(g, at, r, count, rear=False):
    c = at - RIGHT * .078
    rows = []
    for i in range(count * 3):
        v = radial(math.tau * i / (count * 3))
        edge = r + (.004 if i % 3 == 1 else -.003)
        rows.append([c + v * radius + RIGHT * x
                     for radius, x in [(r * .75, -.004), (edge, -.004),
                                       (edge, .004), (r * .75, .004)]])
    g.add("Teeth", "titanium", skin(rows + [rows[0]], False), smooth=False)
    if rear:
        g.add("Sprocket webs", "rim", merge(*[
            tube([c + radial(i) * .02, c + radial(i + .41) * .074], .010,
                 sides=6)
            for i in [j * math.tau / 6 for j in range(6)]]))
    g.add("Boss", "alloy", drum(c, [(-.008, .029), (.006, .031)], 12))


def mirror(v, s):
    return V((v.x * s, v.y, v.z))


def panel(g, name, colour, s, x, outline, thickness=.008, edge=.002):
    """Flat side panel. Coordinates on the drawing are (forward, up)."""
    face = [V((s * x, y, z)) for z, y in outline]
    obj = g.add(name, colour, plate(face, RIGHT * s, thickness), edge,
                smooth=bool(edge))
    if colour == "tangerine" and g.body["moppe_mesh"] == "chassis":
        # Boot and knee scuffs run fore-aft. The exposed lower lip wears
        # through to matte primer; keep the shoulders glossy.
        mesh = obj.data
        wear = mesh.attributes.new("wear", "FLOAT", "CORNER")
        film = mesh.uv_layers.new(name="film")
        bottom = min(y for z, y in outline)
        for loop in mesh.loops:
            z, y = outline[loop.vertex_index % len(outline)]
            film.data[loop.index].uv = (z, y * s)
            wear.data[loop.index].value = max(.04, .56 - (y - bottom) * 5)


def number(g, origin, right, up, size):
    """Slanted 17, readable from either side. The plate has a local frame."""
    out = up.cross(right)
    digits = [
        [(-.55, .24), (-.34, .5), (-.11, .5), (-.11, -.5),
         (-.37, -.5), (-.37, .15), (-.55, .00)],
        [(-.038, .50), (.53, .50), (.53, .29), (.26, -.5),
         (.0, -.5), (.26, .27), (-.038, .27)],
    ]
    g.add("Race 17", "ink", merge(*[
        plate([origin + (-right * (x + .13 * y) + up * y) * size
               for x, y in glyph],
              out, .002) for glyph in digits]), smooth=False)


def cradle(g):
    g.bar("Headstock", "frame", [HEAD - FORK * .074, HEAD + FORK * .112],
          .036, 12)
    g.bar("Backbone", "frame", [HEAD, (0, .445, .203), (0, .382, .010),
                                SHOCK_TOP], .044)
    g.bar("Downtube", "frame", [HEAD, (0, .390, .304), (0, .214, .261)], .038)
    g.add("Undertray", "alloy", sections([
        (-.16, -.039, .061, .016), (-.11, -.052, .083, .012),
        (.135, -.046, .102, .017), (.219, .004, .094, .021),
        (.25, .068, .071, .013)]), .006)
    for s in (-1, 1):
        # The two main spars flare around the cylinder head and taper
        # back in to the swingarm bearings.
        g.add("Forged spar", "alloy", loft([
            (V((s * x, y, z)), d, h) for x, y, z, d, h in [
                (.023, .506, .348, .020, .030), (.078, .412, .23, .021, .051),
                (.108, .349, .075, .026, .057),
                (.107, .276, -.039, .024, .054),
                (.093, .167, -.113, .021, .045),
                (.091, .045, -.129, .018, .036)
            ]], RIGHT, sides=8, turn=math.pi / 8), .003)
        g.bar("Cradle", "titanium", [
            (s * .014, .234, .266), (s * .062, .174, .259),
            (s * .075, .023, .196), (s * .077, -.019, .136),
            (s * .077, -.025, -.090), (s * .092, .052, -.129)], .019)
        g.bar("Seat rails", "frame", [
            (s * .079, .340, .064), (s * .091, .437, -.131),
            (s * .086, .475, -.394), (s * .048, .554, -.662)], .018)
        g.bar("Tail stay", "titanium", [(s * .091, .157, -.121),
                                        (s * .079, .492, -.479)], .012)
        panel(g, "Heel plate", "resin", s, .119, [
            (-.208, .133), (-.082, .182), (-.048, .077), (-.090, -.006),
            (-.147, .006)], .031, .005)
        g.bar("Swingarm bolt", "steel", [PIVOT + RIGHT * s * .111,
                                         PIVOT + RIGHT * s * .125], .022, 6)
        g.bar("Foot rest", "cast", [(s * .091, -.029, -.102),
                                    (s * .222, -.029, -.102)], .017, 8)
        g.box("Peg", "rim", mirror(PEG, s) - UP * .013, (.104, .021, .055),
              .005)
        for i in range(-2, 3):
            g.box("Cleat", "alloy", mirror(PEG, s) + RIGHT * i * .020,
                  (.009, .008, .049))


def engine(g):
    # A canted, liquid-cooled single. The paired castings stand proud
    # of the central crankcase, with machined lips and socket bolts.
    centre = V((0, .086, .051))
    g.add("Crankcase", "cast", drum(centre, [
        (-.115, .073), (-.091, .118), (-.042, .125),
        (.066, .119), (.096, .110), (.111, .074)], 18), .005)
    for s in (-1, 1):
        r = .083 if s > 0 else .069
        case = centre + V((s * .106, .009, s * -.012))
        g.add("Seal", "charcoal", drum(case, [(-.009, r), (.009, r)], 20))
        g.add("Clutch" if s > 0 else "Ignition", "magnesium",
              drum(case, [(s * d, h * r) for d, h in [
                  (.005, 1), (.021, 1), (.030, .91), (.033, .87),
                  (.034, .66), (.040, .62), (.042, .16)]], 20))
        g.add("Lip", "titanium",
              ring(case + RIGHT * s * .033, r * .69, .002, .003, 20, 4))
        for i in range(7):
            p = case + radial((i + .3) * math.tau / 7) * r * .955
            g.bar("Hex socket", "alloy", [p, p + RIGHT * s * .029], .006, 6)
        p = centre + V((s * .094, .06, .10))
        g.add("Coolant pump", "cast", drum(p, [
            (s * -.020, .042), (s * .027, .039), (s * .033, .027)]))
        g.bar("Coolant return", "rubber", [
            p + UP * .024, (s * .116, .238, .207),
            (s * .113, .258, .278)], .012)
    axis = V((0, 1, .36)).normalized()
    z = RIGHT.cross(axis)
    g.box("Barrel", "titanium", centre + axis * .145, (.14, .173, .155),
          .021, (RIGHT, axis, z))
    for i in range(6):
        g.box("Cooling fin", "cast", centre + axis * (.112 + .018 * i),
              (.172, .009, .166), .002, (RIGHT, axis, z))
    g.box("Head", "magnesium", centre + axis * .248, (.178, .070, .189),
          .012, (RIGHT, axis, z))
    g.bar("Intake", "resin", [(0, .305, .10), (0, .275, -.018),
                              (0, .352, -.148)], .043)
    g.box("Throttle body", "cast", (0, .288, .012), (.113, .106, .064), .014)
    # Leave daylight through each radiator scoop.
    for s in (-1, 1):
        rc = V((s * .110, .334, .267))
        g.box("Radiator", "charcoal", rc, (.094, .198, .045),
              .007, (RIGHT, axis, z))
        g.add("Radiator louvres", "cast", merge(*[
            slab(rc + z * .025 + axis * (i * .021), (.044, .003, .008),
                 (RIGHT, axis, z)) for i in range(-4, 5)]), smooth=False)
        for i in (-1, 1):
            g.box("Radiator side", "frame", rc + RIGHT * i * .045,
                  (.008, .20, .060), .002, (RIGHT, axis, z))


def exhaust(g):
    # Route around the right spar and tuck the silencer under the tail.
    header = [
        (.007, .304, .194), (.008, .298, .228), (.017, .247, .245),
        (.058, .211, .242), (.108, .201, .224), (.138, .211, .179),
        (.143, .229, .127), (.140, .250, .025), (.141, .251, -.079),
        (.146, .269, -.172), (.147, .311, -.265), (.151, .369, -.394),
        MUFFLER]
    g.bar("Header", "bronze", header[:9], .024, 10)
    g.bar("Mid pipe", "titanium", header[7:], .026, 10)
    for z, y in [(.100, .233), (-.006, .251), (-.143, .265)]:
        g.bar("Weld", "magnesium", [(.141, y, z), (.141, y, z + .007)], .0265)
    panel(g, "Heat shield", "rim", 1, .174, [
        (-.194, .309), (-.141, .302), (.048, .273), (.074, .247),
        (-.077, .224), (-.159, .230)], .013, .004)
    for i in range(3):
        panel(g, "Heat slot", "charcoal", 1, .176, [
            (z - i * .048, y + i * .004) for z, y in [
                (.016, .251), (-.005, .268), (-.035, .271), (-.014, .249)]],
            .003, 0)
    axis = (EXHAUST - V(header[-1])).normalized()

    def tail(name, metal, profile):
        g.add(name, metal, loft([
            (EXHAUST - axis * d, r, 1.15 * r) for d, r in profile],
            RIGHT, 12))

    tail("Muffler", "alloy", [
        (.368, .021), (.323, .053), (.305, .057), (.107, .055), (.084, .052)])
    tail("Outlet cone", "rim", [
        (.094, .055), (.073, .054), (.028, .028), (.009, .027)])
    for d in (.313, .094):
        tail("Clamp", "titanium", [(d - .008, .058), (d + .008, .058)])
    tail("Pipe", "steel", [(.020, .026), (.002, .026), (.0, .022)])
    tail("Throat", "charcoal", [(.001, .020), (-.001, .020)])


def swingarm(coll, m):
    g = Group(coll, m, "swingarm", PIVOT, "swingarm_pivot")
    g.add("Cross tube", "alloy", drum(PIVOT, [(-.085, .034), (.085, .034)]))
    g.box("Bridge", "cast", (0, .056, -.240), (.212, .061, .092), .013)
    g.bar("Rocker", "frame", [(0, .056, -.242), SHOCK_FOOT], .024)
    for s in (-1, 1):
        panel(g, "Swingarm", "alloy", s, .108, [
            (-.648, .012), (-.637, .026), (-.346, .072), (-.174, .115),
            (-.115, .102), (-.094, .038), (-.590, -.023), (-.641, -.018)],
            .021, .005)
        panel(g, "Recess", "cast", s, .109, [
            (-.553, .014), (-.247, .076), (-.168, .069), (-.226, .036),
            (-.525, .001)], .003, 0)
        g.box("Adjuster", "titanium", (s * .109, 0, -.606),
              (.013, .039, .065), .004)
        g.bar("Axle nut", "steel", [(s * .055, 0, -.61),
                                    (s * .124, 0, -.61)], .015, 6)
    g.box("Rear caliper", "rim", (.068, .057, -.546),
          (.056, .051, .080), .012)
    g.bar("Brake line", "rubber", [
        (.078, .064, -.550), (.089, .067, -.412), (.092, .104, -.219),
        (.107, .144, -.138)], .005, 5)
    sprocket(g, PIVOT, .037, 14)
    # Both sprocket axes are fixed in the swingarm's local frame.
    # Solve their common tangents so the chain follows suspension travel.
    delta = PIVOT - REAR
    pitch = math.atan2(delta.y, delta.z)
    angle = math.asin((.091 - .037) / delta.length)
    rollers = []
    for side in (-1, 1):
        n = radial(-pitch + side * angle) * side
        a = REAR - RIGHT * .078 + n * .094
        b = PIVOT - RIGHT * .078 + n * .040
        g.bar("Chain", "rim", [a, b], .008, 6)
        for i in range(24):
            p = a.lerp(b, (i + .5) / 24)
            rollers.append(slab(p, (.009, .004, .006),
                           (RIGHT, n, n.cross(RIGHT))))
    g.add("Links", "titanium", merge(*rollers), smooth=False)
    panel(g, "Chain skate", "resin", -1, .098, [
        (-.544, -.005), (-.426, .009), (-.427, -.076), (-.506, -.106)],
        .031, .006)


def shock(coll, m):
    top = Group(coll, m, "shock_body", SHOCK_TOP, "shock_top")
    foot = Group(coll, m, "shock_shaft", SHOCK_FOOT, "shock_bottom")
    down = SHOCK_AXIS
    side = down.cross(RIGHT)
    for g in (top, foot):
        g.add("Eye", "cast", drum(g.origin, [(-.037, .023), (.037, .023)]))
        g.add("Pivot", "steel", drum(g.origin, [(-.042, .011),
              (.042, .011)], 6))
    top.bar("Damper", "rim", [SHOCK_TOP, SHOCK_TOP + down * .25], .027, 12)
    top.bar("Lockring", "brass", [SHOCK_TOP + down * .042,
                                  SHOCK_TOP + down * .059], .046, 12)
    foot.bar("Shaft", "steel", [SHOCK_FOOT, SHOCK_FOOT - down * .215], .014,
             10)
    foot.bar("Collar", "frame", [SHOCK_FOOT - down * .039,
                                 SHOCK_FOOT - down * .052], .045, 12)
    # The renderer resizes only the spring along this strut's axis.
    spring = Group(coll, m, "spring", SPRING_TOP, "spring_top")
    pts = []
    for i in range(97):
        a = i * math.tau / 12
        p = SPRING_TOP.lerp(SPRING_FOOT, i / 96)
        pts.append(p + (RIGHT * math.cos(a) + side * math.sin(a)) * .040)
    spring.bar("Coil", "signal", pts, .008, 6, down)


def body(g):
    g.add("Airbox", "resin", sections([
        (-.515, .502, .060, .045), (-.319, .428, .109, .089),
        (-.19, .401, .088, .103), (-.081, .408, .081, .090)]), .009)
    g.add("Tail underside", "resin", sections([
        (-.866, .587, .072, .020), (-.722, .549, .094, .024),
        (-.567, .502, .103, .021), (-.416, .464, .080, .027)]), .005)
    # A domed ruby lens centred on the game's tail light.
    lamp = V((0, .585, -.876))
    g.bar("Stop housing", "charcoal", [lamp + FORWARD * .056, lamp], .051, 20)
    g.add("Stop rim", "steel", torus(lamp, FORWARD, UP, .046, (.006, .008)))
    g.add("Stop light", "stop", loft([(lamp - FORWARD * d, r, r)
          for d, r in [(0, .043), (.014, .040), (.024, .024)]], UP, 20))
    g.add("Tail", "tangerine", sections([
        (-.863, .584, .083, .024), (-.810, .597, .098, .030),
        (-.712, .577, .106, .022), (-.586, .545, .119, .031),
        (-.458, .515, .103, .037), (-.310, .482, .101, .038)]), .005)
    # The bent carrier doubles as a grab rail at the two lift points.
    for z in (-.645, -.735, -.825, -.915):
        g.bar("Carrier slat", "steel", [(-.118, .655, z), (.118, .655, z)],
              .008)
    for s in (-1, 1):
        p = mirror(GRAB, s)
        g.bar("Carrier rail", "steel", [p, (s * .118, .633, -.628),
              (s * .118, .655, -.645), (s * .118, .655, -.915),
              (s * .118, .634, -.906), (s * .085, .58, -.812)], .011, 8, RIGHT)
        g.bar("Strap mount", "steel", [p - RIGHT * s * .017,
              p + RIGHT * s * .014],
              .008, 6)
    g.add("Cell", "resin", sections([
        (-.117, .428, .075, .065), (.053, .454, .126, .100),
        (.155, .488, .118, .100), (.255, .527, .085, .064)]), .014)
    g.add("Tank cover", "tangerine", sections([
        (-.064, .486, .091, .032), (.078, .517, .134, .071),
        (.168, .530, .114, .084), (.239, .536, .085, .074),
        (.284, .552, .061, .038)]), .007)
    g.bar("Filler", "charcoal", [(0, .593, .198), (0, .627, .198)], .041, 16)
    g.bar("Cap", "alloy", [(0, .623, .198), (0, .634, .198)], .033, 8)
    g.bar("Breather", "resin", [(0, .63, .198), (.004, .665, .208),
                                (.011, .673, .245), (0, .621, .293)], .006, 6)
    # Gripper vinyl and the transverse ribs follow the saddle's dip.
    saddle = [(-.659, .567, .062, .015), (-.570, .555, .090, .042),
              (-.432, .539, .106, .047), (-.280, .522, .104, .040),
              (-.195, .514, .098, .043), (-.107, .518, .090, .044),
              (.019, .547, .081, .044), (.082, .573, .073, .035),
              (.147, .597, .059, .022)]
    g.add("Saddle", "foam", sections(saddle), .008)
    for z, h, w, d in saddle[1:-1]:
        g.bar("Grip rib", "grip", [
            V((x * w, h + d * y, z)) for x, y in [
                (-.96, .5), (-.82, .88), (-.58, .99), (.58, .99),
                (.82, .88), (.96, .5)]], .005, 5, FORWARD)
    for s in (-1, 1):
        g.bar("Piping", "porcelain", [(w * s, h + d * .36, z)
              for z, h, w, d in saddle], .004, 6, RIGHT)
        panel(g, "Rear cowl", "tangerine", s, .125, [
            (-.696, .574), (-.461, .539), (-.211, .494), (-.120, .451),
            (-.226, .299), (-.372, .350), (-.612, .509)], .043, .008)
        panel(g, "Number board", "porcelain", s, .129, [
            (-.314 + .096 * math.cos(a), .431 + .064 * math.sin(a))
            for a in (i * math.tau / 24 for i in range(24))], .006, .002)
        number(g, V((s * .132, .431, -.314)), FORWARD * s, UP, .084)
        panel(g, "Shroud root", "undercut", s, .131, [
            (-.109, .487), (.066, .565), (.195, .553), (.269, .434),
            (.176, .316), (.038, .368)], .042, .008)
        panel(g, "Return", "ink", s, .146, [
            (-.041, .467), (.156, .520), (.316, .465), (.191, .316),
            (.128, .305), (-.006, .403)], .030, .004)
        panel(g, "Shroud", "tangerine", s, .168, [
            (-.104, .463), (-.067, .512), (.062, .572), (.157, .59),
            (.244, .572), (.312, .521), (.338, .453), (.317, .387),
            (.27, .355), (.17, .346), (.02, .372), (-.078, .418)], .051, .015)
        panel(g, "Tank inset", "porcelain", s, .171, [
            (-.061, .462), (-.03, .493), (.076, .54), (.156, .553),
            (.226, .539), (.28, .498), (.295, .45), (.278, .41),
            (.235, .39), (.157, .386), (.038, .406), (-.036, .437)], .007, .003)
        for z in (.081, .212):
            g.bar("Dzus", "alloy", [(s * .167, .47, z),
                  (s * .176, .47, z)], .007, 6)


def steering(coll, m):
    g = Group(coll, m, "steering", HEAD, "steering_head")
    low = Group(coll, m, "fork_sliders", FRONT)
    front = RIGHT.cross(FORK)
    for h in (.113, -.066):
        g.box("Yoke", "frame", HEAD + FORK * h, (.241, .039, .079), .009,
              (RIGHT, FORK, front))
    for s in (-1, 1):
        p = FRONT + RIGHT * (s * .095)
        for start, end, r, colour in [
                (.246, .695, .031, "brass"), (.25, .275, .033, "titanium"),
                (.492, .53, .035, "rim"), (.662, .691, .035, "rim"),
                (.697, .712, .027, "alloy"), (.712, .723, .020, "brass")]:
            g.bar("Stanchion", colour, [p + FORK * start, p + FORK * end], r,
                  12)
        low.bar("Slider", "steel", [p, p + FORK * .397], .023, 12)
        low.bar("Foot", "cast", [p - FORK * .016, p + FORK * .068], .030, 10)
        low.bar("Axle", "rim", [FRONT, FRONT + RIGHT * s * .131], .017, 6)
        # Leave space for the outer fork to slide inside the plastic guards.
        guard = p + front * .043
        low.add("Guard", "porcelain", loft([
            (guard + FORK * h, w, r) for h, w, r in [
                (.045, .016, .009), (.075, .034, .015), (.236, .043, .012),
                (.26, .034, .008)]], RIGHT, 8), .003)
        low.box("Fork flash", "tangerine", guard + FORK * .161 + front * .012,
                (.041, .141, .009), .004, (RIGHT, FORK, front))
        for i in range(3):
            low.box("Speed lines", "ink",
                    guard + FORK * (.180 + i * .016) + front * .017,
                    (.042 - .008 * i, .009, .004), 0, (RIGHT, FORK, front))
    g.bar("Upper hose", "rubber", [
        (-.078, .556, .35), (-.136, .494, .371), (-.135, .307, .456),
        (-.121, .233, .52)], .005, 6)
    low.box("Brake caliper", "rim", (-.072, .043, .515),
            (.058, .090, .052), .012)
    low.bar("Brake bridge", "cast", [
        (-.088, .014, .61), (-.088, .066, .552), (-.086, .072, .525)], .013)
    low.bar("Lower hose", "rubber", [
        (-.101, .062, .521), (-.134, .090, .53), (-.125, .19, .512),
        (-.119, .235, .518)], .005, 6)
    # The pressed guard travels with the sliders, concentric with the tyre.
    arc = [radial(math.radians(a)) for a in range(-30, 61, 5)]
    low.add("Fender", "tangerine", skin([
        [FRONT + RIGHT * x + out * r for x, r in [
            (-.056, .292), (-.05, .29), (-.043, .308), (0, .315),
            (.043, .308), (.05, .29), (.056, .292), (.053, .316),
            (.034, .325), (0, .328), (-.034, .325), (-.053, .316)]]
        for out in arc]))
    for s in (-1, 1):
        low.bar("Rolled lip", "steel", [FRONT + RIGHT * s * .054 + out * .293
                for out in arc], .004, 5, RIGHT)
        low.bar("Fender stay", "alloy", [
            FRONT + RIGHT * s * .083 + FORK * .19 + front * .047,
            FRONT + RIGHT * s * .053 + FORK * .30 + front * .064], .009)
        g.bar("Lamp ear", "frame", [HEAD + FORK * .06 + RIGHT * s * .095,
              LIGHT - FORWARD * .055 + RIGHT * s * .082], .014)
    g.add("Lamp shell", "tangerine", loft([
        (LIGHT + FORWARD * z, r, r) for z, r in [
            (-.132, .034), (-.109, .067), (-.073, .087),
            (-.038, .094), (-.013, .093)]], UP, 28))
    g.add("Bezel", "steel", torus(LIGHT - FORWARD * .012, FORWARD, UP,
                                    .085, (.011, .015), 32, 8))
    g.add("Daylight", "headlamp", loft([
        (LIGHT + FORWARD * z, r, r) for z, r in [
            (-.012, .079), (0, .072), (.008, .045)]], UP, 28))
    bars(g)


def bars(g):
    g.box("Dashboard", "rim", (0, .695, .282), (.148, .045, .080), .012)
    g.box("Display", "glass", (0, .719, .282), (.128, .009, .063), .004)
    g.box("Tach", "readout", (0, .724, .299), (.095, .003, .004))
    g.bar("Handlebar", "rim", [(-.127, .693, .257), (.127, .693, .257)], .018)
    g.bar("Pad", "foam", [(-.107, .770, .237), (.107, .770, .237)], .035, 10)
    for s in (-1, 1):
        g.bar("Clamp", "alloy", [(s * .041, .611, .307),
                                 (s * .041, .694, .256)], .021)
        g.bar("Riser", "rim", [
            (s * .106, .692, .257), (s * .138, .701, .253),
            (s * .182, .760, .235),
            (s * .226, .777, .210), (s * .390, .777, .154)], .015, 10, UP)
        g.bar("Brace", "alloy", [(0, .770, .237),
              (s * .191, .770, .228)], .011)
        g.bar("Tie", "tangerine", [(s * .073, .770, .237),
                                   (s * .089, .770, .237)], .036, 10)
        grip = mirror(GRIP, s)
        axis = V((s, 0, -.335)).normalized()
        for a, b, r, c in [
                (-.095, -.068, .029, "frame"), (-.068, .071, .020, "grip"),
                (-.067, -.060, .032, "rubber"), (.067, .080, .022, "rim")]:
            g.bar("Grip", c, [grip + axis * a, grip + axis * b], r, 10)
        g.bar("Lever", "alloy", [
            (s * .233, .776, .226), (s * .259, .766, .259),
            (s * .365, .761, .218)], .007, 6, UP)
        g.bar("Bark buster", "frame", [
            (s * .198, .769, .228), (s * .242, .772, .314),
            (s * .374, .759, .270), (s * .413, .764, .210),
            (s * .408, .777, .151)],
            .009, 6, UP)
        g.add("Handguard", "tangerine", loft([
            (V((s * x, y, z)), h, w) for x, y, z, h, w in [
                (.222, .784, .313, .018, .009), (.259, .773, .322, .041, .013),
                (.374, .769, .276, .047, .016), (.405, .765, .233, .026, .008),
                (.411, .770, .192, .013, .006)]], UP, 8), .004)
        g.bar("Guard stripe", "porcelain", [
            (s * .251, .784, .333), (s * .288, .786, .325),
            (s * .377, .779, .289)], .006, 5, UP)
        g.bar("Hydraulics", "rubber", [
            (s * .241, .78, .228), (s * .21, .827, .256),
            (s * .115, .838, .277), (s * .074, .815, .289),
            (s * .054, .753, .295), (s * .065, .643, .333),
            (s * .072, .538, .357)], .005, 6, UP)


def helmet(coll, m):
    """The hiker's neck is the pivot. Sculpt around the ears in build.py."""
    g = Group(coll, m, "helmet", V((0, -.153, -.036)))
    # Place the helmet at the end of the saddle for the modeller. It
    # follows the rider in play and stays out of the empty bike portrait.
    g.body.location = (0, .39, .584)

    def bowl(rows):
        return loft([(V((0, y, z)), w, d) for y, z, w, d in rows], RIGHT, 20)

    g.add("Neck roll", "foam", bowl([
        (-.112, .003, .084, .093), (-.097, -.004, .112, .117),
        (-.063, -.004, .117, .127), (.012, .009, .121, .137)]))
    g.add("Shell", "porcelain", bowl([
        (-.091, -.021, .096, .116), (-.072, -.021, .113, .126),
        (-.011, -.014, .125, .139), (.055, -.015, .124, .144),
        (.094, -.020, .113, .131), (.128, -.021, .091, .106),
        (.152, -.024, .053, .069), (.159, -.026, .018, .021)]))
    g.add("Ridge", "ink", sections([
        (-.159, .062, .060, .009), (-.146, .089, .059, .012),
        (-.124, .116, .049, .008), (-.101, .135, .043, .012),
        (-.039, .157, .041, .009), (.038, .150, .043, .010),
        (.087, .125, .055, .012), (.119, .093, .069, .009)]), .005)
    for x in (-.023, .023):
        g.box("Rear vent", "charcoal", (x, .076, -.155),
              (.031, .013, .008), .003)
    g.add("Rear flash", "tangerine", bowl([
        (-.077, -.022, .113, .126), (-.061, -.021, .120, .133),
        (-.035, -.017, .124, .139)]))
    g.add("Rear trim", "ink", bowl([
        (-.055, -.020, .123, .135), (-.050, -.020, .124, .136)]))
    g.add("Peak", "tangerine", sections([
        (-.006, .080, .114, .007), (.057, .083, .124, .023),
        (.106, .092, .128, .021), (.174, .100, .118, .016),
        (.222, .110, .093, .007)]), .004)
    g.add("Peak shade", "ink", sections([
        (.098, .074, .118, .008), (.177, .090, .112, .005),
        (.221, .104, .089, .003)]))
    g.add("Chin bar", "tangerine", sections([
        (-.056, -.047, .096, .030), (.017, -.052, .114, .048),
        (.067, -.072, .106, .039), (.134, -.076, .084, .041),
        (.173, -.063, .052, .045), (.185, -.053, .040, .032)]), .006)
    g.box("Chin vent", "charcoal", (0, -.062, .182), (.078, .058, .019), .008)
    for i in range(-2, 3):
        g.box("Grid", "rim", (i * .012, -.062, .193), (.005, .046, .006))
    # Wrap the goggles around the temples. Arch both edges at the bridge.

    def lens(name, colour, half_width, extent, depth, offset):
        rows = []
        for j in range(-6, 7):
            a = j * math.pi / 15
            x = math.sin(a) * half_width
            z = .040 + depth * math.cos(a)
            y = .015 + offset
            arch = max(0, 1 - abs(j) * .68) * .018
            rows.append([V((x, y + v * extent + rise, z + dz)) for v, rise,
                        dz in [
                (-1, arch, -.024), (-1, arch, -.006), (-.78, arch, 0),
                (.70, 0, .002), (1, 0, -.004), (1, 0, -.024)]])
        g.add(name, colour, skin(rows))
    lens("Gasket", "foam", .130, .053, .115, 0)
    lens("Frame", "ink", .122, .048, .125, 0)
    lens("Iridium", "visor", .113, .039, .132, 0)
    g.add("Goggle strap", "ink", bowl([
        (-.001, -.017, .127, .144), (.045, -.017, .127, .147)]))
    g.add("Band", "porcelain", bowl([
        (.026, -.017, .129, .146), (.034, -.017, .129, .148)]))
    for s in (-1, 1):
        panel(g, "Cheek", "porcelain", s, .116, [
            (-.042, .001), (.036, .054), (.085, -.010), (.052, -.079),
            (-.029, -.067)], .023, .004)
        panel(g, "Cheek flash", "tangerine", s, .120, [
            (-.060, .004), (.048, .019), (.072, -.002), (.024, -.027),
            (-.033, -.071)], .013, .003)
        panel(g, "Cheek vent", "ink", s, .123, [
            (-.037, -.047), (.038, -.012), (.028, -.043)], .007, 0)
        panel(g, "Peak mount", "tangerine", s, .125, [
            (-.031, .055), (-.016, .087), (.071, .102), (.11, .076),
            (.045, .045), (-.012, .042)], .031, .004)
        g.bar("Hinge", "rim", [(s * .107, .066, .014),
              (s * .131, .066, .014)], .018, 10)
        g.bar("Hinge bolt", "steel", [(s * .124, .066, .014),
                                      (s * .133, .066, .014)], .009, 6)
        g.bar("Peak stripe", "porcelain", [
            (s * .078, .105, .075), (s * .064, .113, .118),
            (s * .048, .116, .174), (s * .040, .117, .216)], .005, 5)
    for obj in g.body.children:
        obj.hide_render = True


def jets(coll, m, chassis):
    for s, tag in ((-1, "left"), (1, "right")):
        p = mirror(JET, s)
        chassis.bar("Jet socket", "rim", [p, p + UP * .076,
                                          (s * .103, .036, -.176)], .029)
        chassis.bar("Coupling", "brass", [p + UP * .004, p + UP * .016], .033)
        n = assembly(f"nozzle_{tag}", coll, p,
                     mesh="nozzle" if s > 0 else None, point=f"nozzle_{tag}")
        n.rotation_euler = (math.radians(90), 0, 0)
        part(n, "Bell", loft([
            (FORWARD * d, r, r) for d, r in [
                (-.01, .021), (.025, .022), (.08, .041), (.09, .041),
                (.089, .034), (.035, .017)]], UP, 12), m["titanium"], levels=0)
        part(n, "Throat", tube([FORWARD * .034, FORWARD * .04],
                               .019, sides=12), m["charcoal"], levels=0)


def build():
    bpy.ops.wm.read_factory_settings(use_empty=True)
    coll = bpy.data.collections.new("Moppe MX 17")
    bpy.context.scene.collection.children.link(coll)
    m = paints()
    for key in ("tangerine", "undercut"):
        m[key]["moppe_repaint"] = "body"
    m["rim"]["moppe_repaint"] = "rim"
    # The grain tile supplies the pebbled relief of moulded rubber too.
    # The BSDF distinguishes dry rubber, worn tread and sealed upholstery.
    for key in ("foam", "grip", "rubber", "lug"):
        m[key]["moppe_surface"] = "leather"
    for key in ("alloy", "titanium", "magnesium", "cast", "frame", "rim",
                "bronze", "brass", "steel"):
        m[key]["moppe_surface"] = "metal"
    for front in (False, True):
        wheel(coll, m, front)
        wheel(coll, m, front, far=True)
    swingarm(coll, m)
    shock(coll, m)
    g = Group(coll, m, "chassis")
    cradle(g)
    engine(g)
    exhaust(g)
    body(g)
    jets(coll, m, g)
    steering(coll, m)
    helmet(coll, m)
    points = {"spring_bottom": SPRING_FOOT, "muffler_inlet": MUFFLER,
              "saddle": SEAT, "headlight": LIGHT, "muffler_tip": EXHAUST,
              "fork_top": HEAD + FORK * .10}
    for s, tag in ((-1, "left"), (1, "right")):
        points["grab_" + tag] = mirror(GRAB, s)
        points["clamp_" + tag] = mirror(YOKE, s)
        points["peg_" + tag] = mirror(PEG, s)
        points["grip_" + tag] = mirror(GRIP, s)
    for name, p in points.items():
        assembly(name, coll, p, point=name)
    bpy.ops.wm.save_as_mainfile(filepath=OUT, compress=True)
    print(f"wrote {OUT}: {len(coll.objects)} objects")


if __name__ == "__main__":
    build()
