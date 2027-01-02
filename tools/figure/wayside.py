"""Model the timberwork and stonework at the route stops, in game metres.

Regenerate with Blender -b --factory-startup --python tools/figure/wayside.py.
Export models/wayside.blend with tools/figure/export_model.py -- wayside_model.
"""

import math
from pathlib import Path
import random
import sys

import bpy

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path.insert(0, str(HERE))
from shapes import (
    Cage,
    V,
    RIGHT,
    UP,
    FORWARD,
    assembly,
    blob,
    loft,
    material,
    part,
    slab,
    tube,
)

bpy.ops.wm.read_factory_settings(use_empty=True)
coll = bpy.context.scene.collection
rng = random.Random(418)
paints = {}


def paint(name, colour, **finish):
    paints[name] = material(name, colour, **finish)
    return paints[name]


# Name the grain direction in assembly space so the grain follows the timber.
for name, colour, roughness in [
    ("honey", (0.67, 0.54, 0.38), 0.64),
    ("silver", (0.60, 0.57, 0.50), 0.88),
    ("heart", (0.49, 0.38, 0.29), 0.78),
    ("tar", (0.32, 0.29, 0.25), 0.58),
]:
    for axis in "xyz":
        timber = paint(name + "_" + axis, colour, roughness=roughness)
        timber["moppe_named_paint"] = True
for name, colour in [
    ("granite", (0.59, 0.57, 0.54)),
    ("gneiss", (0.48, 0.49, 0.47)),
    ("rose", (0.62, 0.55, 0.50)),
]:
    paint(name, colour, roughness=0.85)["moppe_named_paint"] = True
paint("iron", (0.29, 0.31, 0.30), metallic=0.78, roughness=0.49)
paint("bronze", (0.53, 0.42, 0.27), metallic=0.84, roughness=0.36)
paint("patina", (0.29, 0.45, 0.39), metallic=0.57, roughness=0.52)
paint("bark", (0.37, 0.33, 0.28), roughness=0.92)
paint("cut", (0.72, 0.59, 0.42), roughness=0.86)
paint("paper", (0.89, 0.86, 0.74), roughness=0.81)
paint("spruce", (0.20, 0.34, 0.29), roughness=0.64)
paint("ink", (0.24, 0.28, 0.23))
paint("blaze", (0.84, 0.40, 0.18))


def solid(group, name, cage, mat, bevel=0, smooth=False):
    return part(group, name, cage, paints[mat], levels=0, bevel=bevel, smooth=smooth)


def board(g, name, centre, size, mat, bevel=0.008, axes=(RIGHT, UP, FORWARD)):
    return solid(g, name, slab(V(centre), V(size) * 0.5, axes), mat, bevel)


def beam(g, name, a, b, width, depth, mat, bevel=0.009):
    a, b = V(a), V(b)
    axis = (b - a).normalized()
    ref = UP if abs(axis.dot(UP)) < 0.88 else FORWARD
    across = axis.cross(ref).normalized()
    return board(
        g,
        name,
        (a + b) * 0.5,
        (width, (b - a).length, depth),
        mat,
        bevel,
        (across, axis, across.cross(axis)),
    )


def pipe(g, name, pts, radius, mat, sides=12):
    return solid(
        g, name, tube([V(p) for p in pts], radius, sides=sides), mat, smooth=True
    )


def button(g, name, at, outward, mat="iron", radius=0.017):
    p, n = V(at), V(outward)
    pipe(g, name, [p, p + n * 0.007], radius, mat, 8)


def seat(g, camp=False):
    z = 1.75 if camp else 0
    for x in (-0.72, 0.72):
        for side in (-1, 1):
            beam(
                g,
                "Splayed trestle",
                (x, -0.76, z + side * 0.28),
                (x, 0.37, z + side * 0.13),
                0.115,
                0.12,
                "heart_y",
            )
        board(g, "Seat bearer", (x, 0.365, z), (0.16, 0.11, 0.52), "heart_z")
        button(g, "Through bolt", (x + 0.08, 0.365, z), RIGHT, radius=0.024)
    board(g, "Mortised stretcher", (0, 0.22, z), (1.62, 0.095, 0.09), "heart_x")
    colours = ("honey_x", "silver_x", "honey_x")
    for i, mat in enumerate(colours):
        dz = z + (i - 1) * 0.153
        board(
            g,
            "Eased seat plank",
            (0, 0.446, dz),
            (2.12 if not camp else 1.97, 0.076, 0.145),
            mat,
            0.014,
        )
        for x in (-0.72, 0.72):
            button(g, "Coach bolt", (x, 0.484, dz), UP)
    if camp:
        return
    tilt = V((0, 0.975, -0.222)).normalized()
    front = RIGHT.cross(tilt)
    for x in (-0.72, 0.72):
        beam(
            g,
            "Raked back upright",
            (x, 0.16, -0.18),
            (x, 0.99, -0.37),
            0.09,
            0.09,
            "heart_y",
        )
        beam(g, "Arm post", (x, 0.41, 0.15), (x, 0.68, 0.15), 0.064, 0.065, "heart_y")
        board(g, "Arm cap", (x, 0.68, -0.055), (0.098, 0.049, 0.51), "silver_z", 0.015)
    for i in range(3):
        h = 0.645 + i * 0.148
        c = V((0, h, -0.235 - (h - 0.645) * 0.228))
        board(
            g,
            "Back slat",
            c,
            (2.12, 0.133, 0.054),
            colours[2 - i],
            0.012,
            (RIGHT, tilt, front),
        )
        for x in (-0.72, 0.72):
            button(g, "Backrest bolt", c + RIGHT * x + front * 0.027, front)


def billet(g, x, y, z, radius, depth, mat):
    # Keep the split facets hard; expose sapwood only on the sawn ends.
    log = loft(
        [
            (V((x, y, z - depth)), radius, radius * 0.90),
            (V((x + 0.009, y, z)), radius * 0.97, radius * 0.86),
        ],
        RIGHT,
        sides=6,
        turn=rng.random(),
    )
    obj = solid(g, "Split billet", log, mat)
    obj.data.materials.append(paints["cut"])
    for face in list(obj.data.polygons)[-2:]:
        face.material_index = 1


def firewood_stack(g):
    for z in (-0.15, 0.15):
        board(g, "Skid", (0, -0.02, z), (1.08, 0.20, 0.09), "tar_x")
    for x in (-0.52, 0.52):
        board(g, "Retainer", (x, 0.35, 0), (0.08, 0.94, 0.08), "silver_y")
    for row in range(6):
        for i in range(7 - row % 2):
            x = (i - 3 + 0.5 * (row % 2)) * 0.134
            z = rng.uniform(0.17, 0.24)
            mat = rng.choice(("silver_z", "silver_z", "heart_z", "bark"))
            billet(g, x, 0.14 + row * 0.106, z, 0.073, 0.41, mat)
    for z in (-0.14, 0.14):
        board(g, "Rain cap", (0, 0.756, z), (1.20, 0.052, 0.275), "tar_x")


def shelter(g):
    # The hearth has its own interactive mesh at the origin.
    pitch = 0.29

    def roof(z):
        return 2.12 + (z + 1.55) * pitch

    for x in (-1.52, 1.52):
        for z in (-1.60, -3.58):
            board(g, "Stone pier", (x, -0.41, z), (0.35, 1.17, 0.36), "gneiss", 0.035)
            beam(
                g, "Shelter post", (x, 0.10, z), (x, roof(z), z), 0.18, 0.18, "heart_y"
            )
        beam(
            g, "Knee brace", (x, 1.54, -1.60), (x, 1.94, -2.04), 0.104, 0.12, "heart_z"
        )
        beam(
            g,
            "Front knee brace",
            (x, 1.55, -1.60),
            (x * 0.66, 2.055, -1.60),
            0.115,
            0.12,
            "heart_x",
        )
        # Peg the knee and the tie into the post. Leave the peg ends proud.
        for px, y, z in ((x, 1.62, -1.52), (x, 2.04, -1.52), (x * 0.72, 1.96, -1.55)):
            pipe(g, "Oak peg", [(px, y, z), (px, y, z + 0.038)], 0.026, "cut", 8)
        board(g, "Drip shoe", (x, 0.24, -1.60), (0.20, 0.16, 0.20), "iron")
        button(g, "Shoe rivet", (x, 0.26, -1.50), FORWARD)
    board(g, "Trail blaze", (-1.52, 1.30, -1.508), (0.15, 0.092, 0.009), "blaze", 0.003)
    for z in (-3.57, -1.60):
        board(g, "Tie beam", (0, roof(z) - 0.055, z), (3.4, 0.18, 0.18), "heart_x")
        board(g, "Deck sill", (0, 0.15, z), (3.38, 0.19, 0.17), "heart_x")
    for i in range(16):
        board(
            g,
            "Sleeping platform",
            ((i - 7.5) * 0.208, 0.267, -2.56),
            (0.201, 0.070, 2.25),
            "silver_z" if i % 5 == 1 else "honey_z",
        )
    # Lap each course over the one below. The projecting lower edge casts
    # a shadow even when the individual fibres are too small to resolve.
    back_up = V((0, 1, 0.16)).normalized()
    for i in range(9):
        h = 0.382 + i * 0.143
        mat = "silver" if i in (0, 3, 8) else "heart"
        board(
            g,
            "Weatherboards",
            (0, h, -3.61),
            (3.26, 0.165, 0.065),
            mat + "_x",
            0.005,
            (RIGHT, back_up, RIGHT.cross(back_up)),
        )
        for x in (-1.54, 1.54):
            side_up = V((-math.copysign(0.16, x), 1, 0)).normalized()
            # Stepped windbreaks give the opening a view to either side.
            length = 2.08 - max(0, i - 4) * 0.205
            board(
                g,
                "Side windbreak",
                (x, h, -3.65 + length * 0.5),
                (0.070, 0.165, length),
                mat + "_z",
                0.005,
                (side_up.cross(FORWARD), side_up, FORWARD),
            )
    for x in (-1.68, -0.84, 0, 0.84, 1.68):
        beam(
            g,
            "Exposed rafter",
            (x, roof(-3.99) + 0.05, -3.99),
            (x, roof(-0.94) + 0.05, -0.94),
            0.102,
            0.139,
            "heart_z",
        )
    # Continuous dark sarking closes the narrow gaps between shakes.
    slope = V((0, pitch, 1)).normalized()
    board(
        g,
        "Sarking",
        (0, roof(-2.64) + 0.126, -2.64),
        (3.76, 0.035, 3.28),
        "tar_x",
        0.004,
        (RIGHT, slope.cross(RIGHT), slope),
    )
    roof_axis = V((0, pitch - 0.065, 1)).normalized()
    roof_up = roof_axis.cross(RIGHT)
    for row in range(9):
        # Split cedar shakes are physically lapped, with broken bonds.
        z = -4.01 + row * 0.338
        cuts = (
            [-1.89]
            + [
                x
                for i in range(15)
                if -1.84 < (x := -1.89 + (i + 0.5 * (row % 2)) * 0.29) < 1.84
            ]
            + [1.89]
        )
        for l, r in zip(cuts, cuts[1:]):
            length = 0.49 + rng.uniform(-0.022, 0.022)
            y = roof(z) + 0.164
            board(
                g,
                "Split cedar shake",
                ((l + r) * 0.5, y, z),
                (r - l - 0.004, 0.040, length),
                rng.choice(("tar_z", "tar_z", "heart_z")),
                0.004,
                (RIGHT, roof_up, roof_axis),
            )
    for x in (-1.89, 1.89):
        beam(
            g,
            "Bargeboard",
            (x, roof(-4.22) + 0.12, -4.22),
            (x, roof(-1.06) + 0.12, -1.06),
            0.076,
            0.135,
            "silver_z",
        )
    board(
        g,
        "Drip fascia",
        (0, roof(-1.07) + 0.095, -1.07),
        (3.85, 0.139, 0.069),
        "silver_x",
    )
    board(
        g,
        "Tarred coping",
        (0, roof(-1.07) + 0.185, -1.07),
        (3.96, 0.052, 0.19),
        "tar_x",
    )
    # Split billets in a crib, cut ends facing the hearth.
    for x in (1.75, 2.51):
        board(g, "Wood crib foot", (x, -0.19, -2.53), (0.13, 0.57, 0.67), "heart_z")
    board(g, "Crib bearer", (2.13, 0.11, -2.53), (0.90, 0.10, 0.54), "heart_x")
    for row in range(4):
        for i in range(5 - row):
            x = 1.78 + (i + 0.5 * row) * 0.175
            y = 0.245 + row * 0.139
            z = -2.24 + rng.uniform(-0.055, 0.055)
            billet(g, x, y, z, 0.096, 0.55, "bark")


def hearth(g):
    # A low dry-stone windbreak behind the fire, open to the fireside seat.
    # The game's fire, embers and cooking pan occupy the centre.
    for course in range(2):
        for i in range(7 - course):
            angle = math.radians(193 + (i + 0.5 * course) * 25)
            x, z = 0.58 * math.cos(angle), 0.58 * math.sin(angle)
            at = V((x, 0.06 + 0.124 * course, z))
            radii = (0.137 + rng.uniform(-0.017, 0.02), 0.125, 0.148)
            stone = blob(at, radii, 7, 4, lambda unit, p: p * rng.uniform(0.85, 1.12))
            solid(
                g,
                "Windbreak fieldstone",
                stone,
                rng.choice(("granite", "gneiss", "rose")),
                bevel=0.012,
            )
    # A forged swinging grate, parked clear of the pan.
    pipe(
        g, "Grate standard", [(-0.51, -0.42, 0.01), (-0.51, 0.76, 0.01)], 0.026, "iron"
    )
    pipe(g, "Pivot sleeve", [(-0.51, 0.37, 0.01), (-0.51, 0.52, 0.01)], 0.036, "iron")
    for z in (-0.17, 0.19):
        pipe(
            g,
            "Grate return",
            [(-0.51, 0.46, 0.01), (-0.51, 0.46, z), (-0.05, 0.46, z)],
            0.013,
            "iron",
        )
    pipe(g, "Outer rail", [(-0.05, 0.46, -0.17), (-0.05, 0.46, 0.19)], 0.013, "iron")
    for i in range(7):
        x = -0.45 + i * 0.057
        pipe(g, "Grate bar", [(x, 0.463, -0.17), (x, 0.463, 0.19)], 0.008, "iron", 8)


def turned(g, name, profile, mat, sides=32, smooth=False):
    return solid(
        g,
        name,
        loft([(V((0, y, 0)), r, r) for y, r in profile], RIGHT, sides=sides),
        mat,
        smooth=smooth,
    )


def course(g, name, bottom, top, inner, outer, count, offset, materials):
    # Voussoirs cut radially. Each coping stone has a heel inside the basin.
    for i in range(count):
        a = (i + offset) * math.tau / count
        b = a + math.tau / count
        cage = Cage()
        for h in (bottom, top):
            for r, t in (
                (inner, a + 0.004),
                (outer, a + 0.004),
                (outer, b - 0.004),
                (inner, b - 0.004),
            ):
                cage.verts.append(V((r * math.cos(t), h, r * math.sin(t))))
        cage.faces = [
            [0, 1, 2, 3],
            [4, 5, 6, 7],
            [0, 1, 5, 4],
            [1, 2, 6, 5],
            [2, 3, 7, 6],
            [3, 0, 4, 7],
        ]
        centre = sum(cage.verts, V((0, 0, 0))) / 8
        cage.orient(lambda p: centre)
        solid(g, name, cage, rng.choice(materials), bevel=0.013)


def fountain(g):
    stone = ("granite", "granite", "gneiss", "rose")
    turned(g, "Foundation", [(-0.72, 1.56), (0.07, 1.57), (0.13, 1.55)], "gneiss", 24)
    course(g, "Flagstone apron", -0.43, 0.085, 1.49, 1.99, 16, 0, stone)
    course(g, "Stretcher course", 0.075, 0.33, 1.33, 1.59, 16, 0.5, stone)
    course(g, "Basin course", 0.325, 0.55, 1.32, 1.57, 16, 0, stone)
    course(g, "Rounded coping", 0.544, 0.655, 1.29, 1.63, 16, 0.5, stone)
    turned(
        g,
        "Moulded column foot",
        [
            (0.12, 0.46),
            (0.57, 0.46),
            (0.59, 0.43),
            (0.61, 0.39),
            (0.67, 0.38),
            (0.71, 0.32),
            (0.76, 0.30),
        ],
        "granite",
        16,
    )
    turned(g, "Hewn shaft", [(0.73, 0.30), (1.34, 0.235), (1.39, 0.27)], "rose", 12)
    turned(
        g,
        "Capital",
        [(1.36, 0.27), (1.40, 0.32), (1.44, 0.34), (1.49, 0.34), (1.52, 0.31)],
        "granite",
        16,
    )
    turned(
        g,
        "Bronze lantern finial",
        [
            (1.50, 0.24),
            (1.55, 0.25),
            (1.58, 0.17),
            (1.64, 0.12),
            (1.72, 0.14),
            (1.79, 0.09),
            (1.84, 0.022),
        ],
        "patina",
        24,
        True,
    )
    for d in (RIGHT, -RIGHT, FORWARD, -FORWARD):

        def at(r, h):
            return UP * h + d * r

        pipe(g, "Spout escutcheon", [at(0.226, 1.15), at(0.30, 1.15)], 0.094, "bronze")
        pipe(
            g,
            "Curved bronze bib",
            [at(0.27, 1.15), at(0.41, 1.15), at(0.48, 1.13), at(0.525, 1.085)],
            0.042,
            "patina",
        )
        pipe(g, "Cast lip", [at(0.50, 1.112), at(0.54, 1.072)], 0.048, "bronze")


def label(g, body, x, y, z, size, mat, align="LEFT"):
    font = bpy.data.curves.new(body, "FONT")
    font.font = face
    font.body, font.size, font.align_x = body, size, align
    font.resolution_u = 3
    obj = bpy.data.objects.new(body, font)
    coll.objects.link(obj)
    obj.rotation_euler.x = math.pi / 2
    obj.location = (x, -z, y)
    mesh = bpy.data.meshes.new_from_object(
        obj.evaluated_get(bpy.context.evaluated_depsgraph_get())
    )
    letters = bpy.data.objects.new(body + " lettering", mesh)
    coll.objects.link(letters)
    letters.matrix_world = obj.matrix_world.copy()
    letters.parent = g
    mesh.materials.append(paints[mat])
    bpy.data.objects.remove(obj, do_unlink=True)
    bpy.data.curves.remove(font)


def kiosk(g):
    for x in (-0.98, 0.98):
        board(g, "Timber post", (x, 0.79, 0), (0.145, 3.10, 0.145), "heart_y", 0.017)
        board(g, "Post shoe", (x, 0.15, 0), (0.155, 0.52, 0.155), "iron", 0.007)
        button(g, "Shoe rivet", (x, 0.32, 0.078), FORWARD)
        beam(
            g,
            "Cantilever knee",
            (x, 1.97, 0.018),
            (x, 2.24, 0.32),
            0.077,
            0.080,
            "heart_z",
        )
    for i in range(11):
        board(
            g,
            "Board backing",
            ((i - 5) * 0.168, 1.39, 0),
            (0.167, 1.37, 0.078),
            "silver_y",
        )
    board(
        g,
        "Enamel information panel",
        (0, 1.39, 0.052),
        (1.72, 1.20, 0.026),
        "paper",
        0.012,
    )
    board(g, "Spruce header", (0, 1.865, 0.068), (1.68, 0.22, 0.006), "spruce", 0.003)
    label(g, "VANDRINGSLEDER", -0.78, 1.815, 0.075, 0.132, "paper")
    label(g, "N", 0.75, 1.816, 0.075, 0.082, "paper", "CENTER")
    label(g, "DU ÄR HÄR", -0.72, 0.856, 0.076, 0.057, "ink")
    label(g, "250 m", 0.61, 0.856, 0.076, 0.057, "ink")
    board(g, "Map scale", (0.50, 0.873, 0.074), (0.146, 0.007, 0.004), "ink", 0.001)
    for x in (-0.887, 0.887):
        board(g, "Frame stile", (x, 1.39, 0.064), (0.071, 1.37, 0.094), "honey_y")
    for y in (0.742, 2.037):
        board(g, "Frame rail", (0, y, 0.060), (1.85, 0.088, 0.10), "honey_x")
    for side in (-1, 1):
        up = V((0, 0.89, side * 0.39)).normalized()
        slope = RIGHT.cross(up)
        for row in range(3):
            z = side * (0.09 + 0.17 * row)
            for i in range(10):
                board(
                    g,
                    "Roof shake",
                    ((i - 4.5) * 0.249, 2.45 - abs(z) * 0.51, z),
                    (0.244, 0.053, 0.249),
                    ("tar_z", "heart_z")[(i + row) % 4 == 0],
                    0.005,
                    (RIGHT, up, slope),
                )
    board(g, "Folded ridge cap", (0, 2.467, 0), (2.54, 0.069, 0.128), "patina", 0.021)


# Kitchen gardens stand on uneven meadow ground. The fence and each bed
# have their own ground datum at runtime.
paint("humus", (0.34, 0.26, 0.18), roughness=0.96)["moppe_named_paint"] = True
paint("sage", (0.43, 0.55, 0.38), roughness=0.80)
paint("leaf", (0.26, 0.43, 0.22), roughness=0.75)
paint("lavender", (0.64, 0.48, 0.72), roughness=0.84)
paint("ochre", (0.91, 0.62, 0.19), roughness=0.82)
paint("petal", (0.92, 0.87, 0.72), roughness=0.83)


def gardesgard(g):
    # Paired störar straddle the rails. Keep a crooked crown above the
    # lashings, where the two stakes are free to spring apart.
    for i in range(5):
        x = (i - 2) * 0.90
        for sign in (-1, 1):
            z = sign * 0.070
            y = rng.uniform(1.21, 1.39)
            tip = V((x + rng.uniform(-0.04, 0.04), y, z * 1.36))
            stake = loft(
                [
                    (V((x, -0.55, z)), 0.047, 0.040),
                    (V((x, 0.93, z)), 0.037, 0.035),
                    (tip, 0.031, 0.030),
                    (tip + V((0.011, 0.055, 0)), 0.012, 0.016),
                ],
                RIGHT,
                sides=7,
            )
            solid(g, "Spruce stake", stake, rng.choice(("silver_y", "heart_y")))
        # Two turns of juniper around both stakes, tucked at the back.
        for y in (0.31, 0.58, 0.85):
            turns = []
            for step in range(18):
                a = step * math.pi / 4
                turns.append(
                    (x + 0.049 * math.sin(a), y + step * 0.003, -0.116 * math.cos(a))
                )
            pipe(g, "Juniper withe", turns, 0.014, "bark", 5)
    # Each slana climbs one binding per bay. Shorter rails fill the ends.
    for i in range(3):
        x = (i - 2) * 0.90
        rail = loft(
            [
                (V((x - 0.20, 0.34, 0)), 0.052, 0.035),
                (V((x + 0.90, 0.67, 0)), 0.046, 0.034),
                (V((x + 1.98, 0.99, 0)), 0.041, 0.029),
            ],
            UP,
            sides=6,
            turn=0.20,
        )
        solid(g, "Split spruce", rail, rng.choice(("silver_x", "honey_x")))
    for x, y in ((-1.8, 0.67), (0.9, 0.40)):
        beam(
            g,
            "End rail",
            (x - 0.16, y - 0.048, 0),
            (x + 1.1, y + 0.33, 0),
            0.062,
            0.085,
            "silver_x",
        )


def garden_fence(g):
    corners = [
        (-1.16, 3.6),
        (-3.6, 3.6),
        (-3.6, 0),
        (-3.6, -3.6),
        (0, -3.6),
        (3.6, -3.6),
        (3.6, 0),
        (3.6, 3.6),
        (1.16, 3.6),
    ]
    for x, z in corners:
        top = rng.uniform(0.98, 1.09)
        board(
            g,
            "Split oak standard",
            (x, (top - 0.72) / 2, z),
            (0.13, top + 0.72, 0.14),
            "heart_y",
            0.015,
        )
        solid(
            g,
            "Adzed post cap",
            loft(
                [
                    (V((x, top, z)), 0.095, 0.101),
                    (V((x, top + 0.068, z)), 0.036, 0.040),
                ],
                RIGHT,
                4,
                math.pi / 4,
            ),
            "silver_y",
        )
        if z == 3.6:
            for y in (0.48, 0.82):
                button(g, "Drawbore pin", (x, y, z + 0.07), FORWARD, "cut", 0.022)
    for (x, z), (xx, zz) in zip(corners, corners[1:]):
        mat = "silver_z" if x == xx else "honey_x"
        if z == zz == 3.6:
            # Brace the two returns without narrowing the entrance.
            beam(
                g,
                "Gate return brace",
                (x, 0.44, z - 0.054),
                (xx, 0.86, z - 0.054),
                0.055,
                0.083,
                "silver_x",
            )
        for y in (0.48, 0.82):
            beam(
                g,
                "Hewn rail",
                (x, y, z),
                (xx, y + rng.uniform(-0.035, 0.035), zz),
                0.059,
                0.092,
                mat,
                0.012,
            )


def garden_bed(g, lavender):
    for sx in (-1, 1):
        for sz in (-1, 1):
            board(
                g,
                "Corner timber",
                (sx * 1.08, -0.03, sz * 0.63),
                (0.105, 0.85, 0.105),
                "heart_y",
                0.013,
            )
    for i, y in enumerate((-0.29, -0.13, 0.03, 0.19, 0.35)):
        for sign in (-1, 1):
            board(
                g,
                "Long retaining board",
                (0, y, sign * 0.67),
                (2.31, 0.155, 0.069),
                "silver_x" if i % 2 else "heart_x",
                0.005,
            )
            board(
                g,
                "End board",
                (sign * 1.116, y, 0),
                (0.068, 0.155, 1.27),
                "silver_z" if i % 2 else "heart_z",
                0.005,
            )
    # Slightly hilled planting rows sit below the retaining boards.
    soil = Cage()
    for j in range(17):
        z = (j / 16 - 0.5) * 1.26
        for i in range(17):
            x = (i / 16 - 0.5) * 2.16
            ridge = 0.027 * math.exp(-(((abs(z) - 0.24) / 0.11) ** 2))
            y = 0.37 + ridge + 0.006 * math.cos(x * 13 + z * 11)
            soil.verts.append(V((x, y, z)))
            if i and j:
                k = len(soil.verts) - 1
                soil.faces.append((k - 18, k - 1, k, k - 17))
    solid(g, "Earth hilled along the rows", soil, "humus")
    leaves = {mat: Cage() for mat in ("sage", "leaf", "lavender", "petal", "ochre")}

    def blade(mat, root, radial, h, reach, width):
        # A folded lanceolate leaf, or a cupped ray petal in miniature.
        c = leaves[mat]
        mid = root + radial * reach * 0.52 + UP * h * 0.72
        side = radial.cross(UP) * width
        start = len(c.verts)
        c.verts.extend(
            (
                root,
                mid - side,
                mid + UP * width * 0.38,
                mid + side,
                root + radial * reach + UP * h,
            )
        )
        c.faces.extend(
            tuple(start + j for j in reversed(face))
            for face in ((0, 1, 2), (0, 2, 3), (1, 4, 2), (2, 4, 3))
        )

    for row in (-1, 1):
        for col in range(5):
            root = V(
                (
                    (col - 2) * 0.40 + rng.uniform(-0.055, 0.055),
                    0.385,
                    row * 0.24 + rng.uniform(-0.065, 0.065),
                )
            )
            for leaf in range(13):
                a = math.tau * (leaf / 13 + rng.uniform(-0.035, 0.035))
                blade(
                    "sage" if lavender or leaf % 3 == 0 else "leaf",
                    root,
                    V((math.cos(a), 0, math.sin(a))),
                    rng.uniform(0.07, 0.21),
                    rng.uniform(0.13, 0.25),
                    rng.uniform(0.023, 0.045),
                )
            for stem in range(3):
                head = root + V(
                    (
                        rng.uniform(-0.13, 0.13),
                        rng.uniform(0.24, 0.43),
                        rng.uniform(-0.11, 0.11),
                    )
                )
                pipe(
                    g,
                    "Flower stem",
                    [root, (root + head) * 0.5, head],
                    0.005,
                    "leaf",
                    5,
                )
                for k in range(8 if lavender else 10):
                    a = k * 2.40 if lavender else math.tau * k / 10
                    radial = V((math.cos(a), 0, math.sin(a)))
                    base = head - UP * (0.098 - k * 0.013) if lavender else head
                    blade(
                        "lavender" if lavender else "petal",
                        base,
                        radial,
                        0.034 if lavender else 0.007,
                        0.030 if lavender else 0.061,
                        0.012 if lavender else 0.018,
                    )
                if not lavender:
                    solid(
                        g,
                        "Flower disc",
                        blob(head, (0.018, 0.011, 0.018), 7, 3),
                        "ochre",
                        smooth=True,
                    )
    for mat, cage in leaves.items():
        if cage.faces:
            solid(g, "Planted " + mat, cage, mat)
    board(g, "Bed marker", (0.87, 0.52, 0.45), (0.037, 0.30, 0.029), "silver_y")
    board(
        g, "Marker tablet", (0.87, 0.66, 0.45), (0.23, 0.085, 0.023), "honey_x", 0.012
    )


def garden_step(g):
    solid(
        g,
        "Worn flagstone",
        blob(
            V((0, -0.045, 0)),
            (0.43, 0.11, 0.38),
            10,
            4,
            shape=lambda n, p: p
            * (
                1
                + 0.08 * math.cos(3 * math.atan2(n.z, n.x))
                + 0.06 * math.sin(5 * math.atan2(n.z, n.x))
            ),
        ),
        "gneiss",
    )


face = bpy.data.fonts.load(str(ROOT / "fonts/Geomini-SemiBold.ttf"))
for i, (name, fn) in enumerate(
    [
        ("bench", seat),
        ("shelter", shelter),
        ("fireside_seat", lambda g: seat(g, True)),
        ("hearth", hearth),
        ("fountain", fountain),
        ("kiosk", kiosk),
        ("garden_fence", garden_fence),
        ("herb_bed", lambda g: garden_bed(g, True)),
        ("flower_bed", lambda g: garden_bed(g, False)),
        ("garden_step", garden_step),
        ("gardesgard", gardesgard),
        ("firewood_stack", firewood_stack),
    ]
):
    group = assembly(name, coll, mesh=name)
    fn(group)
    group.location.x += 6 * i

bpy.ops.wm.save_as_mainfile(filepath=str(ROOT / "models/wayside.blend"), compress=True)
