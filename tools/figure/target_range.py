"""The five sun clocks. In Blender, then export_model.py -- target_range_model."""
import os
import sys
from math import cos, sin, tau

import bpy

sys.path.insert(0, os.path.dirname(__file__))
from shapes import (V, FORWARD, RIGHT, UP, assembly, blob, loft, material,
                    merge, part, slab, torus, tube)

bpy.ops.wm.read_factory_settings(use_empty=True)
gold = material('Spun brass', (1, .73, .29), metallic=.72, roughness=.26)
ink = material('Blue steel', (.09, .19, .23), metallic=.56, roughness=.39)
green = material('Copper roof', (.11, .48, .47), metallic=.32, coat=.18)
red = material('Lingonberry enamel', (.97, .14, .045), coat=.64, roughness=.3)
milk = material('Porcelain', (1, .94, .76), coat=.46, roughness=.38)
light = material('Amber glass', (1, .71, .18), emission=4, emit=True)
wood = [material('Larch ' + str(i), (.57+i*.055, .31+i*.048, .16+i*.032))
        for i in range(4)]
for paint in wood:
    paint['moppe_surface'] = 'wood'
for paint in (gold, ink, green):
    paint['moppe_surface'] = 'metal'


def group(name):
    return assembly(name, bpy.context.scene.collection, mesh=name)


def fit(parent, paint, *pieces, bevel=0):
    part(parent, paint.name, merge(*pieces), paint, levels=0,
         bevel=bevel, smooth=not bevel)


def hoop(r, z, width):
    return torus(z*FORWARD, FORWARD, UP, r, (width, width), 48, 6)


case = group('casework')
for i in range(-5, 6):
    crest = 1.4 - abs(i)*.084
    fit(case, wood[i % 4], slab(V((.23*i, (crest-3)/2, .94)),
                                V((.113, (crest+3)/2, .12))), bevel=.014)
for side in (-1, 1):
    x = 1.16*side
    fit(case, green, slab(V((x, -1, .75)), V((.091, 2, .16))), bevel=.02)
    beam = V((1, -.38*side, 0)).normalized()
    axes = (beam, FORWARD.cross(beam), FORWARD)
    for y, paint, depth in [(1.22, green, .43), (1.146, gold, .44)]:
        fit(case, paint, slab(V((.63*side, y, .77)),
                              V((.704, .05, depth)), axes), bevel=.019)
    fit(case, ink, tube([V((x, .84, .58)), V((x*.6, .84, .58)),
                         V((x*.6, .63, .44))], .045))
    for y in (-.83, .84):
        fit(case, gold, blob(V((x, y, .56)), (.061, .05, .052)))
fit(case, ink, slab(V((0, -1.76, .095)), V((.082, 1.23, .084))),
    tube([V((-.53, -.74, 0)), V((.53, -.74, 0))], .075, sides=12))
fit(case, gold, hoop(.863, .68, .048), hoop(.495, .68, .04))
fit(case, green, tube([FORWARD*.68, FORWARD*.83], .86, sides=48))

# Alternating long and short repoussé petals. The dial turns behind
# the hinged plate; its luminous twin comes out when the clock sings.
rose = group('sun')
flash = group('lantern')
petals = []
for i in range(16):
    a = tau*i/16
    axis = RIGHT*cos(a) + UP*sin(a)
    petals.append(loft([(axis*r + FORWARD*.54, w, d) for r, w, d in
                        [(.15, .02, .012), (.44, .103, .08),
                         (.63, .066, .06), (.95-.19*(i % 2), .008, .01)]],
                       FORWARD.cross(axis), sides=6))
for face, paint in [(rose, gold), (flash, light)]:
    fit(face, paint, *petals, blob(V((0, 0, .48)), (.317, .317, .14), 24, 8))
    fit(face, red, hoop(.337, .46, .033))
fit(flash, light, hoop(.958, .44, .056))

plate = group('dial')
fit(plate, ink, tube([FORWARD*-.079, FORWARD*.064], .737, sides=48))
fit(plate, gold, hoop(.707, -.086, .032), hoop(.244, -.118, .018))
for i, r in enumerate((.683, .546, .395, .316, .235)):
    z = -.078-.009*i
    fit(plate, red if i % 2 == 0 else milk,
        tube([FORWARD*z, FORWARD*(z-.012)], r, sides=48))
fit(plate, gold, blob(V((0, 0, -.13)), (.078, .078, .043), 16, 6))

chest = group('chest')
for i in range(5):
    fit(chest, wood[i % 4], slab(V((.209*(i-2), 0, 0)),
                                 V((.103, .517, .519))), bevel=.012)
for s in (-1, 1):
    fit(chest, ink, slab(V((.419*s, 0, 0)), V((.048, .55, .54))), bevel=.01)
    fit(chest, wood[3], slab(V((0, .505*s, 0)), V((.58, .075, .58))),
        bevel=.021)
    for t in (-1, 1):
        fit(chest, gold, blob(V((.419*s, .504*t, -.58)), (.041, .041, .022)))
    fit(chest, red, tube([V((-.35, s*.34, -.55)), V((.35, -s*.34, -.55))],
                         .044, sides=5))

deck = group('deck')
for i in range(9):
    fit(deck, wood[i % 4], slab(V((0, .045, .2*(i-4))), V((2, .045, .098))),
        bevel=.008)
fit(deck, gold, slab(V((0, .09, .78)), V((2, .008, .05))), bevel=.005)

bpy.ops.wm.save_as_mainfile(filepath=os.path.abspath('models/target_range.blend'),
                            compress=True)
