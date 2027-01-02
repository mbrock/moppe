"""Trail portal and four-place cykelställ, in metres around each footing.

nix run .#blender -- -b --factory-startup --python tools/figure/trail_entry.py
nix run .#blender -- -b models/trail_entry.blend --python \
    tools/figure/export_model.py -- trail_entry_model
"""

from pathlib import Path
import sys

import bpy

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
from shapes import FORWARD, RIGHT, UP, V, assembly, material, part, slab, tube

bpy.ops.wm.read_factory_settings(use_empty=True)
collection = bpy.context.scene.collection


def timber(name, colour, roughness):
    mat = material(name, colour, roughness=roughness)
    mat["moppe_named_paint"] = True
    return mat


pine = timber("pine", (0.68, 0.52, 0.35), 0.69)
posts = timber("posts", (0.56, 0.49, 0.40), 0.84)
feet = timber("feet", (0.50, 0.42, 0.34), 0.86)
sleepers = timber("sleepers", (0.39, 0.33, 0.26), 0.88)
knees = [timber(name, (0.60, 0.45, 0.30), 0.78) for name in ("rising", "falling")]
shakes = timber("shakes", (0.36, 0.30, 0.26), 0.81)
iron = material("Blackened straps", (0.26, 0.27, 0.26), metallic=0.74, roughness=0.52)
zinc = material("Galvanised steel", (0.61, 0.64, 0.63), metallic=0.83, roughness=0.39)
blaze = material("Trail paint", (0.92, 0.32, 0.10), roughness=0.71)


def board(group, name, at, size, mat, bevel=0.009, axes=(RIGHT, UP, FORWARD)):
    part(
        group,
        name,
        slab(V(at), V(size) * 0.5, axes),
        mat,
        levels=0,
        smooth=False,
        bevel=bevel,
    )


def bolt(group, x, y, depth):
    ends = [V((x, y, sign * (depth + 0.012))) for sign in (-1, 1)]
    part(
        group, "Through bolt", tube(ends, 0.021, sides=6), zinc, levels=0, smooth=False
    )


arch = assembly("Portal", collection, mesh="arch")
arch["moppe_ao_spacing"] = 0.26
board(arch, "Lintel", (0, 2.34, 0), (2.92, 0.20, 0.19), pine, 0.016)
board(arch, "Ridge bearer", (0, 2.476, 0), (2.86, 0.104, 0.16), sleepers)
for i, sign in enumerate((-1, 1)):
    x = sign * 1.18
    board(arch, "Standard", (x, 0.91, 0), (0.17, 3.02, 0.17), posts, 0.014)
    board(arch, "Trail band", (x, 1.40, 0), (0.182, 0.16, 0.182), blaze, 0.012)
    board(arch, "Post shoe", (x, 0.09, 0), (0.19, 0.38, 0.19), iron)
    bolt(arch, x, 0.21, 0.095)
    # Both ends of each knee disappear into the mortises.
    along = (UP - sign * RIGHT).normalized()
    board(
        arch,
        "Knee",
        (sign * 0.84, 2.0, 0),
        (0.13, 0.84, 0.12),
        knees[i],
        0.01,
        (along.cross(FORWARD), along, FORWARD),
    )
    board(arch, "Lintel strap", (x, 2.34, 0), (0.084, 0.218, 0.21), iron, 0.006)
    bolt(arch, x, 2.34, 0.105)
    bolt(arch, x, 1.72, 0.085)
    bolt(arch, sign * 0.57, 2.30, 0.095)

    # A solid underboard keeps daylight out of the joints at a distance.
    slope = V((0, -sign * 0.52, 1)).normalized()
    axes = (RIGHT, slope.cross(RIGHT), slope)
    board(
        arch,
        "Roof deck",
        (0, 2.493, sign * 0.13),
        (3.02, 0.052, 0.31),
        sleepers,
        0.005,
        axes,
    )
    for j in range(13):
        length = (0.366, 0.385, 0.375, 0.392, 0.38)[(j + i) % 5]
        board(
            arch,
            "Tarred shake",
            ((j - 6) * 0.24, 2.533, sign * 0.151),
            (0.235, 0.046, length),
            shakes,
            0.004,
            axes,
        )
board(arch, "Ridge flashing", (0, 2.625, 0), (3.14, 0.065, 0.118), iron, 0.012)

rack = assembly("Cycle stand", collection, mesh="rack")
rack["moppe_ao_spacing"] = 0.20
for z in (-0.24, 0.24):
    board(rack, "Sleeper", (0, -0.09, z), (2.04, 0.32, 0.14), sleepers)
for x in (-0.92, 0.92):
    board(rack, "Upright", (x, 0.21, 0), (0.115, 1.22, 0.11), posts)
    board(rack, "Cross foot", (x, 0.103, 0), (0.13, 0.08, 0.62), feet)
    board(rack, "Saddle strap", (x, 0.707, 0), (0.082, 0.188, 0.14), iron, 0.006)
    bolt(rack, x, 0.747, 0.07)
    bolt(rack, x, 0.646, 0.07)
board(rack, "Hitching rail", (0, 0.745, 0), (2.08, 0.09, 0.12), pine, 0.014)

# Bend each pair around the tyre. The front mouths flare to guide a wheel
# into the original four slots, each 74 mm clear at the narrowest point.
for centre in (-0.63, -0.21, 0.21, 0.63):
    for side in (-1, 1):
        x = centre + side * 0.055
        path = [
            V((x + flare * side, y, z))
            for y, z, flare in (
                (0.05, -0.24, 0),
                (0.407, -0.24, 0),
                (0.455, -0.22, 0),
                (0.47, -0.17, 0),
                (0.45, -0.125, 0),
                (0.15, 0.215, 0.026),
                (0.105, 0.24, 0.032),
                (0.05, 0.24, 0.032),
            )
        ]
        part(rack, "Wheel bow", tube(path, 0.018, RIGHT, sides=8), zinc, levels=0)
        for foot in (path[0], path[-1]):
            board(rack, "Socket", foot + UP * 0.034, (0.065, 0.036, 0.084), iron, 0.004)
rack.location.x = 4
bpy.ops.wm.save_as_mainfile(
    filepath=str(HERE.parents[1] / "models/trail_entry.blend"), compress=True
)
