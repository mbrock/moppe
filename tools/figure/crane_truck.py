"""Builds models/crane_truck.blend: a mobile crane (kranbil), an orange
forward-control lorry with LYFTKRAN on its doors, a steel deck, four
outriggers, and a turntable over the rear axle carrying the operator's
cabin, the winch, the ballast, and a telescopic boom.

    Blender -b --factory-startup --python tools/figure/crane_truck.py

The cab, chassis, and wheels are tools/figure/lorry.py's, on
mov::fire_truck_rig's measures.

Assemblies: the body; the glass; the seats; the column; the steering
wheel; the right front wheel and the right rear twins; the turntable,
which slews about crane_base; the three boom sections, in the frame of
the boom's hinge, the inner two sliding out along +z; the lift ram's
cylinder and rod, each along +z from its own end; the hook block, about
the throat of its hook; the rope, one metre of it standing on its
origin; and the left outrigger's beam and jack. Points: the lorry's, the
beacons, crane_base, crane_hinge and crane_tip (the boom down and drawn
in), the ram's two ends, the hook block's top, and the four outriggers.

Rebuilding discards hand edits to the .blend.
"""

import math
import os
import sys

import bpy

sys.path.insert(0, os.path.dirname(__file__))
from shapes import (V, RIGHT, UP, FORWARD, assembly, loft,  # noqa: E402
                    merge, part, slab, torus, tube)
from bodywork import M, Shell, box, lettering, prism  # noqa: E402
import lorry  # noqa: E402
from lorry import P, FONT, R, H_ROOF, conformed  # noqa: E402

OUT = os.path.join(lorry.ROOT, "models", "crane_truck.blend")
REGISTRATION = "KRN 117"

BAND = (1.62, 1.70)
Z_BAR = -3.45
H_DECK = 1.40
BASE = P(0, H_DECK, -1.70)
HINGE = P(0, 3.28, -2.40)
TIP = P(0, 3.22, 3.52)
SECTION = 5.55              # a boom section's length
RAM_FOOT = P(0, 1.72, -1.90)
RAM_HEAD = P(0, 2.96, -0.50)
OUTRIGGERS = {"front": 0.72, "rear": -3.02}

MATERIALS = {
    "cab": dict(colour=(0.96, 0.36, 0.03), roughness=0.28, coat=1.0),
    "band": dict(colour=(0.93, 0.93, 0.91), roughness=0.3, coat=0.8),
    "bumper": dict(colour=(0.09, 0.09, 0.10), roughness=0.5),
    "rim": dict(colour=(0.82, 0.83, 0.85), metallic=0.9, roughness=0.2),
    "crane": dict(colour=(0.96, 0.36, 0.03), roughness=0.38, coat=0.5),
    "inner": dict(colour=(0.90, 0.90, 0.87), roughness=0.4, coat=0.3),
    "ballast": dict(colour=(0.16, 0.17, 0.18), roughness=0.75),
    "hazard": dict(colour=(0.98, 0.76, 0.05), roughness=0.4),
    "steel": dict(colour=(0.34, 0.35, 0.37), metallic=0.7, roughness=0.45),
}


def build():
    bpy.ops.wm.read_factory_settings(use_empty=True)
    coll = bpy.data.collections.new("crane_truck")
    bpy.context.scene.collection.children.link(coll)
    lorry.make_materials(MATERIALS)

    body = assembly("body", coll, V((0, 0, 0)), mesh="body")
    shell = Shell()
    lorry.cab(shell, body, BAND,
              lambda tag: "band" if tag == "band" else "cab")
    lorry.front_end(shell, body, "chrome", "MOPPE", REGISTRATION)
    lorry.chassis(shell, body, Z_BAR, tank_z=(-1.15, 0.42))
    lorry.rear_guards(shell, body)
    lorry.rear_bar(shell, body, Z_BAR, REGISTRATION)
    for s in (1, -1):
        conformed(shell, "LYFTKRAN", 0.17, 0.0015,
                  lorry.on_door(s, 2.12, 1.42, BAND), "band")
    beacons(body)
    deck(shell, body)
    shell.build(body, "body_shell")

    lorry.glass(coll)
    lorry.wheels(coll, "rim", nuts="chrome", rear_lugs=40)
    lorry.seats(coll)
    lorry.steering(coll)
    turntable(coll)
    boom(coll)
    ram(coll)
    hook(coll)
    outriggers(coll)
    lorry.points(coll)
    for s, tag, side in ((1, "l", "left"), (-1, "r", "right")):
        assembly(f"taillight_{tag}", coll, P(0.87 * s, 0.70, Z_BAR - 0.05),
                 point=f"taillight_{tag}")
        assembly(f"beacon_{side}", coll, P(0.86 * s, H_ROOF + 0.14, 2.70),
                 point=f"beacon_{side}")
    for name, at in (("crane_base", BASE), ("crane_hinge", HINGE),
                     ("crane_tip", TIP), ("ram_foot", RAM_FOOT),
                     ("ram_head", RAM_HEAD)):
        assembly(name, coll, at, point=name)

    bpy.ops.wm.save_as_mainfile(filepath=OUT, compress=True)
    print(f"wrote {OUT}: {len(coll.objects)} objects")


def drum(asm, name, a, b, r, mat, sides=20):
    part(asm, name, loft([(a, r, r), (b, r, r)],
                         UP if abs((b - a).normalized().y) < 0.9 else RIGHT,
                         sides=sides), M[mat], levels=0)


def beacons(body):
    """Two amber beacons at the cab roof's corners, clear of the boom."""
    for s in (1, -1):
        c = P(0.86 * s, H_ROOF + 0.005, 2.70)
        drum(body, f"beacon_base{s}", c, c + UP * 0.05, 0.085, "black", 24)
        part(body, f"beacon{s}", loft(
            [(c + UP * (0.05 + dh), r, r) for dh, r in
             ((0.0, 0.072), (0.07, 0.07), (0.12, 0.058), (0.15, 0.035),
              (0.16, 0.004))], RIGHT, sides=24), M["beacon"], levels=0)


def deck(shell, body):
    """The tread-plate deck, its edge rails and lockers, the stack behind
    the cab, and the boxes the outriggers slide in."""
    box(shell, P(-0.52, 1.06, -3.42), P(0.52, 1.30, 0.95), "frame")
    box(shell, P(-1.18, 1.30, -3.42), P(1.18, H_DECK, 0.98), "tread")
    for s in (1, -1):
        part(body, f"rail{s}", slab(P(s * 1.19, 1.34, -1.22),
                                    (0.025, 0.075, 2.21)), M["cab"],
             levels=0, bevel=0.01)
        for i in range(9):
            z = -3.1 + i * 0.47
            box(shell, P(s * 1.213, 1.30, z), P(s * 1.219, 1.38, z + 0.20),
                "band" if i % 2 else "hazard")
        # A locker on the deck behind the cab, clear of the turntable.
        part(body, f"locker{s}", slab(P(s * 0.84, 1.62, 0.62),
                                      (0.31, 0.22, 0.32)), M["alu"],
             levels=0, bevel=0.015)
        box(shell, P(s * 1.148, 1.60, 0.52), P(s * 1.165, 1.64, 0.72),
            "black")
    for z in OUTRIGGERS.values():
        part(body, f"beam_box{z}", slab(P(0, 0.98, z), (1.13, 0.14, 0.16)),
             M["cab"], levels=0, bevel=0.012)
    part(body, "stack", tube([P(-0.46, 1.00, 1.04), P(-0.46, 2.60, 1.04),
                              P(-0.46, 2.72, 1.00)], 0.055, sides=14),
         M["chrome"], levels=0)
    # The slewing ring the turntable turns on.
    drum(body, "ring", BASE - UP * 0.02, BASE + UP * 0.10, 0.62, "steel",
         48)


def turntable(coll):
    """What slews: the bed, the two cheeks the boom hinges between, the
    winch, the ballast with its hazard stripes, and the cabin."""
    t = assembly("turntable", coll, BASE, mesh="turntable")
    shell = Shell()

    def at(x, h, z):
        return V((x, h, z))

    part(t, "bed", slab(at(0, 0.17, -0.20), (0.72, 0.06, 0.96)),
         M["crane"], levels=0, bevel=0.015)
    hinge = HINGE - BASE
    y, z = hinge.y, hinge.z
    cheek = [(0.22, -0.98), (0.22, 0.42), (0.62, 0.20), (y - 0.12, z + 0.24),
             (y + 0.10, z + 0.16), (y + 0.16, z), (y + 0.06, z - 0.16),
             (0.95, -1.00)]
    for s in (1, -1):
        part(t, f"cheek{s}", prism(cheek, s * 0.30, s * 0.38), M["crane"],
             levels=0, bevel=0.008, smooth=False)
    drum(t, "pin", at(-0.43, y, z), at(0.43, y, z), 0.09, "steel")
    foot = RAM_FOOT - BASE
    drum(t, "ram_pin", at(-0.40, foot.y, foot.z), at(0.40, foot.y, foot.z),
         0.06, "steel")
    # The winch between the cheeks, wound with rope.
    drum(t, "winch", at(-0.25, 0.62, -0.72), at(0.25, 0.62, -0.72), 0.19,
         "steel", 28)
    for s in (1, -1):
        drum(t, f"flange{s}", at(s * 0.24, 0.62, -0.72),
             at(s * 0.28, 0.62, -0.72), 0.27, "black", 28)
    # The ballast hung on the tail, striped where it swings out.
    part(t, "ballast", slab(at(0, 0.62, -1.28), (0.98, 0.42, 0.24)),
         M["ballast"], levels=0, bevel=0.03)
    zb = -1.523
    for i in range(6):
        x = -0.90 + i * 0.30
        shell.polygon([at(x + 0.15, 0.34, zb), at(x, 0.34, zb),
                       at(x + 0.15, 0.90, zb), at(x + 0.30, 0.90, zb)],
                      "hazard")
    shell.orient(0, lambda c: -FORWARD)
    cabin(shell, t, at)
    shell.build(t, "turntable_shell")


def cabin(shell, t, at):
    """The operator's cabin on the turntable's right: a painted tub under
    dark glazing on all sides, with a sloped screen."""
    x0, x1 = -1.10, -0.44
    tub = [(0.12, -0.42), (0.12, 0.72), (0.58, 0.84), (0.70, 0.80),
           (0.70, -0.42)]
    part(t, "tub", prism(tub, x0, x1), M["crane"], levels=0, bevel=0.02,
         smooth=False)
    glazing = [(0.70, -0.38), (0.70, 0.78), (1.50, 0.52), (1.50, -0.38)]
    part(t, "glazing", prism(glazing, x0 + 0.02, x1 - 0.02), M["glass"],
         levels=0, smooth=False)
    part(t, "cabin_roof", slab(at((x0 + x1) / 2, 1.53, 0.07),
                               (0.35, 0.04, 0.50)), M["crane"], levels=0,
         bevel=0.02)
    for x in (x0 + 0.02, x1 - 0.02):
        for a, b in ((at(x, 0.70, 0.79), at(x, 1.50, 0.53)),
                     (at(x, 0.70, 0.16), at(x, 1.50, 0.16)),
                     (at(x, 0.70, -0.39), at(x, 1.50, -0.39))):
            part(t, f"post{x}{a.z}", tube([a, b], 0.028, sides=8),
                 M["black"], levels=0)
    for z in (0.62,):
        c = at((x0 + x1) / 2, 1.61, z - 0.08)
        drum(t, "work_lamp", c, c + FORWARD * 0.07, 0.07, "black")
        drum(t, "work_lens", c + FORWARD * 0.07, c + FORWARD * 0.076, 0.06,
             "lens")
    part(t, "grab", tube([at(x0 - 0.03, 0.30, 0.10), at(x0 - 0.05, 0.40, 0.10),
                          at(x0 - 0.05, 1.10, 0.10),
                          at(x0 - 0.03, 1.20, 0.10)], 0.014, sides=6),
         M["alu"], levels=0)


def section(asm, name, z0, z1, w, h, drop, mat):
    """One boom section: flat topped, its underside folded to a keel."""
    half = [(w, h), (w, -h * 0.35), (w * 0.55, -h)]
    outline = half + [(-x, y) for x, y in reversed(half)]
    shell = Shell()
    rows = [[V((x, y - drop, z)) for x, y in outline] for z in (z0, z1)]
    start = shell.mark()
    shell.grid(rows, mat, wrap=True, smooth=False)
    shell.polygon(rows[0], mat)
    shell.polygon(rows[1], mat)
    shell.orient_closed(start)
    return shell, outline


def collar(asm, name, z, w, h, drop, mat):
    part(asm, name, slab(V((0, -drop, z)), (w + 0.03, h + 0.03, 0.05)),
         M[mat], levels=0, bevel=0.01)


def boom(coll):
    """Three nested sections. All are modelled drawn in, in the hinge's
    frame; the game slides the middle one half as far as the tip."""
    drop = HINGE.y - TIP.y
    outer = assembly("boom", coll, HINGE, mesh="boom")
    shell, _ = section(outer, "outer", -0.35, SECTION, 0.23, 0.25, drop,
                       "crane")
    for s in (1, -1):
        lettering(shell, "MOPPE", 0.30, 0.0,
                  V((s * 0.2315, -0.13, 1.95 if s > 0 else 0.95)) +
                  FORWARD * (1.1 if s > 0 else 0.0),
                  -FORWARD if s > 0 else FORWARD, UP, "band", font=FONT)
    shell.build(outer, "outer_shell")
    collar(outer, "outer_collar", SECTION, 0.23, 0.25, drop, "ballast")
    head = RAM_HEAD - HINGE
    for s in (1, -1):
        part(outer, f"lug{s}", slab(V((s * 0.13, head.y + 0.05, head.z)),
                                    (0.03, 0.12, 0.12)), M["crane"],
             levels=0, bevel=0.02)
    drum(outer, "lug_pin", V((-0.19, head.y, head.z)),
         V((0.19, head.y, head.z)), 0.045, "steel")

    middle = assembly("boom_middle", coll, HINGE, mesh="boom_middle")
    shell, _ = section(middle, "middle", 0.10, SECTION + 0.10, 0.185, 0.205,
                       drop, "inner")
    shell.build(middle, "middle_shell")
    collar(middle, "middle_collar", SECTION + 0.12, 0.185, 0.205, drop,
           "ballast")

    tip = assembly("boom_tip", coll, HINGE, mesh="boom_tip")
    shell, _ = section(tip, "inner", 0.20, SECTION + 0.24, 0.14, 0.16, drop,
                       "crane")
    shell.build(tip, "inner_shell")
    end = TIP - HINGE
    # The head: two cheeks round the sheaves the rope runs over.
    cheek = [(-drop + 0.17, SECTION + 0.18), (-drop - 0.17, SECTION + 0.18),
             (end.y - 0.12, end.z - 0.04), (end.y + 0.02, end.z + 0.12),
             (end.y + 0.20, end.z + 0.02)]
    for s in (1, -1):
        part(tip, f"head{s}", prism(cheek, s * 0.10, s * 0.14), M["crane"],
             levels=0, smooth=False)
    for x in (-0.05, 0.05):
        part(tip, f"sheave{x}", torus(V((x, end.y + 0.02, end.z - 0.06)),
                                      RIGHT, UP, 0.11, (0.025, 0.03), 28, 6),
             M["steel"], levels=0)
    drum(tip, "sheave_pin", V((-0.17, end.y + 0.02, end.z - 0.06)),
         V((0.17, end.y + 0.02, end.z - 0.06)), 0.035, "steel")


def ram(coll):
    """The lift ram along +z: the cylinder from its foot, and the rod from
    its head back toward the foot."""
    cylinder = assembly("ram", coll, RAM_FOOT, mesh="ram")
    drum(cylinder, "eye", V((-0.10, 0, 0)), V((0.10, 0, 0)), 0.10, "black")
    drum(cylinder, "barrel", V((0, 0, 0.05)), V((0, 0, 1.62)), 0.115,
         "ballast", 24)
    drum(cylinder, "gland", V((0, 0, 1.58)), V((0, 0, 1.68)), 0.13, "steel",
         24)
    rod = assembly("ram_rod", coll, RAM_HEAD, mesh="ram_rod")
    drum(rod, "rod", V((0, 0, 0)), V((0, 0, -1.70)), 0.065, "chrome")
    drum(rod, "rod_eye", V((-0.09, 0, 0)), V((0.09, 0, 0)), 0.09, "black")
    # The .blend shows both lying along the line between the ram's ends.
    d = (RAM_HEAD - RAM_FOOT).normalized()
    for a in (cylinder, rod):
        a.rotation_euler = (-math.atan2(d.y, d.z), 0, 0)


def hook(coll):
    """The hook block about the hook's throat, and a metre of its rope,
    which falls in two parts to the block's sheave."""
    top = 0.58
    at = V((TIP.x, TIP.y - 1.0, TIP.z))
    block = assembly("hook", coll, at, mesh="hook")
    for s in (1, -1):
        part(block, f"plate{s}", slab(V((s * 0.075, 0.42, 0)),
                                      (0.018, 0.19, 0.15)), M["hazard"],
             levels=0, bevel=0.03)
    part(block, "sheave", torus(V((0, 0.47, 0)), RIGHT, UP, 0.10,
                                (0.03, 0.03), 28, 6), M["steel"], levels=0)
    drum(block, "axle", V((-0.11, 0.47, 0)), V((0.11, 0.47, 0)), 0.035,
         "steel")
    drum(block, "shank", V((0, 0.12, 0)), V((0, 0.27, 0)), 0.045, "steel")
    path = [V((0, 0.14, 0))]
    for i in range(12):
        a = math.radians(100 - 270 * i / 11)
        path.append(V((0, 0.012 + 0.095 * math.sin(a),
                       0.095 * math.cos(a))))
    part(block, "hook", loft([(p, r, r) for p, r in zip(
        path, [0.036, 0.036, 0.038, 0.042, 0.046, 0.048, 0.048, 0.046, 0.042,
               0.036, 0.030, 0.022, 0.012])], RIGHT, sides=10), M["steel"],
         levels=0)
    assembly("hook_top", coll, at + UP * top)["moppe_point"] = "hook_top"
    rope = assembly("rope", coll, at + UP * top, mesh="rope")
    for z in (-0.09, 0.09):
        drum(rope, f"fall{z}", V((0, 0, z)), V((0, 1.0, z)), 0.013,
             "ballast", 6)


def outriggers(coll):
    """The left beam slides out of its box along +x with the jack at its
    end; the jack's foot goes down. The right pair is the left turned
    half round, which only the .blend's empties show."""
    for name, z in OUTRIGGERS.items():
        for s, side in ((1, "left"), (-1, "right")):
            at = P(s * 1.13, 0.98, z)
            first = name == "front" and s > 0
            beam = assembly(f"outrigger_{name}_{side}", coll, at,
                            mesh="outrigger" if first else None,
                            point=f"outrigger_{name}_{side}")
            jack = assembly(f"jack_{name}_{side}", coll, at,
                            mesh="jack" if first else None)
            for a in (beam, jack):
                a.rotation_euler = (0, 0, 0 if s > 0 else math.pi)
            part(beam, "beam", slab(V((-0.55, 0, 0)), (0.60, 0.095, 0.11)),
                 M["inner"], levels=0, bevel=0.008)
            part(beam, "housing", slab(V((0.05, 0.02, 0)),
                                       (0.085, 0.24, 0.10)), M["crane"],
                 levels=0, bevel=0.012)
            drum(jack, "leg", V((0.05, -0.32, 0)), V((0.05, 0.20, 0)), 0.055,
                 "chrome")
            part(jack, "pad", slab(V((0.05, -0.34, 0)), (0.17, 0.025, 0.17)),
                 M["ballast"], levels=0, bevel=0.01)


if __name__ == "__main__":
    build()
