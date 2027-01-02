"""Station furniture. Run Blender -b --factory-startup --python
tools/figure/railway_platform.py --python tools/figure/export_model.py -- platform_model.
The canopy soffit is four metres above the walk. The paving uses rail datum.
"""

import math
import os
import sys

import bpy

sys.path.insert(0, os.path.dirname(__file__))
from shapes import (V, RIGHT, UP, FORWARD, assembly, material, merge, part,
                    slab, torus, tube)

bpy.ops.wm.read_factory_settings(use_empty=True)
scene = bpy.context.scene.collection


def paint(name, rgb, roughness, **finish):
    colour = tuple(v / 255 for v in bytes.fromhex(rgb))
    return material(name, colour, roughness=roughness, **finish)


green = paint('Bottle enamel', '15605c', .33, coat=.42)
brass = paint('Rolled brass', 'edb662', .34, metallic=.78)
ink = paint('Graphite', '18252d', .56)
ivory = paint('Backlit opal', 'ffe9bf', .38, emit=True, emission=.82)
navy = paint('Vitreous blue', '123753', .32, coat=.48)
amber = paint('Signal yellow', 'ffba25', .64)


def box(root, mat, centre, size, bevel=0):
    part(root, mat.name, slab(V(centre), V(size) / 2), mat,
         levels=0, bevel=bevel, smooth=False)


# The board's core and two suspension rods remain in the long-range mesh.
# Seat the enamel just behind the two planes of world text at +/-105 mm.
sign = assembly('Station name', scene, mesh='sign')
sign['moppe_ao_spacing'] = .28
box(sign, navy, (0, 2.83, 0), (4.02, .68, .18), .028)
box(sign, green, (0, 3.19, 0), (4.14, .085, .26), .016)
box(sign, amber, (0, 2.49, 0), (4.04, .056, .19), .012)
for side in (-1, 1):
    x = side * 1.45
    box(sign, green, (x, 3.65, 0), (.105, .93, .12), .015)
    for y in (3.26, 3.87):
        box(sign, brass, (x, y, 0), (.17, .065, .18), .01)
    # Cast knees spring from the head rail up to the suspension shoes.
    points = [V((x - side * .56 * (1 - math.sin(t)),
                 3.22 + .54 * (1 - math.cos(t)), 0))
              for t in (i * math.pi / 16 for i in range(9))]
    part(sign, 'Quadrant', tube(points, .042, FORWARD, 8), green, levels=0)
    box(sign, green, (x, 3.98, 0), (.48, .115, .32), .02)
    box(sign, brass, (side * 1.96, 2.835, 0), (.024, .59, .196))

# A turned case on a short dropper above the trackside end of the sign.
hub = V((-2.5, 2.92, 0))
assembly('Spindle', scene, origin=hub, point='spindle')
box(sign, green, (-2, 3.82, 0), (1.26, .12, .14), .022)
box(sign, green, (-2.5, 3.55, 0), (.11, .5, .12), .012)
box(sign, brass, (-2.5, 3.405, 0), (.19, .075, .17), .012)
part(sign, 'Stay', tube([V((-2.28, 3.82, 0)), V((-1.45, 3.29, 0))],
                       .041, FORWARD, 8), green, levels=0)
for mat, radius, depth in ((green, .472, .105), (ivory, .418, .12)):
    part(sign, mat.name, tube([hub - FORWARD * depth, hub + FORWARD * depth],
                              radius, RIGHT, 48), mat, levels=0, smooth=False)
for face in (-1, 1):
    for mat, radius, section in ((green, .45, .03), (brass, .418, .012)):
        ring = torus(hub + FORWARD * (.113 * face), FORWARD, RIGHT,
                     radius, (section, section), 48, 6)
        part(sign, 'Bezel', ring, mat, levels=0)
ticks = []
for i in range(60):
    angle = math.tau * i / 60
    radial = RIGHT * math.sin(angle) + UP * math.cos(angle)
    width, length = (.019, .048) if i % 5 == 0 else (.007, .013)
    ticks.append(slab(hub + radial * (.39 - length), (width, length, .13),
                      (radial.cross(FORWARD), radial, FORWARD)))
part(sign, 'Minutes', merge(*ticks), ink, levels=0, smooth=False)

# Four metres of platform. Leave the old deck visible in the joints.
# A half bond between courses breaks up the long sightline to the train.
deck = assembly('Boarding edge', scene, origin=V((-5, -1, 0)), mesh='deck')
stone = [paint('Granite ' + str(i), rgb, .84) for i, rgb in enumerate(
    ('bcb4a5', 'b4ae9f', 'b9b1a5', 'b6ad9e', 'bcb5aa'))]
kerb = paint('Honed coping', 'eae1ca', .71)
drain = paint('Basalt', '615e59', .76)
for row in range(7):
    cuts = [-2, -1, 0, 1, 2] if row % 2 == 0 else [-2, -1.5, -.5, .5, 1.5, 2]
    for i, (a, b) in enumerate(zip(cuts, cuts[1:])):
        tone = stone[(row * 3 + i * 2 + row * i) % len(stone)]
        box(deck, tone, (3.3 + .8 * row, .975, (a + b) / 2),
            (.792, .074, b - a - .008), .007)
for i in range(4):
    z = i - 1.5
    box(deck, kerb, (1.965, .916, z), (.368, .2, .988), .016)
    box(deck, amber, (2.25, .97, z), (.284, .098, .988), .009)
    box(deck, stone[1], (2.6, .972, z), (.4, .08, .988), .009)
    for rib in range(4):
        box(deck, kerb, (2.465 + .09 * rib, 1.014, z), (.05, .02, .91), .007)
    box(deck, drain, (2.85, .97, z), (.094, .08, .986), .008)

bpy.context.preferences.filepaths.save_version = 0
bpy.ops.wm.save_as_mainfile(filepath=os.path.abspath(os.path.join(
    os.path.dirname(__file__), '../../models/platform.blend')), compress=True)
