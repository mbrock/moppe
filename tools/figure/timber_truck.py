"""Builds models/timber_truck.blend: a Swedish timber truck (timmerbil),
a dark blue forward-control Scania cab with a white stripe and NORRSKOG on
its doors, a roof bar of lamps between two amber beacons, a chrome stack
behind the cab, the steel cab guard, four bunks with tall red stakes, and
at the back a knuckle-boom crane with its operator's seat on the column.

    Blender -b --factory-startup --python tools/figure/timber_truck.py

The cab, chassis, and wheels are tools/figure/lorry.py's, on
mov::fire_truck_rig's measures; the rear twins carry drive lugs.

Assemblies: the body; the glass; the seats; the column; the steering
wheel, about its hub; the right front wheel and the right rear twins
(wheel, wheel_rear); the crane's column, which slews about its base, its
boom, which lifts about the hinge at the column's top and lies forward
over the load at rest, and the grapple, which hangs from the boom's tip;
and three logs -- pine, birch, spruce -- each about its own centre, which
the game lays on the bunks as many as are loaded. The .blend shows seven.
Points: the seats, pedals, footrests, steering, the four wheels, the
lamps, the two beacons, the crane's base, hinge, and tip, and the load's
centre.

Rebuilding discards hand edits to the .blend.
"""

import math
import os
import sys

import bpy

sys.path.insert(0, os.path.dirname(__file__))
from shapes import (V, RIGHT, UP, FORWARD, assembly, blob,  # noqa: E402
                    loft, merge, part, slab, torus, tube)
from bodywork import M, Shell, box  # noqa: E402
import lorry  # noqa: E402
from lorry import (P, FINE, R, H_ROOF, H_EAVE, conformed,  # noqa: E402
                   zws)

OUT = os.path.join(lorry.ROOT, "models", "timber_truck.blend")
REGISTRATION = "TIM 731"

BAND = (1.66, 1.72)
Z_BAR = -3.45
BUNKS = (0.32, -0.68, -1.68, -2.68)
STAKE_X = 1.08
H_BUNK = 1.48       # the bunks' tops, where the bottom logs lie
H_STAKE = 3.26
CRANE_BASE = P(0, 1.32, -3.22)
CRANE_HINGE = P(0, 3.65, -3.22)
CRANE_TIP = P(0, 3.65, -0.62)
LOG_Z = (-2.95 + 0.76) / 2
LOG_HALF = (0.76 + 2.95) / 2
LOG_R = 0.20
# The game's log slots (x, height above the axles), the first seven shown.
SLOTS = ((-0.68, 1.18), (-0.22, 1.18), (0.24, 1.18), (0.68, 1.18),
         (-0.46, 1.56), (0.0, 1.56), (0.46, 1.56))

MATERIALS = {
    # Scania's dark blue, a solid gloss under a clear coat.
    "cab": dict(colour=(0.09, 0.20, 0.48), metallic=0.1, roughness=0.28,
                coat=1.0),
    "band": dict(colour=(0.93, 0.93, 0.91), roughness=0.3, coat=0.8,
                 sheen=0.2),
    "bumper": dict(colour=(0.20, 0.21, 0.22), roughness=0.55),
    "rim": dict(colour=(0.82, 0.83, 0.85), metallic=0.9, roughness=0.18),
    "stake": dict(colour=(0.74, 0.12, 0.09), roughness=0.4, coat=0.4,
                  sheen=0.2),
    "reflector": dict(colour=(0.98, 0.80, 0.12), roughness=0.3, sheen=0.2),
    "wood": dict(colour=(0.88, 0.76, 0.54), roughness=0.85),
    "heart": dict(colour=(0.72, 0.52, 0.30), roughness=0.85),
    "pine": dict(colour=(0.50, 0.30, 0.18), roughness=0.95),
    "birch": dict(colour=(0.82, 0.80, 0.74), roughness=0.8),
    "birch_mark": dict(colour=(0.16, 0.15, 0.14), roughness=0.9),
    "spruce": dict(colour=(0.30, 0.22, 0.16), roughness=0.95),
}


def build():
    bpy.ops.wm.read_factory_settings(use_empty=True)
    coll = bpy.data.collections.new("timber_truck")
    bpy.context.scene.collection.children.link(coll)
    lorry.make_materials(MATERIALS)

    body = assembly("body", coll, V((0, 0, 0)), mesh="body")
    shell = Shell()
    lorry.cab(shell, body, BAND,
              lambda tag: "band" if tag == "band" else "cab")
    lorry.front_end(shell, body, "chrome", "SCANIA", REGISTRATION)
    lorry.chassis(shell, body, Z_BAR, tank_z=(-1.20, 0.80))
    lorry.rear_guards(shell, body)
    lorry.rear_bar(shell, body, Z_BAR, REGISTRATION)
    livery(shell)
    roof_gear(shell, body)
    cab_guard(shell, body)
    bunks(shell, body)
    shell.build(body, "body_shell")

    lorry.glass(coll)
    lorry.wheels(coll, "rim", nuts="chrome", rear_lugs=40)
    lorry.seats(coll)
    lorry.steering(coll)
    crane(coll)
    logs(coll)
    lorry.points(coll)
    for s, tag in ((1, "l"), (-1, "r")):
        assembly(f"taillight_{tag}", coll, P(0.87 * s, 0.70, Z_BAR - 0.05),
                 point=f"taillight_{tag}")
    for s, side in ((1, "left"), (-1, "right")):
        assembly(f"beacon_{side}", coll, P(0.86 * s, H_ROOF + 0.24, 2.70),
                 point=f"beacon_{side}")
    assembly("crane_base", coll, CRANE_BASE, point="crane_base")
    assembly("crane_hinge", coll, CRANE_HINGE, point="crane_hinge")
    assembly("crane_tip", coll, CRANE_TIP, point="crane_tip")
    assembly("load", coll, P(0, R, LOG_Z), point="load")

    os.makedirs(os.path.dirname(OUT), exist_ok=True)
    bpy.ops.wm.save_as_mainfile(filepath=OUT, compress=True)
    print(f"wrote {OUT}: {len(coll.objects)} objects")


def livery(shell):
    for s in (1, -1):
        conformed(shell, "NORRSKOG", 0.17, 0.0015,
                  lorry.on_door(s, 2.12, 1.47, BAND), "band")


def roof_gear(shell, body):
    """The bar of lamps across the roof's front between the two amber
    beacons, the air horns, and the sun visor over the screen."""
    zc = 2.70
    part(body, "lamp_bar", slab(P(0, H_ROOF + 0.10, zc), (0.98, 0.035, 0.05)),
         M["black"], levels=0, bevel=0.012)
    for x in (-0.6, 0.6):
        part(body, f"bar_foot{x}", slab(P(x, H_ROOF + 0.04, zc),
                                        (0.04, 0.04, 0.06)), M["black"],
             levels=0)
    for x in (-0.48, -0.16, 0.16, 0.48):
        c = P(x, H_ROOF + 0.10, zc + 0.10)
        part(body, f"spot{x}", loft([(c - FORWARD * 0.09, 0.07, 0.07),
                                     (c - FORWARD * 0.02, 0.095, 0.095),
                                     (c, 0.095, 0.095)], UP, sides=20),
             M["chrome"], levels=0)
        part(body, f"spot_lens{x}", loft([(c, 0.085, 0.085),
                                          (c + FORWARD * 0.006, 0.08,
                                           0.08)], UP, sides=20),
             M["lens"], levels=0)
    for s in (1, -1):
        c = P(0.86 * s, H_ROOF + 0.135, zc)
        part(body, f"beacon_base{s}", loft([(c, 0.085, 0.085),
                                            (c + UP * 0.04, 0.08, 0.08)],
                                           RIGHT, sides=24), M["black"],
             levels=0)
        part(body, f"beacon{s}", loft(
            [(c + UP * (0.04 + dh), r, r) for dh, r in
             ((0.0, 0.072), (0.07, 0.07), (0.12, 0.058), (0.15, 0.035),
              (0.16, 0.004))], RIGHT, sides=24), M["beacon"], levels=0)
        horn = P(0.30 * s, H_ROOF + 0.06, 1.70)
        part(body, f"horn{s}", loft([(horn - FORWARD * 0.30, 0.02, 0.02),
                                     (horn, 0.03, 0.03),
                                     (horn + FORWARD * 0.12, 0.06, 0.06)],
                                    UP, sides=12), M["chrome"], levels=0)
    part(body, "visor", slab(P(0, H_EAVE + 0.02, zws(H_EAVE) + 0.16),
                             (1.06, 0.012, 0.10)), M["black"], levels=0,
         bevel=0.006)


def square(points, half, ref=RIGHT):
    """A square tube through `points`, each with its own half side."""
    return loft([(p, h, h) for p, h in zip(points, half)], ref, sides=4,
                turn=math.pi / 4)


def cab_guard(shell, body):
    """The cab guard (lastskydd) between the cab and the load: two posts
    and a frame of bars across."""
    z = 0.95
    for s in (1, -1):
        part(body, f"guard_post{s}", square(
            [P(s * 1.10, 1.06, z), P(s * 1.10, 3.12, z)], (0.085, 0.085)),
             M["black"], levels=0, smooth=False)
    part(body, "guard_top", slab(P(0, 3.12, z), (1.16, 0.05, 0.06)),
         M["black"], levels=0, bevel=0.01)
    bars = []
    h = 1.42
    while h < 3.04:
        bars.append(tube([P(-1.04, h, z), P(1.04, h, z)], 0.018, sides=6))
        h += 0.13
    part(body, "guard_bars", merge(*bars), M["alu"], levels=0)
    # The chrome stack, between the cab and the guard on the right.
    part(body, "stack", tube([P(-1.00, 1.00, 1.04), P(-1.00, 1.10, 1.04),
                              P(-1.00, 3.18, 1.04), P(-1.00, 3.26, 1.00)],
                             0.062, sides=14), M["chrome"], levels=0)


def bunks(shell, body):
    """The subframe, the four bunks across it, and their stakes."""
    for s in (1, -1):
        lo, hi = sorted((0.36 * s, 0.52 * s))
        box(shell, P(lo, 1.06, -3.42), P(hi, 1.32, 0.85), "frame")
    for z in BUNKS:
        part(body, f"bunk{z}", slab(P(0, (1.32 + H_BUNK) / 2, z),
                                    (1.18, (H_BUNK - 1.32) / 2, 0.09)),
             M["stake"], levels=0, bevel=0.012)
        for s in (1, -1):
            x = s * STAKE_X
            part(body, f"socket{z}{s}", slab(P(x, 1.58, z),
                                             (0.11, 0.18, 0.11)),
                 M["black"], levels=0, bevel=0.01)
            part(body, f"stake{z}{s}", square(
                [P(x, 1.70, z), P(x, H_STAKE, z)], (0.07, 0.058)),
                 M["stake"], levels=0, smooth=False)
            part(body, f"stake_cap{z}{s}", square(
                [P(x, H_STAKE - 0.10, z), P(x, H_STAKE + 0.01, z)],
                (0.062, 0.062)), M["reflector"], levels=0, smooth=False)
    # The crane's pedestal on the frame's end.
    box(shell, P(-0.56, 1.06, -3.42), P(0.56, 1.32, -3.00), "stake")
    for s in (1, -1):
        part(body, f"outrigger{s}", slab(P(s * 0.90, 1.00, -3.22),
                                         (0.34, 0.08, 0.10)), M["stake"],
             levels=0, bevel=0.01)
        part(body, f"leg{s}", square([P(s * 1.18, 0.40, -3.22),
                                      P(s * 1.18, 1.08, -3.22)],
                                     (0.06, 0.06)), M["black"], levels=0, smooth=False)
        part(body, f"foot{s}", slab(P(s * 1.18, 0.38, -3.22),
                                    (0.12, 0.02, 0.12)), M["black"],
             levels=0)


def crane(coll):
    """The slewing column with its seat, the boom on the column's top,
    and the rotator and grapple hanging from the boom's tip."""
    col = assembly("crane_column", coll, CRANE_BASE, mesh="crane_column")
    hinge = CRANE_HINGE - CRANE_BASE
    part(col, "slewing", loft([(V((0, 0, 0)), 0.30, 0.30),
                               (V((0, 0.32, 0)), 0.30, 0.30)], RIGHT,
                              sides=20), M["stake"], levels=0)
    part(col, "column", square([V((0, 0.30, 0)), hinge - V((0, 0.10, 0))],
                               (0.17, 0.12), ref=FORWARD), M["stake"],
         levels=0, smooth=False)
    part(col, "knuckle", loft([(hinge - RIGHT * 0.20, 0.10, 0.10),
                               (hinge + RIGHT * 0.20, 0.10, 0.10)], UP,
                              sides=14), M["stake"], levels=0)
    part(col, "lift_ram", tube([V((0, 0.80, 0.16)), hinge + V((0, -0.35,
                                                                0.30))],
                               0.06, sides=10), M["black"], levels=0)
    # The operator's seat, facing the load, and his levers.
    seat = V((0, 1.30, 0.22))
    part(col, "crane_seat", merge(slab(seat, (0.20, 0.04, 0.18)),
                                  slab(seat + V((0, 0.26, -0.17)),
                                       (0.20, 0.24, 0.04))), M["seat"],
         levels=0, bevel=0.02)
    part(col, "seat_arm", slab(seat + V((0, -0.08, -0.12)),
                               (0.06, 0.05, 0.10)), M["black"], levels=0)
    for s in (1, -1):
        part(col, f"lever{s}", tube([seat + V((s * 0.26, 0.04, 0.12)),
                                     seat + V((s * 0.26, 0.26, 0.20))],
                                    0.012, sides=6), M["black"], levels=0)
        part(col, f"lever_box{s}", slab(seat + V((s * 0.26, 0.0, 0.10)),
                                        (0.05, 0.04, 0.08)), M["black"],
             levels=0)

    boom = assembly("crane_boom", coll, CRANE_HINGE, mesh="crane_boom")
    tip = CRANE_TIP - CRANE_HINGE
    part(boom, "boom", square([V((0, 0, 0.0)), V((0, 0, 0.4)), tip],
                              (0.15, 0.14, 0.10), ref=UP), M["stake"],
         levels=0, smooth=False)
    part(boom, "boom_ram", tube([V((0, 0.16, 0.30)), V((0, 0.16, 1.60))],
                                0.05, sides=10), M["black"], levels=0)
    part(boom, "boom_rod", tube([V((0, 0.16, 1.55)), V((0, 0.12, 2.30))],
                                0.025, sides=8), M["chrome"], levels=0)
    part(boom, "tip_pin", loft([(tip - RIGHT * 0.12, 0.06, 0.06),
                                (tip + RIGHT * 0.12, 0.06, 0.06)], UP,
                               sides=12), M["black"], levels=0)

    grapple = assembly("crane_grapple", coll, CRANE_TIP,
                       mesh="crane_grapple")
    part(grapple, "link", slab(V((0, -0.07, 0)), (0.05, 0.08, 0.04)),
         M["black"], levels=0)
    part(grapple, "rotator", loft([(V((0, -0.14, 0)), 0.07, 0.07),
                                   (V((0, -0.26, 0)), 0.07, 0.07)], RIGHT,
                                  sides=14), M["black"], levels=0)
    part(grapple, "head", slab(V((0, -0.31, 0)), (0.16, 0.05, 0.12)),
         M["stake"], levels=0, bevel=0.01)
    jaws = []
    for s in (1, -1):
        for dz in (-0.07, 0.07):
            jaws.append(tube([V((s * 0.10, -0.33, dz)),
                              V((s * 0.26, -0.40, dz)),
                              V((s * 0.30, -0.52, dz)),
                              V((s * 0.20, -0.60, dz))], 0.024, sides=6))
    part(grapple, "jaws", merge(*jaws), M["stake"], levels=0)


def logs(coll):
    """A pine, a birch, and a spruce log, each 3.7 m of bark round its
    centre, with sawn ends; the rest of the .blend's load repeats them."""
    made = []
    for k, (name, bark) in enumerate((("log_pine", "pine"),
                                      ("log_birch", "birch"),
                                      ("log_spruce", "spruce"))):
        x, h = SLOTS[k]
        asm = assembly(name, coll, P(x, h + R, LOG_Z), mesh=name)
        shell = Shell()
        sides = 14
        zs = [-LOG_HALF + 2 * LOG_HALF * i / 48 for i in range(49)]
        rows = []
        for i, z in enumerate(zs):
            taper = 1.0 - 0.05 * (z + LOG_HALF) / (2 * LOG_HALF)
            ring = []
            for j in range(sides):
                t = 2 * math.pi * j / sides
                wob = 0.006 * math.sin(7 * t + 3 * k + 1.7 * i) + \
                    0.004 * math.sin(3 * t - 2.1 * i)
                r = LOG_R * taper + wob
                ring.append(V((r * math.cos(t), r * math.sin(t), z)))
            rows.append(ring)

        def mat(i, j, bark=bark):
            if bark != "birch":
                return bark
            # Dark lenticels, a band across the bark here and there.
            return "birch_mark" if (i * 5 + (j // 2) * 7) % 17 == 0 \
                else bark

        start = shell.mark()
        shell.grid(rows, mat, wrap=True)
        shell.orient(start, lambda c: V((c.x, c.y, 0)))
        for ring, sign in ((rows[0], -1), (rows[-1], 1)):
            z = ring[0].z
            start = shell.mark()
            shell.polygon(ring, "wood")
            heart = [V((p.x * 0.45, p.y * 0.45, z + sign * 0.002))
                     for p in ring]
            shell.polygon(heart, "heart")
            shell.orient(start, lambda c, sign=sign: V((0, 0, sign)))
        shell.build(asm, f"{name}_mesh")
        made.append(asm)
    # The rest of the load the .blend shows.
    for k in range(3, len(SLOTS)):
        x, h = SLOTS[k]
        first = made[k % 3]
        other = assembly(f"log_{k}", coll, P(x, h + R, LOG_Z))
        other.rotation_euler = (0, k * 1.3, 0)
        for child in first.children:
            dup = child.copy()
            coll.objects.link(dup)
            dup.parent = other


if __name__ == "__main__":
    build()
