"""Builds models/x_wing.blend: a brick-built X-Wing, as a Lego set would
build it, at some thirty times the bricks' size.

    Blender -b --factory-startup --python tools/figure/x_wing.py

Every piece keeps a brick's proportions -- a stud pitch of 0.25 m, plates
a tenth of a metre and bricks three plates tall, studs 0.15 m across --
and its rolled edges, so that the seams between pieces read as the
grooves they are. Studs stand on every top face left open. The fuselage
is stacked in courses (a dark base plate, white bricks round a red stripe
course, a grey deck), the nose tapered in wedge courses that slope down
to a grey tip, the cockpit under a smoke canopy with the pilot in it,
and the astromech in its socket behind.

The frame is the game's -- x to the pilot's left, y up, z forward -- with
the origin on the centre line on the ground under the wing hinges' plane
of symmetry. Assemblies: `body`, and the four S-foils, each in the frame
of its hinge (`foil_upper_left` and so on), whose x runs out along the
foil; the game turns them about z to open them into attack position.
Points: each hinge, and in the closed foil's place each cannon's muzzle
and each engine's nozzle.

Rebuilding discards hand edits to the .blend.
"""

import math
import os
import sys
from collections import defaultdict

import bpy

sys.path.insert(0, os.path.dirname(__file__))
from shapes import (V, RIGHT, UP, FORWARD, Cage, assembly, blob,  # noqa
                    finest, loft, material, merge, part, tube)

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
OUT = os.path.join(ROOT, "models", "x_wing.blend")

# A brick's measures, scaled up.
P = 0.25            # stud pitch
PLATE = 0.10        # a plate's height; a brick is three
STUD_R = 0.075
STUD_H = 0.055
# The rolled edge of every piece: two of them meet in a groove twice as
# wide, which the chase camera, 12 m off, still holds.
EDGE = max(0.014, finest(12.0) / 2)

# The S-foils' hinges, either side of the fuselage, the upper and the
# lower foil a plate and more apart when closed.
HINGE_X = 0.76
HINGE_Y = 1.12
HINGE_Z = -1.05
FOIL_GAP = 0.14

PALETTE = {
    "white": (0.94, 0.94, 0.92),
    "red": (0.80, 0.11, 0.10),
    "grey": (0.63, 0.65, 0.67),       # light bluish grey
    "dark": (0.33, 0.35, 0.38),       # dark bluish grey
    "black": (0.08, 0.08, 0.09),
    "yellow": (0.96, 0.78, 0.10),
    "blue": (0.10, 0.34, 0.78),
    "orange": (0.94, 0.44, 0.08),
    "skin": (0.98, 0.84, 0.30),       # a minifigure's yellow
    "smoke": (0.10, 0.11, 0.13),
    "trans_red": (0.95, 0.20, 0.12),
}

# Moulded ABS is glossy; the canopy and the engines' cores are clear
# plastic.
FINISH = {
    "white": dict(roughness=0.3, coat=0.2),
    "red": dict(roughness=0.3, coat=0.2),
    "grey": dict(roughness=0.32, coat=0.2),
    "dark": dict(roughness=0.34, coat=0.2),
    "black": dict(roughness=0.3, coat=0.2),
    "yellow": dict(roughness=0.3, coat=0.2),
    "blue": dict(roughness=0.3, coat=0.2),
    "orange": dict(roughness=0.4),
    "skin": dict(roughness=0.3, coat=0.2),
    "smoke": dict(roughness=0.03, transmission=1.0, ior=1.49,
                  tint=(0.45, 0.47, 0.50)),
    "trans_red": dict(roughness=0.1, transmission=0.5, emission=0.8),
}


def hexa(corners):
    """A six-faced solid on eight corners: the bottom four round, then
    the top four above them."""
    cage = Cage()
    cage.verts = [V(c) for c in corners]
    cage.faces = [[0, 1, 2, 3], [4, 5, 6, 7], [0, 1, 5, 4], [1, 2, 6, 5],
                  [2, 3, 7, 6], [3, 0, 4, 7]]
    centre = sum(cage.verts, V((0, 0, 0))) / 8
    cage.orient(lambda p: centre)
    return cage


def stud(x, y, z):
    """A stud standing on the face at height y, open beneath."""
    c = V((x, y - 0.01, z))
    return loft([(c, STUD_R, STUD_R), (c + UP * (STUD_H + 0.01), STUD_R,
                                       STUD_R)],
                RIGHT, sides=14, close=(False, True))


def round_brick(c, axis, ref, length, r0, r1=None, sides=20):
    """A round piece about `axis` from `c`, `length` long, its radius
    running from r0 to r1."""
    r1 = r0 if r1 is None else r1
    return loft([(c, r0, r0), (c + axis * length, r1, r1)], ref,
                sides=sides)


class Kit:
    """The pieces of one assembly, gathered by colour."""

    def __init__(self, asm, materials):
        self.asm = asm
        self.m = materials
        self.pieces = defaultdict(list)
        self.round = defaultdict(list)
        self.covered = []

    def cover(self, x0, x1, z0, z1, y):
        """Marks a top face at y under another piece: no studs there."""
        self.covered.append((min(x0, x1), max(x0, x1), z0, z1, y))

    def open_at(self, x, y, z):
        return not any(a - 1e-4 < x < b + 1e-4 and c - 1e-4 < z < d + 1e-4
                       and abs(y - h) < 1e-3
                       for a, b, c, d, h in self.covered)

    def studs(self, colour, x0, x1, y, z0, z1, inside=None):
        x0, x1 = min(x0, x1), max(x0, x1)
        nx = round((x1 - x0) / P)
        nz = round((z1 - z0) / P)
        for i in range(nx):
            for k in range(nz):
                x = x0 + (i + 0.5) * P
                z = z0 + (k + 0.5) * P
                if inside and not inside(x, z):
                    continue
                if self.open_at(x, y, z):
                    self.round[colour].append(stud(x, y, z))

    def brick(self, colour, x0, x1, y0, y1, z0, z1, studs=True):
        x0, x1 = min(x0, x1), max(x0, x1)
        self.pieces[colour].append(hexa([
            (x0, y0, z0), (x1, y0, z0), (x1, y0, z1), (x0, y0, z1),
            (x0, y1, z0), (x1, y1, z0), (x1, y1, z1), (x0, y1, z1)]))
        if studs:
            self.studs(colour, x0, x1, y1, z0, z1)

    def wedge(self, colour, corners):
        self.pieces[colour].append(hexa(corners))

    def add(self, colour, cage, rounded=False):
        (self.round if rounded else self.pieces)[colour].append(cage)

    def build(self, prefix):
        for colour, cages in self.pieces.items():
            obj = part(self.asm, f"{prefix}_{colour}", merge(*cages),
                       self.m[colour], levels=0, bevel=EDGE)
            roll(obj, 2)
        for colour, cages in self.round.items():
            obj = part(self.asm, f"{prefix}_{colour}_round", merge(*cages),
                       self.m[colour], levels=0, bevel=EDGE * 0.7)
            roll(obj, 2)


def roll(obj, segments):
    """Rolls only the edges a moulding has: the corners of the pieces,
    not the facets round a stud or a round brick."""
    mod = obj.modifiers["bevel"]
    mod.segments = segments
    mod.limit_method = "ANGLE"
    mod.angle_limit = math.radians(40)


def build():
    bpy.ops.wm.read_factory_settings(use_empty=True)
    scene = bpy.context.scene
    coll = bpy.data.collections.new("x_wing")
    scene.collection.children.link(coll)
    m = {name: material(name, c, emit=name == "trans_red", **FINISH[name])
         for name, c in PALETTE.items()}

    body(coll, m)
    for side, s_name in ((1, "left"), (-1, "right")):
        for up, u_name in ((1, "upper"), (-1, "lower")):
            foil(coll, m, side, up, f"{u_name}_{s_name}")

    os.makedirs(os.path.dirname(OUT), exist_ok=True)
    bpy.ops.wm.save_as_mainfile(filepath=OUT, compress=True)
    print(f"wrote {OUT}: {len(coll.objects)} objects")


# The fuselage, by courses, over the ground at y = 0.
Z_TAIL = -2.75
Z_NOSE = 1.75       # where the nose's wedges begin
Z_TIP = 4.75
W = 0.75            # half the fuselage's width: six studs
Y_BASE = 0.70
Y_STRIPE = 1.10     # the red course
Y_DECK = 1.50


def body(coll, m):
    b = assembly("body", coll, V((0, 0, 0)), mesh="body")
    k = Kit(b, m)

    # Courses of the fuselage, tail to the nose's root.
    k.brick("dark", -W, W, Y_BASE, Y_BASE + PLATE, Z_TAIL, Z_NOSE,
            studs=False)
    k.brick("white", -W, W, 0.80, Y_STRIPE, Z_TAIL, Z_NOSE, studs=False)
    k.brick("red", -W, W, Y_STRIPE, Y_STRIPE + PLATE, Z_TAIL, Z_NOSE,
            studs=False)
    k.brick("white", -W, W, 1.20, Y_DECK, Z_TAIL, -1.25, studs=False)
    # The cockpit's tub: walls either side, a sill ahead.
    for s in (-1, 1):
        k.brick("white", s * 0.50, s * W, 1.20, Y_DECK, -1.25, Z_NOSE,
                studs=False)
    k.brick("white", -0.5, 0.5, 1.20, 1.30, -1.25, Z_NOSE, studs=False)
    k.brick("white", -0.5, 0.5, 1.30, Y_DECK, 1.25, Z_NOSE, studs=False)

    # The deck behind the cockpit: grey plates with a dark tile spine,
    # the astromech's socket in front of them.
    for s in (-1, 1):
        k.brick("grey", s * 0.25, s * W, Y_DECK, Y_DECK + PLATE, Z_TAIL,
                -0.50)
    k.brick("dark", -0.25, 0.25, Y_DECK, Y_DECK + PLATE * 0.6, Z_TAIL,
            -1.25, studs=False)
    k.brick("dark", -0.25, 0.25, Y_DECK, Y_DECK + PLATE * 0.4, -1.25,
            -0.50, studs=False)
    # The cockpit's rim on its walls.
    for s in (-1, 1):
        k.brick("grey", s * 0.50, s * W, Y_DECK, Y_DECK + PLATE, -0.50,
                1.25)
    k.brick("white", -W, W, Y_DECK, Y_DECK + PLATE, 1.25, Z_NOSE)

    # The tail: a dark plate across the back, with two round thrusters.
    k.brick("dark", -0.5, 0.5, 0.80, 1.45, Z_TAIL - PLATE, Z_TAIL,
            studs=False)
    for s in (-1, 1):
        k.add("grey", round_brick(V((s * 0.25, 1.12, Z_TAIL - PLATE)),
                                  -FORWARD, RIGHT, 0.12, 0.16), True)
        k.add("trans_red", round_brick(V((s * 0.25, 1.12,
                                         Z_TAIL - PLATE - 0.12)),
                                       -FORWARD, RIGHT, 0.02, 0.11), True)

    # Greebles along the flanks: dark grilles, yellow plates.
    for s in (-1, 1):
        x0 = s * W
        k.brick("dark", x0, x0 + s * 0.04, 0.84, 1.06, -2.25, -1.25,
                studs=False)
        k.brick("grey", x0, x0 + s * 0.04, 1.24, 1.44, -2.50, -2.00,
                studs=False)
        k.brick("yellow", x0, x0 + s * 0.04, 1.24, 1.44, 0.75, 1.25,
                studs=False)
        k.brick("dark", x0, x0 + s * 0.04, 0.84, 1.06, 0.50, 1.50,
                studs=False)

    nose(k)
    cockpit(b, k, m)
    astromech(b, m)
    gear(k)
    k.build("body")

    # The hinges, and in each closed foil's place its muzzle and nozzle.
    for side, s_name in ((1, "left"), (-1, "right")):
        for up, u_name in ((1, "upper"), (-1, "lower")):
            name = f"{u_name}_{s_name}"
            hinge = hinge_of(side, up)
            assembly(f"hinge_{name}", coll, hinge, point=f"hinge_{name}")
            assembly(f"muzzle_{name}", coll,
                     hinge + V((side * CANNON_X, 0, MUZZLE_Z)),
                     point=f"muzzle_{name}")
            assembly(f"nozzle_{name}", coll,
                     hinge + V((side * ENGINE_X, up * ENGINE_Y, NOZZLE_Z)),
                     point=f"nozzle_{name}")


def nose(k):
    """Wedge courses tapering from the fuselage's six studs to two, the
    top course sloping down to a grey tip."""
    w1 = 0.30

    def half(z):
        return W + (w1 - W) * (z - Z_NOSE) / (Z_TIP - Z_NOSE)

    def course(colour, y0, y1, top_tip=None):
        t1 = y1 if top_tip is None else top_tip
        k.wedge(colour, [
            (-W, y0, Z_NOSE), (W, y0, Z_NOSE), (w1, y0, Z_TIP),
            (-w1, y0, Z_TIP),
            (-W, y1, Z_NOSE), (W, y1, Z_NOSE), (w1, t1, Z_TIP),
            (-w1, t1, Z_TIP)])

    course("dark", Y_BASE, Y_BASE + PLATE)
    course("white", 0.80, Y_STRIPE)
    course("red", Y_STRIPE, Y_STRIPE + PLATE)
    course("white", 1.20, 1.40, top_tip=1.25)
    # The slope's top, its red edging, and a grey sensor plate.
    k.wedge("white", [
        (-W, 1.40, Z_NOSE), (W, 1.40, Z_NOSE), (w1, 1.25, Z_TIP),
        (-w1, 1.25, Z_TIP),
        (-W, Y_DECK + PLATE, Z_NOSE), (W, Y_DECK + PLATE, Z_NOSE),
        (w1, 1.33, Z_TIP), (-w1, 1.33, Z_TIP)])
    for s in (-1, 1):
        a, b = half(2.25), half(4.25)
        k.wedge("red", [
            (s * (a - 0.13), 1.58, 2.25), (s * a, 1.58, 2.25),
            (s * b, 1.36, 4.25), (s * (b - 0.13), 1.36, 4.25),
            (s * (a - 0.13), 1.62, 2.25), (s * a, 1.62, 2.25),
            (s * b, 1.40, 4.25), (s * (b - 0.13), 1.40, 4.25)])
    k.wedge("grey", [
        (-0.25, 1.50, 2.75), (0.25, 1.50, 2.75), (0.25, 1.40, 3.25),
        (-0.25, 1.40, 3.25),
        (-0.25, 1.58, 2.75), (0.25, 1.58, 2.75), (0.25, 1.48, 3.25),
        (-0.25, 1.48, 3.25)])
    # The tip: a grey brick with studs, and a dark cone ahead.
    k.brick("grey", -0.25, 0.25, 0.80, 1.20, Z_TIP, Z_TIP + P)
    k.brick("dark", -0.25, 0.25, Y_BASE, 0.80, Z_TIP, Z_TIP + P,
            studs=False)
    k.add("dark", round_brick(V((0, 1.0, Z_TIP + P)), FORWARD, RIGHT,
                              0.18, 0.12, 0.05), True)


def cockpit(b, k, m):
    """A smoke canopy over the pilot, its frame printed grey."""
    part(b, "canopy", loft([
        (V((0, Y_DECK + 0.02, -0.50)), 0.48, 0.20),
        (V((0, Y_DECK + 0.02, -0.25)), 0.52, 0.44),
        (V((0, Y_DECK + 0.02, 0.45)), 0.52, 0.50),
        (V((0, Y_DECK + 0.02, 1.00)), 0.44, 0.36),
        (V((0, Y_DECK + 0.02, 1.25)), 0.36, 0.20),
    ], RIGHT, sides=16), m["smoke"], levels=2)
    for z, r in ((-0.15, 0.47), (0.55, 0.50)):
        part(b, f"canopy_frame{z}", loft([
            (V((0, Y_DECK, z)), 0.53, r + 0.01),
            (V((0, Y_DECK, z + 0.06)), 0.53, r + 0.01),
        ], RIGHT, sides=20, close=(False, False)), m["grey"], levels=0)
    # The pilot: an orange flight suit and a white helmet with a black
    # visor, sitting low in the tub.
    k.brick("dark", -0.40, 0.40, 1.30, 1.40, -0.50, 1.25, studs=False)
    k.brick("dark", -0.25, 0.25, 1.40, 1.75, -0.50, -0.25, studs=False)
    k.brick("orange", -0.22, 0.22, 1.40, 1.65, -0.25, 0.05, studs=False)
    part(b, "head", tube([V((0, 1.65, -0.10)), V((0, 1.80, -0.10))], 0.11,
                         sides=14), m["skin"], levels=1)
    part(b, "helmet", blob(V((0, 1.84, -0.10)), (0.16, 0.13, 0.16), 14, 8),
         m["white"], levels=1)
    part(b, "helmet_stripe", tube([V((0, 1.80, -0.27)),
                                   V((0, 1.97, -0.10)),
                                   V((0, 1.80, 0.07))], 0.035,
                                  sides=8), m["red"], levels=0)
    part(b, "visor", blob(V((0, 1.80, 0.02)), (0.12, 0.05, 0.05), 10, 5),
         m["black"], levels=1)


def astromech(b, m):
    """The astromech in its socket: a white body and a silver dome with
    blue panels and a black eye."""
    c = V((0, Y_DECK, -0.88))
    part(b, "astromech_body", loft([(c, 0.22, 0.22),
                                    (c + UP * 0.26, 0.22, 0.22)],
                                   RIGHT, sides=18), m["white"], levels=0,
         bevel=0.012)
    part(b, "astromech_band", loft([(c + UP * 0.20, 0.226, 0.226),
                                    (c + UP * 0.25, 0.226, 0.226)],
                                   RIGHT, sides=18, close=(False, False)),
         m["blue"], levels=0)

    def dome(unit, p):
        return p if unit.y >= 0 else V((p.x, p.y * 0.05, p.z))

    top = c + UP * 0.26
    part(b, "astromech_dome", blob(top, (0.22, 0.20, 0.22), 18, 8,
                                   shape=dome), m["grey"], levels=1)
    part(b, "astromech_panel", loft([(top + UP * 0.07, 0.205, 0.205),
                                     (top + UP * 0.11, 0.19, 0.19)],
                                    RIGHT, sides=18, close=(False, False)),
         m["blue"], levels=0)
    part(b, "astromech_eye", blob(top + V((0, 0.13, 0.15)),
                                  (0.045, 0.045, 0.03), 8, 5),
         m["black"], levels=0)


def gear(k):
    """Three legs of stacked bricks on dark feet."""
    for x, z in ((0.0, 2.25), (0.5, -1.75), (-0.5, -1.75)):
        k.brick("grey", x - 0.125, x + 0.125, 0.12, Y_BASE, z - 0.125,
                z + 0.125, studs=False)
        k.brick("dark", x - 0.25, x + 0.25, 0.0, 0.12, z - 0.375,
                z + 0.375, studs=False)


# An S-foil, in its hinge's frame, x out along it.
SPAN = 3.25         # the foil plate's length out from the hinge
Z_LEAD = 0.25
Z_TRAIL_ROOT = -1.75
Z_TRAIL_TIP = -1.00
ENGINE_X = 0.50
ENGINE_Y = 0.33     # the engine's axis over the plate (under, below)
ENGINE_R = 0.27
NOZZLE_Z = -2.02
CANNON_X = 3.375
MUZZLE_Z = 2.70


def hinge_of(side, up):
    return V((side * HINGE_X, HINGE_Y + up * FOIL_GAP, HINGE_Z))


def foil(coll, m, side, up, name):
    """One S-foil: a white plate with red stripes, the engine above it
    (below, for a lower foil), and the cannon at its tip."""
    hinge = hinge_of(side, up)
    a = assembly(f"foil_{name}", coll, hinge, mesh=f"foil_{name}")
    k = Kit(a, m)
    s = side
    # Parts are given in the assembly's own frame, the hinge at its origin.
    o = V((0, 0, 0))

    def at(x, y, z):
        return o + V((s * x, y, z))

    def trail(x):
        return Z_TRAIL_ROOT + (Z_TRAIL_TIP - Z_TRAIL_ROOT) * x / SPAN

    def plate_wedge(colour, x0, x1, y0, y1):
        corners = []
        for y in (y0, y1):
            for x, z in ((x0, trail(x0)), (x1, trail(x1)), (x1, Z_LEAD),
                         (x0, Z_LEAD)):
                corners.append(tuple(at(x, y, z)))
        if s < 0:
            corners = corners[3::-1] + corners[:3:-1]
        k.wedge(colour, corners)

    def inside(xw, zw):
        x = (xw - o.x) * s
        return zw - o.z - STUD_R > trail(x + P * 0.5) - 1e-4

    def studs(colour, x0, x1, y):
        xa, xb = o.x + s * x0, o.x + s * x1
        k.studs(colour, xa, xb, o.y + y, o.z + Z_TRAIL_ROOT, o.z + Z_LEAD,
                inside)

    t = PLATE / 2
    # Pieces laid over the plate cover its studs.
    stripes = ((1.75, 2.25), (2.50, 2.75))
    for x0, x1 in stripes:
        k.cover(o.x + s * x0, o.x + s * x1, o.z - 3, o.z + 1, o.y + t)
    mount = (0.25, 0.75, -1.25, 0.0)
    if up > 0:
        k.cover(o.x + s * mount[0], o.x + s * mount[1], o.z + mount[2],
                o.z + mount[3], o.y + t)
    plate_wedge("white", 0.0, SPAN, -t, t)
    studs("white", 0.0, SPAN, t)
    for x0, x1 in stripes:
        plate_wedge("red", x0, x1, t, t + PLATE)
        studs("red", x0, x1, t + PLATE)

    # The cannon's holder at the tip, studs on top.
    k.brick("grey", o.x + s * SPAN, o.x + s * (SPAN + 0.25),
            o.y - 0.15, o.y + 0.15, o.z - 1.00, o.z + 0.50)
    # The cannon: a long grey barrel ringed dark, a flash hider, and a
    # red tip.
    c = at(CANNON_X, 0, 0.50)
    k.add("grey", round_brick(c, FORWARD, RIGHT, 1.80, 0.065, sides=12),
          True)
    for z in (0.95, 1.60):
        k.add("dark", round_brick(at(CANNON_X, 0, z), FORWARD, RIGHT, 0.10,
                                  0.085, sides=14), True)
    k.add("dark", round_brick(at(CANNON_X, 0, 2.30), FORWARD, RIGHT, 0.32,
                              0.10, 0.06, sides=14), True)
    k.add("red", round_brick(at(CANNON_X, 0, 2.62), FORWARD, RIGHT,
                             MUZZLE_Z - 2.62, 0.06, 0.05, sides=12), True)

    # The engine's mount, and the engine: round bricks stacked along it,
    # dark rings between them, an intake with its splitter ahead and a
    # dark nozzle behind with the glowing core in it.
    my = up * (t + PLATE / 2)
    k.brick("grey", o.x + s * mount[0], o.x + s * mount[1],
            o.y + my - PLATE / 2, o.y + my + PLATE / 2, o.z + mount[2],
            o.z + mount[3], studs=False)
    e = at(ENGINE_X, up * ENGINE_Y, 0)
    for z0, z1 in ((-1.55, -1.06), (-1.00, -0.51), (-0.45, 0.04),
                   (0.10, 0.45)):
        k.add("grey", round_brick(e + FORWARD * z0, FORWARD, RIGHT,
                                  z1 - z0, ENGINE_R), True)
    for z in (-1.06, -0.51, 0.04):
        k.add("dark", round_brick(e + FORWARD * z, FORWARD, RIGHT, 0.06,
                                  ENGINE_R + 0.015), True)
    k.add("dark", round_brick(e + FORWARD * 0.45, FORWARD, RIGHT, 0.20,
                              ENGINE_R + 0.02, ENGINE_R), True)
    k.add("black", round_brick(e + FORWARD * 0.60, FORWARD, RIGHT, 0.06,
                               ENGINE_R - 0.05), True)
    for turn in (-1, 1):
        d = (RIGHT * turn + UP).normalized()
        n = d.cross(FORWARD)
        k.add("grey", hexa([tuple(e + FORWARD * 0.62 + d * (dd * 0.23) +
                                  n * (nn * 0.035) + FORWARD * (ff * 0.03))
                            for ff in (-1, 1)
                            for dd, nn in ((-1, -1), (1, -1), (1, 1),
                                           (-1, 1))]))
    k.add("dark", round_brick(e + FORWARD * -1.55, -FORWARD, RIGHT, 0.45,
                              ENGINE_R, ENGINE_R - 0.06), True)
    k.add("trans_red", round_brick(e + FORWARD * (NOZZLE_Z + 0.04),
                                   -FORWARD, RIGHT, 0.03, ENGINE_R - 0.10),
          True)
    k.build(f"foil_{name}")


if __name__ == "__main__":
    build()
