"""Run in Blender, then export_model.py -- soccer_model."""

import math
from pathlib import Path

import bmesh
import bpy
from mathutils import Vector

bpy.ops.wm.read_factory_settings(use_empty=True)
scene = bpy.context.scene.collection.objects


def assembly(name):
    root = bpy.data.objects.new(name, None)
    root['moppe_mesh'] = name
    scene.link(root)
    return root


def finish(name, rgb, roughness, coat=0):
    mat = bpy.data.materials.new(name)
    mat.use_nodes = True
    shader = mat.node_tree.nodes['Principled BSDF'].inputs
    mat.diffuse_color = shader['Base Color'].default_value = (*rgb, 1)
    shader['Roughness'].default_value = roughness
    shader['Coat Weight'].default_value = coat
    if coat:
        mat['moppe_surface'] = 'leather'
    return mat


def piece(parent, name, points, faces, mat):
    mesh = bpy.data.meshes.new(name)
    mesh.from_pydata(points, [], faces)
    mesh.materials.append(mat)
    mesh.update()
    obj = bpy.data.objects.new(name, mesh)
    obj.parent = parent
    scene.link(obj)
    return obj


# Truncate an icosahedron. Each panel has a domed belly, rolled edge
# and a shared dark welt below the two lips of the seam.
ball = assembly('football')
ivory = finish('Chalk', (.97, .89, .68), .48, .17)
# Reflective panel faces keep their contrast under the dark rafters.
ivory['moppe_unlit'] = True
ink = finish('Midnight', (.009, .021, .038), .42, .24)
welt = finish('Binding', (.05, .023, .014), .82)
ico = bmesh.new()
bmesh.ops.create_icosphere(ico, subdivisions=1, radius=1)
panels = []
for face in ico.faces:
    corners = [v.co for v in face.verts]
    panels.append([a.lerp(b, f) for a, b in zip(corners, corners[1:]+corners[:1])
                   for f in (1/3, 2/3)])
for vertex in ico.verts:
    axis = vertex.co.orthogonal()
    side = vertex.co.cross(axis)
    ring = [vertex.co.lerp(e.other_vert(vertex).co, 1/3) for e in vertex.link_edges]
    panels.append(sorted(ring, key=lambda p: math.atan2(p.dot(side), p.dot(axis))))
for panel in panels:
    n = len(panel)
    centre = sum(panel, Vector()) / n
    rim = [a.lerp(b, f) for a, b in zip(panel, panel[1:]+panel[:1])
           for f in (0, .5)]
    count = len(rim)
    points = [centre.normalized() * .11]
    faces = []
    for scale, radius in ((.55, .11), (.92, .11), (.98, .1092), (1, .106)):
        base = len(points)
        points.extend(centre.lerp(p, scale).normalized()*radius for p in rim)
        for j in range(count):
            a, b = base+j, base+(j+1)%count
            faces.append((0, a, b) if base == 1 else (a-count, a, b, b-count))
    obj = piece(ball, 'Gore', points, faces, ink if n == 5 else ivory)
    obj.data.materials.append(welt)
    for face in obj.data.polygons:
        face.use_smooth = True
        face.material_index = int(face.index >= 3*count)
ico.free()

# Five-lobed, folded Norway maple with recurved tips and a tapering petiole.
leaf = assembly('leaf')
gold = finish('Saffron', (1, .51, .014), .67)
gold['moppe_unlit'] = True
red = finish('Vermilion', (.92, .104, .008), .72)
vein = finish('Sap', (1, .78, .13), .51)
half = [(0, 11), (1.8, 7), (3, 7.5), (2.3, 3.8), (5, 6.2), (5.2, 5),
        (9, 6), (7, 2.8), (8, 2.4), (4, 1), (8.5, .1), (7, -1),
        (8, -3), (4, -3.1), (5, -5), (1.2, -4), (0, -5)]
for sign in (-1, 1):
    points = [(0, -.025, 0)]
    for s in (.54, 1):
        points.extend((sign*x*s*.01, (y*s-2.5*(1-s))*.01,
                       s*s*(.003*x + .009*math.sin(y))) for x, y in half)
    n = len(half)
    faces = [(0, i+1, i) for i in range(1, n)]
    faces += [(i, i+1, i+n+1, i+n) for i in range(1, n)]
    blade = piece(leaf, 'Blade', points, faces if sign == 1 else
                  [f[::-1] for f in faces], gold)
    blade.data.materials.append(red)
    for face in blade.data.polygons:
        face.material_index = int(face.index >= n-1 and face.index % 4 != 0)
    blade.modifiers.new('Paper', 'SOLIDIFY').thickness = .0006
piece(leaf, 'Midrib', [(-.002, -.095, .003), (.002, -.095, .003),
                       (0, .09, .006), (0, -.033, -.003)],
      [(0, 1, 2), (0, 3, 1), (1, 3, 2), (2, 3, 0)], vein)
bpy.ops.wm.save_as_mainfile(filepath=str(Path(__file__).resolve().parents[2]
                                         / 'models/soccer.blend'), compress=True)
