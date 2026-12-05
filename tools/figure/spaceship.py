"""Build the trailhead's twin-engine orbital survey shuttle, in metres."""

import os
import sys
import bpy

sys.path.insert(0, os.path.dirname(__file__))
from shapes import RIGHT, UP, V, assembly, loft, material, part, slab, tube


def build():
    bpy.ops.wm.read_factory_settings(use_empty=True)
    root = assembly("body", bpy.context.scene.collection, V((0, 0, 0)),
                    mesh="body")
    ivory = material("ceramic", (0.90, 0.88, 0.79), roughness=0.43)
    tile = material("heat_shield", (0.13, 0.15, 0.18), roughness=0.78)
    steel = material("titanium", (0.50, 0.54, 0.59), metallic=0.83)
    orange = material("rescue_orange", (0.95, 0.35, 0.08), coat=0.5)
    visor = material("flight_deck", (0.09, 0.26, 0.32), metallic=0.52,
                     roughness=0.12, coat=0.85)
    glow = material("ion_core", (0.36, 0.83, 1.00), emit=True)

    def shell(name, sections, finish, ref=RIGHT, sides=12):
        rings = [(V(p), w, h) for p, w, h in sections]
        part(root, name, loft(rings, ref, sides=sides), finish, levels=0)

    shell("pressure_hull", [((0, 1.24, -2.95), 0.89, 0.53),
                            ((0, 1.27, -2.50), 1.24, 0.79),
                            ((0, 1.32, 0.55), 1.14, 0.81),
                            ((0, 1.15, 2.45), 0.67, 0.48),
                            ((0, 1.00, 3.80), 0.18, 0.16)], ivory)
    shell("thermal_keel", [((0, 0.98, -2.94), 0.85, 0.28),
                           ((0, 0.98, -2.50), 1.16, 0.55),
                           ((0, 0.99, 0.45), 1.06, 0.50),
                           ((0, 0.94, 2.65), 0.57, 0.32),
                           ((0, 0.96, 3.83), 0.19, 0.12)], tile)
    shell("cockpit", [((0, 1.83, -0.5), 0.72, 0.18),
                      ((0, 1.92, 0.02), 0.86, 0.55),
                      ((0, 1.85, 0.90), 0.70, 0.49),
                      ((0, 1.49, 2.26), 0.49, 0.14)], visor, sides=8)
    for side in (-1, 1):
        def wing_section(x, y, z, thickness, chord):
            return ((side*x, y, z), thickness, chord)
        shell("delta_wing", [wing_section(0.73, 1.18, -0.37, 0.27, 2.22),
                             wing_section(2.40, 1.18, -1.11, 0.20, 1.60),
                             wing_section(4.10, 1.30, -2.0, 0.09, 0.67)],
              ivory, UP, 8)
        shell("wing_tip", [wing_section(4.08, 1.30, -2.0, 0.10, 0.68),
                           wing_section(4.35, 1.38, -2.10, 0.08, 0.51)],
              orange, UP, 8)
        x = side * 1.72
        shell("engine", [((x, 1.25, -2.85), 0.55, 0.55),
                         ((x, 1.27, -2.28), 0.65, 0.64),
                         ((x, 1.25, -0.38), 0.57, 0.52),
                         ((x, 1.18, 0.66), 0.25, 0.27)], steel)
        shell("nozzle", [((x, 1.25, -3.27), 0.57, 0.57),
                         ((x, 1.25, -2.84), 0.45, 0.45)], tile)
        shell("exhaust", [((x, 1.25, -3.28), 0.40, 0.40),
                          ((x, 1.25, -3.26), 0.40, 0.40)], glow)
        shell("tail_fin", [((x, 1.65, -1.92), 0.11, 0.88),
                           ((x+side*0.35, 2.62, -2.37), 0.07, 0.49),
                           ((x+side*0.46, 2.93, -2.53), 0.055, 0.34)],
              ivory, RIGHT, 8)
    for x, z in ((0, 2), (-1.6, -1.5), (1.6, -1.5)):
        part(root, "landing_strut",
             tube([V((x, 0.09, z)), V((x*0.88, 1.04, z-0.18))],
                  0.078, sides=10), steel, levels=0)
        part(root, "landing_shoe", slab(V((x, 0.08, z)), (0.28, 0.08, 0.40)),
             tile, levels=0, bevel=0.04)
    out = os.path.join(os.path.dirname(__file__), "../../models/spaceship.blend")
    bpy.ops.wm.save_as_mainfile(filepath=os.path.abspath(out), compress=True)


if __name__ == "__main__":
    build()
