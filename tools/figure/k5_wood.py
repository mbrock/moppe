"""Little Country joinery. Run in Blender, then export_model.py -- k5_wood_model.

Dimensions here are millimetres in Blender axes. The Horizon study sits
beside the original; export measures everything from the assembly empties.
"""
from math import cos, sin, pi
from pathlib import Path
from random import Random

import bpy
import bmesh
import numpy as np
from mathutils import Matrix, Vector

root = Path(__file__).resolve().parents[2]
bpy.ops.wm.read_factory_settings(use_empty=True)
scene = bpy.context.scene
scene.unit_settings.system = 'METRIC'
scene.unit_settings.length_unit = 'MILLIMETERS'
rng = Random(574)


def grain(end):
    """Packed linear RGB: reflectance multiplier / roughness / relief."""
    gen = np.random.default_rng(921 + end)
    w, h = (512, 512) if end else (1536, 512)
    y, x = np.indices((h, w)) / np.array([h, w])[:, None, None]

    def noise(nx, ny, v=y):
        a = gen.normal(size=(ny, nx))
        i, j = (x*nx).astype(int), np.floor(v*ny).astype(int)
        u, t = x*nx-i, v*ny-j
        def row(k):
            return a[k % ny, i]*(1-u) + a[k % ny, (i+1) % nx]*u
        return row(j)*(1-t) + row(j+1)*t

    warp = .009*noise(6, 5) + .003*noise(15, 12) + .001*noise(43, 31)
    if end:
        v = np.hypot(x-.47, y-.54) + warp
        fibre = noise(144, 144)
        rings = v*29 + .7*np.sin(v*31)
    else:
        v = y + warp + .027*noise(3, 4)
        fibre = noise(19, 370, v) + .45*noise(65, 510, v)
        rings = v*35 + .5*noise(4, 10, v)
    late = np.maximum(0, np.cos(2*pi*rings))**4
    pores = gen.normal(size=x.shape)
    tone = .73 + .16*fibre + .09*pores - .34*late + .10*noise(9, 14)
    rough = .68 - .06*fibre + .05*pores + .10*late
    height = .52 + .08*fibre + .05*pores - .12*late
    image = bpy.data.images.new('Crosscut' if end else 'Rift sawn', w, h)
    image.colorspace_settings.name = 'Non-Color'
    pixels = np.stack((tone, rough, height, np.ones_like(x)), axis=-1)
    image.pixels.foreach_set(np.clip(pixels, 0, 1).astype('f').ravel())
    image.pack()
    return image


tiles = [grain(False), grain(True)]


def paint(name, rgb, cut=None, metal=False):
    mat = bpy.data.materials.new(name)
    mat['moppe_surface'] = 'metal' if metal else 'wood'
    mat.diffuse_color = (*rgb, 1)
    mat.use_nodes = True
    tree = mat.node_tree
    shader = tree.nodes['Principled BSDF']
    shader.inputs['Base Color'].default_value = mat.diffuse_color
    shader.inputs['Metallic'].default_value = .83 if metal else 0
    shader.inputs['Roughness'].default_value = .38 if metal else .69
    if cut is not None:
        def node(kind, x, y):
            n = tree.nodes.new('ShaderNode'+kind)
            n.location = (x, y)
            return n
        tex = node('TexImage', -1150, 200)
        tex.image = tiles[cut]
        channels = node('SeparateColor', -820, 200)
        scale = node('VectorMath', -550, 370)
        scale.operation = 'SCALE'
        scale.inputs[0].default_value = Vector(rgb) / .73
        bump = node('Bump', -550, -40)
        bump.inputs['Distance'].default_value = .00094
        link = tree.links.new
        link(tex.outputs[0], channels.inputs[0])
        link(channels.outputs[0], scale.inputs['Scale'])
        link(scale.outputs[0], shader.inputs['Base Color'])
        link(channels.outputs[1], shader.inputs['Roughness'])
        link(channels.outputs[2], bump.inputs['Height'])
        link(bump.outputs[0], shader.inputs['Normal'])
    return mat


cedar = [paint('Heartwood', (.26, .091, .019), 0),
         paint('Cedar', (.38, .157, .036), 0),
         paint('Oiled', (.205, .068, .015), 0)]
drift = [paint('Bleached', (.43, .291, .165), 0),
         paint('Salt grey', (.169, .118, .089), 0),
         paint('Hickory', (.33, .163, .067), 0)]
ends = [paint('Cut cedar', (.315, .119, .039), 1),
        paint('Cut driftwood', (.221, .122, .064), 1)]
check = [paint('Chalk', (.92, .82, .64), 0),
         paint('Lampblack', (.029, .021, .019), 0)]
iron = paint('Forged iron', (.146, .114, .088), metal=True)
oxide = paint('Oxidised rim', (.058, .034, .023), metal=True)
crack = paint('Checks', (.048, .018, .008))
knot = paint('Knot', (.174, .065, .025))
sun = paint('Raised fibre', (.639, .374, .18))


def assembly(name, at=(0, 0, 0)):
    obj = bpy.data.objects.new(name + ('_far' if far else ''), None)
    obj['moppe_mesh'] = obj.name
    obj.empty_display_size = .025
    obj.location = Vector(at)*.001 + Vector((2.4*far, 0, 0))
    group.objects.link(obj)
    return obj


def mesh(name, verts, faces, mat):
    data = bpy.data.meshes.new(name)
    data.from_pydata([Vector(v)*.001 for v in verts], [], faces)
    data.materials.append(mat)
    obj = bpy.data.objects.new(name, data)
    group.objects.link(obj)
    obj.parent = part
    return obj


def wear(data, axis, size):
    # Keep the riding plane flat. Erode the outline, especially the ends.
    bm = bmesh.new()
    bm.from_mesh(data)
    for dim in (axis, 1-axis):
        edges = [e for e in bm.edges if abs((e.verts[0].co-e.verts[1].co)[dim])
                 > size[dim]*.0009]
        bmesh.ops.subdivide_edges(bm, edges=edges, cuts=8 if dim == axis else 4,
                                  use_grid_fill=True)
    for vert in bm.verts:
        for dim in (axis, 1-axis):
            x = vert.co[dim]
            if abs(x) > size[dim]*.00049:
                loss = rng.uniform(.1, 3 if dim == axis else 1.25)
                vert.co[dim] -= (.001 if x > 0 else -.001)*loss
    bm.to_mesh(data)
    bm.free()


def split(obj, size, axis):
    # A tapered chisel cut opens through the end and catches real light.
    sign = rng.choice((-1, 1))
    reach = size[axis]/2
    width = 1.6 if size[2] > 20 else .74
    start = rng.uniform(-.32, .32)*reach
    off = rng.uniform(-.22, .22)*size[1-axis]
    verts = []
    for x, scale in ((start, .03), (reach+3, 1)):
        for y, z in ((-width, 1), (width, 1), (0, -width*4)):
            p = [0, 0, size[2]/2+z]
            p[axis], p[1-axis] = sign*x, off+scale*(y+width)
            verts.append(p)
    faces = [(0, 1, 2), (5, 4, 3), (0, 3, 4, 1), (1, 4, 5, 2), (2, 5, 3, 0)]
    if sign == (1 if axis else -1):
        faces = [f[::-1] for f in faces]
    tool = mesh('Wedge', verts, faces, crack)
    tool.location = obj.location
    obj.data.materials.append(crack)
    mod = obj.modifiers.new('Drying split', 'BOOLEAN')
    mod.operation = 'DIFFERENCE'
    mod.material_mode = 'TRANSFER'
    mod.object = tool
    with bpy.context.temp_override(object=obj):
        bpy.ops.object.modifier_apply(modifier=mod.name)
    bpy.data.objects.remove(tool, do_unlink=True)


def board(at, size, mat, bevel, axis=0, taper=False):
    verts = [(i*size[0]/2, j*size[1]/2, k*size[2]/2)
             for k in (-1, 1) for j in (-1, 1) for i in (-1, 1)]
    faces = [(0, 2, 3, 1), (4, 5, 7, 6), (0, 1, 5, 4),
             (3, 2, 6, 7), (2, 0, 4, 6), (1, 3, 7, 5)]
    obj = mesh(mat.name, verts, faces, mat)
    obj.location = Vector(at)*.001
    data = obj.data
    uv = data.uv_layers.new(name='Saw cut')
    data.materials.append(ends[mat in drift])
    for face in data.polygons:
        normal = max(range(3), key=lambda i: abs(face.normal[i]))
        a, b = sorted((i for i in range(3) if i != normal),
                      key=lambda i: i != axis)
        end = normal == axis and mat not in check
        face.material_index = int(end)
        offset = .5 if end else rng.random()
        for loop in face.loop_indices:
            v = verts[data.loops[loop].vertex_index]
            uv.data[loop].uv = (offset + v[a]/size[a], .5 + v[b]/size[b])
    if not far and mat in drift:
        wear(data, axis, size)
    if taper:
        # Local +Z in the game is the outside of the turn.
        for v in data.vertices:
            v.co.x *= 1 - v.co.y/.755
    if not far:
        mod = obj.modifiers.new('Eased edges', 'BEVEL')
        mod.angle_limit = .82
        mod.width = bevel*.001
        mod.segments = 3 if bevel > 2 else 2
        mod.harden_normals = True
        if mat in drift or size[2] == 26:
            with bpy.context.temp_override(object=obj):
                bpy.ops.object.modifier_apply(modifier=mod.name)
            split(obj, size, axis if mat in drift else rng.randrange(2))
        obj.modifiers.new('Planed faces', 'WEIGHTED_NORMAL')
    return obj


def nail(at, radius, normal):
    if far:
        return
    turn = Vector((0, 0, 1)).rotation_difference(Vector(normal))
    verts, faces = [], []
    for width, height in ((1.22, -.09), (1.16, .13), (.94, .19),
                          (.89, .43), (.58, .69), (.23, .75)):
        for i in range(10):
            a = i*pi/5
            r = width*rng.uniform(.945, 1.045)
            v = Vector((cos(a)*r, sin(a)*r, height))*radius
            verts.append(Vector(at) + turn @ v)
    for i in range(50):
        j = i+1 if i % 10 != 9 else i-9
        faces.append((i, j, j+10, i+10))
    faces.append(tuple(range(50, 60)))
    obj = mesh('Clout', verts, faces, iron)
    obj.data.materials.append(oxide)
    for face in obj.data.polygons:
        face.material_index = int(face.index < 20)


def marks(at, along, across, length, width, cap=False):
    """Tapered slivers and broken rings survive the flat-paint export."""
    if far:
        return
    u, v = Vector(along), Vector(across)
    n = u.cross(v)
    verts, faces, colours = [], [], []

    def stroke(points, thick, color):
        start = len(verts)
        for i, (x, y) in enumerate(points):
            a, b = points[max(0, i-1)], points[min(i+1, len(points)-1)]
            side = ((a[1]-b[1])*u + (b[0]-a[0])*v).normalized()
            r = thick*(.04 + sin(pi*i/(len(points)-1)))*rng.uniform(.6, 1)
            p = Vector(at) + x*u + y*v + (.06 + .03*color)*n
            verts.extend([p-side*r, p+side*r])
            if i:
                k = start + 2*i
                faces.append((k-2, k, k+1, k-1))
                colours.append(color)

    if cap:
        for i in range(3):
            angle = rng.uniform(-.55, .55) + i*pi/2
            stroke([(r*cos(angle)+rng.uniform(-1, 1), r*sin(angle))
                    for r in range(rng.randint(2, 18), 34, 3)], .86, 0)
        cx, cy, size = -2, 2, 30
    else:
        cx = length*rng.uniform(-.27, .27)
        cy, size = width*rng.uniform(-.18, .18), width*rng.uniform(.09, .153)
        for i in range(15):
            x = rng.uniform(-.44, .17)*length
            y = rng.uniform(-.34, .34)*width
            span = rng.uniform(.06, .30)*length
            path = []
            for j in range(9):
                t = x + span*j/8
                d = ((t-cx)/(size*3))**2 + ((y-cy)/(size*1.6))**2
                bend = (1 if y > cy else -1)*size/(1+d)
                path.append((t, y + bend + rng.uniform(-.15, .15)))
            stroke(path, width*rng.uniform(.002, .009), i % 3)
    for i in range(2 if cap else (0 if part.name == 'deck_1' else 3)):
        points = []
        for j in range(21):
            a = j*pi/10
            r = size*(.28+.31*i)*rng.uniform(.83, 1.15)
            points.append((cx + r*cos(a)*(1 if cap else 1.74),
                           cy+r*(sin(a)+.18*cos(a))))
        stroke(points, size*(.014 if cap else (.23, .07, .11, .046)[i]),
               1 if cap or i % 2 else 0)
    obj = mesh('Seasoning', verts, faces, crack)
    obj.data.materials.append(knot)
    obj.data.materials.append(sun)
    for face, color in zip(obj.data.polygons, colours):
        face.material_index = color


def rim(side, short):
    # Outside faces stay flush with the old 2140 x 1900 skirt.
    step = (1820 if short else 2060)/3
    for i in range(3):
        x = (i-1)*step
        courses = ((-94, 264), (58, 40), (97, 38), (145.5, 59))
        for j, (z, h) in enumerate(courses):
            board((x, 0, z), (step-80, 80, h), cedar[(i+j) % 3],
                  rng.uniform(2.6, 4.4))
        marks((x, 0, 175), (1, 0, 0), (0, 1, 0), step-84, 74)
        for s in (-1, 1):
            marks((x, s*40, 146), (-s, 0, 0), (0, 0, 1), step-84, 60)
            for sign in (-1, 1):
                nail((x+sign*(step/2-64), s*40, 146), 5, (0, s, 0))
    for i in (range(1, 3) if short else range(4)):
        x = (i-1.5)*step
        board((x, 0, -29), (80, 80, 394), cedar[1], 4, 2)
        board((x, 0, 181), (80, 80, 26), cedar[0], 5, 2)
        marks((x, 0, 194), (1, 0, 0), (0, 1, 0), 80, 80, True)
        for s in (-1, 1):
            for z in (111, 149):
                nail((x, s*40, z), 8, (0, s, 0))
    turn = Matrix.Rotation(pi/2 if short else 0, 3, 'Z')
    offset = Vector((1.03*side, 0, 0) if short else (0, -.91*side, 0))
    for obj in part.children:
        obj.location = offset + turn @ obj.location
        obj.rotation_euler = turn.to_euler()


for far in (False, True):
    group = bpy.data.collections.new('Horizon' if far else 'Joinery')
    scene.collection.children.link(group)
    for short, axis in enumerate('zx'):
        for side, suffix in ((-1, 'neg'), (1, 'pos')):
            part = assembly(f'rim_{axis}_{suffix}')
            rim(side, short)
    for i, mat in enumerate(drift):
        length = 159+6*i
        part = assembly(f'deck_{i}', ((i-1)*40, 0, 180))
        board((0, 0, -5), (38, length, 10), mat, 1.65, 1, True)
        marks((0, 0, 0), (0, 1, 0), (-1, 0, 0), length, 36)
        for s in (-1, 1):
            board((0, s*59, -14.5), (40, 11, 9), cedar[2], 1, 0, True)
            nail((0, s*59, 0), 2.3, (0, 0, 1))
        part = assembly(f'stock_{i}', (190+i*3, 0, 180+10*i))
        board((0, 0, 0), (155, 36, 9), mat, 1.4)
        marks((0, 0, 4.5), (1, 0, 0), (0, 1, 0), 155, 36)
    part = assembly('finish_strip', (-136, 0, 180))
    for i in range(10):
        for j in range(2):
            board((15*j, 68-15*i, 1), (15, 15, 2), check[(i+j) % 2], .29, 1)

bpy.context.preferences.filepaths.save_version = 0
bpy.ops.wm.save_as_mainfile(filepath=str(root/'models/k5_wood.blend'),
                            compress=True)
