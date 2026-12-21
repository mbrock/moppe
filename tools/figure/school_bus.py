"""Short, forward-control school bus on the work trucks' chassis.

Blender -b --factory-startup --python tools/figure/school_bus.py
"""

import math
import os
import sys

import bpy

sys.path.insert(0, os.path.dirname(__file__))
from shapes import V, RIGHT, UP, FORWARD, assembly, loft, part, slab
from bodywork import M, Shell, box, lettering
import lorry
from lorry import P, FONT

REAR = -3.24
PLATE = "BUS 042"


def build():
    bpy.ops.wm.read_factory_settings(use_empty=True)
    coll = bpy.data.collections.new("school_bus")
    bpy.context.scene.collection.children.link(coll)
    lorry.make_materials({
        "cab": dict(colour=(1.0, 0.69, 0.035), roughness=0.29, coat=0.9),
        "bumper": dict(colour=(0.09, 0.09, 0.10), roughness=0.45),
        "red": dict(colour=(0.87, 0.035, 0.025), coat=0.7),
        "vinyl": dict(colour=(0.12, 0.22, 0.21), roughness=0.55),
    })
    body = assembly("body", coll, V((0, 0, 0)), mesh="body")
    shell = Shell()
    lorry.cab(shell, body, (1.32, 1.41),
              lambda tag: "black" if tag == "band" else "cab")
    lorry.front_end(shell, body, "chrome", "MOPPE", PLATE)
    lorry.chassis(shell, body, REAR)
    lorry.rear_guards(shell, body)
    lorry.rear_bar(shell, body, REAR, PLATE)
    lorry.glass(coll)
    panes = Shell()

    def block(name, centre, radii, paint, bevel=0.012):
        part(body, name, slab(centre, radii), M[paint], levels=0, bevel=bevel)

    # The raised crown runs out over the windscreen as a destination board.
    block("crown", P(0, 2.86, -0.13), (1.2, 0.23, 3.12), "cab", 0.115)
    block("hatch", P(0, 3.11, -0.7), (0.48, 0.045, 0.42), "alu", 0.035)
    box(shell, P(-1.2, 1.17, REAR), P(1.2, 1.29, 1.12), "under")
    for side in (-1, 1):
        x = side * 1.17
        block("skirt", P(x, 1.48, -1.06), (0.03, 0.32, 2.18), "cab")
        for h in (1.21, 1.365, 1.76, 2.64):
            block("rub_rail", P(side * 1.21, h, -1.06),
                  (0.025, 0.042, 2.18), "black")
        lettering(shell, "SCHOOL BUS", 0.31, 0, P(1.206 * side, 1.56, -1.5),
                  -side * FORWARD, UP, "black", font=FONT)
        for i in range(6):
            z = -3.2 + i * 0.856
            block("pillar", P(x, 2.21, z), (0.032, 0.43, 0.045), "black")
            if i == 5:
                break
            block("sash", P(x, 2.27, z + 0.428), (0.035, 0.02, 0.428), "black")
            start = panes.mark()
            panes.polygon([P(x, h, t) for h, t in (
                (1.79, z), (2.64, z), (2.64, z + 0.856), (1.79, z + 0.856))],
                "glass")
            panes.orient(start, lambda c: side * RIGHT)
            block("bench", P(0.69 * side, 1.66, z + 0.36),
                  (0.42, 0.075, 0.25), "vinyl", 0.05)
            block("backrest", P(0.69 * side, 1.93, z + 0.13),
                  (0.42, 0.35, 0.07), "vinyl", 0.055)

    block("rear", P(0, 1.45, -3.21), (1.19, 0.35, 0.03), "cab")
    block("rear_glazing", P(0, 2.21, -3.21), (1.17, 0.42, 0.025), "black")
    for x in (-0.8, 0, 0.8):
        block("rear_window", P(x, 2.21, -3.24), (0.33, 0.35, 0.012), "glass")
    for side in (-1, 1):
        block("exit_seal", P(0.395 * side, 1.88, -3.25),
              (0.023, 0.75, 0.015), "black")
    block("handle", P(-0.21, 1.55, -3.27), (0.11, 0.025, 0.03), "chrome")
    lettering(shell, "42", 0.32, 0, P(0.8, 1.46, -3.245),
              -RIGHT, UP, "black", font=FONT)

    for end, z in ((1, 2.99), (-1, -3.25)):
        lettering(shell, "SCHOOL BUS", 0.265, 0, P(0, 2.85, z + end * 0.006),
                  end * RIGHT, UP, "black", condense=0.87, font=FONT)
        for x in (-0.97, -0.76, 0.76, 0.97):
            centre = P(x, 2.85, z)
            for r, d, mat in ((0.104, 0.025, "black"), (0.082, 0.04,
                               "tail_light" if abs(x) > 0.9 else "amber")):
                part(body, "warning", loft([(centre, r, r),
                     (centre + end * d * FORWARD, r, r)], UP, sides=16),
                     M[mat], levels=0)

    # Folded stop paddle on the driver's side.
    for x, r, mat in ((1.25, 0.36, "plate"), (1.266, 0.33, "red")):
        ring = [P(x, 1.65 + r * math.sin(a), 0.64 + r * math.cos(a))
                for a in [(i + 0.5) * math.pi / 4 for i in range(8)]]
        shell.polygon(list(reversed(ring)), mat)
    lettering(shell, "STOP", 0.19, 0, P(1.27, 1.65, 0.64),
              -FORWARD, UP, "plate", font=FONT)
    panes.build(bpy.data.objects["glass"], "saloon_panes")
    shell.build(body, "body_shell")
    lorry.wheels(coll, "black", hub="chrome")
    lorry.seats(coll)
    lorry.steering(coll)
    lorry.points(coll)
    for s, tag in ((1, "l"), (-1, "r")):
        assembly(f"taillight_{tag}", coll, P(0.87 * s, 0.70, REAR - 0.05),
                 point=f"taillight_{tag}")
    bpy.ops.wm.save_as_mainfile(
        filepath=os.path.join(lorry.ROOT, "models", "school_bus.blend"),
        compress=True)


if __name__ == "__main__":
    build()
