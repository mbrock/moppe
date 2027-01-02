"""Vägvisare: a shod timber standard and the clamp for one arrow.

nix run .#blender -- -b --factory-startup --python tools/figure/fingerpost.py
nix run .#blender -- -b models/fingerpost.blend --python \
    tools/figure/export_model.py -- fingerpost_model
"""

from math import pi, sqrt
from pathlib import Path
import sys

import bpy

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
from shapes import RIGHT, UP, V, assembly, loft, material, part, slab, tube

bpy.ops.wm.read_factory_settings(use_empty=True)
collection = bpy.context.scene.collection
pine = material("pine", (0.59, 0.49, 0.36), roughness=0.82)
pine["moppe_named_paint"] = True
iron = material("Forged iron", (0.24, 0.25, 0.24), metallic=0.69, roughness=0.56)
zinc = material("Bolt heads", (0.68, 0.65, 0.57), metallic=0.78, roughness=0.4)
red = material("Falu red", (0.79, 0.21, 0.10), roughness=0.66)
cream = material("Linseed white", (0.96, 0.89, 0.72), roughness=0.72)

post = assembly("Standard", collection, mesh="standard")


def turning(name, sections, paint, sides=4, closed=(True, True)):
    # Sections specify the half-width across the flats of the square cap.
    scale = sqrt(2) if sides == 4 else 1
    rings = [(UP * y, r * scale, r * scale) for y, r in sections]
    cage = loft(rings, RIGHT, sides=sides, turn=pi / sides, close=closed)
    part(post, name, cage, paint, levels=0, smooth=False)


# The post is sunk 30 cm. The first arm sits at 2.70 m, the last at 75 cm.
turning(
    "Heartwood",
    [(0.28, 0.092), (0.52, 0.085), (2.97, 0.085)],
    pine,
    closed=(False, False),
)
turning(
    "Shoe", [(-0.30, 0.10), (0.31, 0.10), (0.34, 0.092)], iron, closed=(False, False)
)
turning("Ferrule", [(0.28, 0.108), (0.325, 0.108)], zinc)
turning("Neck", [(2.88, 0.10), (2.925, 0.10)], iron)
turning(
    "Coved eaves", [(2.92, 0.125), (2.95, 0.16), (2.96, 0.208), (3.02, 0.208)], cream
)
turning("Drip", [(3.01, 0.225), (3.035, 0.225)], iron)
turning("Painted hip", [(3.03, 0.24), (3.068, 0.24), (3.10, 0.17), (3.205, 0.05)], red)
turning("Crown", [(3.20, 0.058), (3.237, 0.058), (3.26, 0.028)], zinc, sides=6)

# The cheeks stop short of the Slug border and the first letter on either
# face. The arrows vary in length but always have the same 45 mm thickness.
clamp = assembly("Heel iron", collection, mesh="clamp")
part(
    clamp,
    "Strap",
    slab(V((0.149, 0, 0)), V((0.033, 0.11, 0.034))),
    iron,
    levels=0,
    smooth=False,
)
for y in (-0.064, 0.064):
    ends = [V((0.149, y, z)) for z in (-0.049, 0.049)]
    part(clamp, "Coach bolt", tube(ends, 0.021, sides=6), zinc, levels=0, smooth=False)
clamp.location.x = 0.6
bpy.ops.wm.save_as_mainfile(
    filepath=str(HERE.parents[1] / "models/fingerpost.blend"), compress=True
)
