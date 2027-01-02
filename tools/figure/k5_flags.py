"""Little Country: two hand-sewn trail marks and the scoop sight.

Run with Blender, then export_model.py -- k5_flags_model.
"""
import math
import os
import sys
import bpy

sys.path.insert(0, os.path.dirname(__file__))
from shapes import (V, RIGHT, UP, FORWARD, Cage, assembly, blob, material,
                    merge, part, torus, tube)

bpy.ops.wm.read_factory_settings(use_empty=True)
scene = bpy.context.scene
scene.unit_settings.length_unit = 'MILLIMETERS'


def paint(name, rgb, swatch, **finish):
    mat = material(name, rgb, **finish)
    mat['moppe_surface'] = swatch
    return mat


cane = paint('Split cane', (.82, .55, .28), 'wood', roughness=.58)
brass = paint('Honey brass', (.96, .69, .34), 'metal', metallic=.84,
              roughness=.32)
flax = paint('Sail thread', (1, .89, .66), 'linen', sheen=.33)
red = paint('Madder', (.94, .22, .09), 'canvas', sheen=.24)
jade = paint('Verdigris', (.12, .81, .59), 'canvas', sheen=.24)


def mm(x, y, z=0):
    return V((x, y, z)) * .001


def sew(group, name, mat, *pieces):
    part(group, name, merge(*pieces), mat, levels=0)


def cloth(x, y, offset=0):
    return mm(x, 63 + y - .088*x + 1.4*math.sin(.135*x),
              offset + x*min(.13, .003*x)*math.sin(x*.19 + .091*y))


def pennant(group, passed, far):
    n = 6 if far else 12
    sew(group, 'Cane', cane, tube([mm(0, -6), mm(0, 79)], .00155, sides=n))
    sew(group, 'Finial', brass, blob(mm(0, 79), (.00265,)*3, n, n//2))
    if not far:
        sew(group, 'Nodes', cane, *(torus(mm(0, y), UP, RIGHT, .00154,
            (.00034, .00056), 10, 5) for y in (21, 47)))
    for y in (52, 74):
        sew(group, 'Knots', flax, *(torus(mm(0, y+d), UP+.17*RIGHT, RIGHT,
            .00193, (.00061, .0006), n, 5) for d in (-.6, .5)))
    sheet = Cage()
    rows = 2 if far else 6
    for i in range(n+1):
        x = 2.2 + 41.8*i/n
        span = 12 - 11.6*i/n
        for j in range(rows+1):
            k = len(sheet.verts)
            sheet.verts.append(cloth(x, span*(2*j/rows - 1)))
            if i and j:
                sheet.faces.append([k-rows-2, k-1, k, k-rows-1])
    obj = part(group, 'Bias cut', sheet, jade if passed else red, levels=0)
    hem = obj.modifiers.new('Hem', 'SOLIDIFY')
    hem.thickness, hem.offset = .00042, 0
    obj.modifiers.new('Crease', 'EDGE_SPLIT').split_angle = math.pi/4
    if not far:
        for sign in (-1, 1):
            def edge(i):
                return cloth(3+i*2.54, sign*(10.3-.66*i))
            sew(group, 'Running stitch', flax, *(tube([edge(i), edge(i+.63)],
                .00059, sides=5) for i in range(15)))
        sew(group, 'Binding', flax, *(tube([cloth(3.4, j*3-.9),
            cloth(3.4, j*3+.9)], .00058, sides=5) for j in range(-3, 4)))
    for side in (-1, 1):
        def radial(i, count, r, rise=.48):
            t = i*math.tau/count
            return cloth(12+r*math.sin(t), r*math.cos(t), side*rise)
        if passed:
            star = Cage()
            star.verts = [radial(0, 1, 0, 1.65)] + [
                radial(i, 10, 2.85 if i%2 else 7) for i in range(10)]
            star.faces = [[0, 1+(i+1)%10, 1+i][::side] for i in range(10)]
            part(group, 'Evening star', star, flax, levels=0, smooth=False)
        else:
            sew(group, 'Sun', flax, blob(radial(0, 1, 0), (.0035,.0035,.00068), n, 5))
            if not far:
                sew(group, 'Rays', flax, *(tube([radial(i, 8, 4.4),
                    radial(i, 8, 6.7)], .00056, sides=5) for i in range(8)))


def sight(group, loaded, far):
    sew(group, 'Bent wire', brass, torus(V(), UP, RIGHT, .051, (.003, .003),
                                        32 if far else 64, 6 if far else 12))
    for i in range(4):
        turns = []
        for j in range(-5, 6) if not far else [0]:
            a = i*math.pi/2 + j*.031
            axis = math.cos(a)*RIGHT + math.sin(a)*FORWARD
            turns.append(torus(.051*axis, axis.cross(UP), UP, .0032,
                               (.00094, .008 if far else .00094), 10, 5))
        sew(group, 'Whipping', flax if i%2 else jade if loaded else red, *turns)


for far in (False, True):
    for i, name in enumerate(('sun', 'star', 'empty', 'full')):
        key = name + ('_far' if far else '')
        group = assembly(key, scene.collection, mm((-71, -18, 65, 65)[i],
                         65 if i == 3 else 0, -160 if far else 0), mesh=key)
        (pennant if i < 2 else sight)(group, i%2, far)

bpy.ops.wm.save_as_mainfile(filepath=os.path.abspath('models/k5_flags.blend'),
                            compress=True)
