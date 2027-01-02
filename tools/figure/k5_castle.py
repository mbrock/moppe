"""Little Country. Author in mm, save in metres, road along X.

nix run .#blender -- -b -P tools/figure/k5_castle.py
nix run .#blender -- -b models/k5_castle.blend -P tools/figure/export_model.py -- k5_castle_model
clang-format -i moppe/game/k5_castle_model.hh
"""

from math import cos, sin, pi, tau
from pathlib import Path
from random import Random

import bmesh
import bpy
from mathutils import Matrix, Vector, noise
from mathutils.bvhtree import BVHTree

bpy.ops.wm.read_factory_settings(use_empty=True)
scene = bpy.context.scene
noise.seed_set(175)
rand = Random(175)
vary = rand.uniform


def material(name, color, roughness, sand=False):
    mat = bpy.data.materials.new(name)
    mat.diffuse_color = (*color, 1)
    mat.use_nodes = True
    nodes = mat.node_tree.nodes
    link = mat.node_tree.links.new
    bsdf = nodes.get('Principled BSDF')
    bsdf.inputs['Base Color'].default_value = mat.diffuse_color
    bsdf.inputs['Roughness'].default_value = roughness
    if sand:
        # The Little Country atlas puts wet sand in the timber slot.
        mat['moppe_surface'] = 'wood'
        tex = nodes.new('ShaderNodeTexNoise')
        tex.location = (-850, 260)
        tex.inputs['Scale'].default_value = 1650
        tex.inputs['Detail'].default_value = 2
        coord = nodes.new('ShaderNodeTexCoord')
        coord.location = (-1100, 260)
        link(coord.outputs['Object'], tex.inputs[0])
        ramp = nodes.new('ShaderNodeValToRGB')
        ramp.location = (-590, 400)
        for e, pos, gain in zip(ramp.color_ramp.elements, (.32, .68), (.35, 1.8)):
            e.position = pos
            e.color = (*(c * gain for c in color), 1)
        link(tex.outputs['Fac'], ramp.inputs[0])
        link(ramp.outputs[0], bsdf.inputs['Base Color'])
        bump = nodes.new('ShaderNodeBump')
        bump.location = (-560, -60)
        bump.inputs['Distance'].default_value = .00024
        link(tex.outputs['Fac'], bump.inputs['Height'])
        link(bump.outputs[0], bsdf.inputs['Normal'])
    return mat


paints = [material('Tide line', (.38, .176, .063), .39, True),
          material('Packed sand', (.53, .283, .106), .56, True),
          material('Sunlit crust', (.63, .364, .147), .67, True),
          material('Porcelain', (.97, .74, .46), .29),
          material('Coral', (.79, .296, .13), .32),
          material('Basalt', (.075, .062, .059), .24),
          material('Flint', (.20, .16, .143), .27)]


def obj(name, bm=None):
    mesh = None
    if bm is not None:
        mesh = bpy.data.meshes.new(name)
        bm.to_mesh(mesh)
        for mat in paints:
            mesh.materials.append(mat)
    ob = bpy.data.objects.new(name, mesh)
    scene.collection.objects.link(ob)
    bpy.context.view_layer.objects.active = ob
    return ob


def lump(bm, center, radii, paint=0, angle=0):
    transform = (Matrix.Translation(center) @ Matrix.Rotation(angle, 4, 'Z')
                 @ Matrix.Diagonal((*radii, 1)))
    vs = bmesh.ops.create_icosphere(bm, subdivisions=2, radius=1,
                                    matrix=transform)['verts']
    for v in vs:
        for f in v.link_faces:
            f.material_index = paint
            f.smooth = True


def solid(bm, rings):
    rows = [[bm.verts.new(p) for p in ring] for ring in rings]
    bm.faces.new(rows[0][::-1])
    for a, b in zip(rows, rows[1:]):
        for i in range(len(a)):
            bm.faces.new((a[i-1], a[i], b[i], b[i-1]))
    bm.faces.new(rows[-1])


def block(bm, center, size, angle=0):
    matrix = (Matrix.Translation(center) @ Matrix.Rotation(angle, 4, 'Z')
              @ Matrix.Diagonal((*size, 1)))
    bmesh.ops.create_cube(bm, size=1, matrix=matrix)


def fortress():
    sand = bmesh.new()
    cuts = bmesh.new()
    # A pressed arch, flaring out where the bucket mould lifted away.
    arch = [(-94, -5), (-58, -5)]
    arch += [(-58*cos(i*pi/32), 74 + 35*sin(i*pi/32)) for i in range(33)]
    arch += [(58, -5), (94, -5), (94, 123), (-94, 123)]
    solid(sand, [[(x, y, z) for y, z in arch] for x in (-75, 75)])
    scoop = Random(73).uniform
    for s in (-1, 1):
        for i in range(-3, 4):
            lump(sand, (i*18, s*57, 0), (15, scoop(4, 12), scoop(6, 20)))
            for j in range(3):
                lump(cuts, (i*18+scoop(-2, 2), s*54, 24+j*21+scoop(-3, 3)),
                     (scoop(5, 8), scoop(5, 10), scoop(5, 8)))
        for i in range(41):
            a = i*pi/40
            lump(sand, (s*74, 59*cos(a), 74+37*sin(a)),
                 (scoop(2, 5), scoop(3, 6), scoop(3, 5)))
        block(sand, (s*68, 0, 128), (17, 169, 19))
        block(sand, (0, s*94, 68), (138, 22, 146))
        for i in range(-2, 3):
            block(sand, (s*68, i*26, 141), (17, vary(12, 17), vary(16, 23)))
        for i in range(-1, 2):
            block(sand, (i*28, s*95, 145), (16, 20, vary(16, 25)))
        for i in range(-3, 4):
            lump(sand, (i*12, s*103, 0), (18, vary(11, 20), vary(19, 57)))
        for t in (-1, 1):
            x, y = 66*s, 92*t
            h = 170 if (s, t) == (1, 1) else vary(157, 171)
            profile = [(-5, 40), (14, 34), (49, 30), (h-12, 24),
                       (h-8, 28), (h+3, 27), (h+3, 18), (h-3, 17)]
            solid(sand, [[(x+r*cos(i*tau/48), y+r*sin(i*tau/48), z)
                          for i in range(48)] for z, r in profile])
            for i in range(7):
                a = i*tau/7 + .16*s
                block(sand, (x+22*cos(a), y+22*sin(a), h+7),
                      (11, vary(11, 15), vary(18, 25)), a)
            for dx, dy in ((s, 0), (0, t)):
                block(cuts, (x+23*dx, y+23*dy, h-34),
                      (22, 6, 21) if dx else (6, 22, 21))
            for i in range(13):
                a = vary(-.4, 1.95)
                dx, dy = s*cos(a), t*sin(a)
                length = vary(18, 62)
                for k in range(5):
                    d = 39 - k*2.9
                    r = 9-k*1.3
                    lump(sand, (x+d*dx, y+d*dy, k*length/5),
                         (r, r, length*.21))
            # Successive handfuls run down the previous drip's shoulders.
            a = vary(-.2, 1.7)
            height = {(-1, -1): 5, (-1, 1): 9, (1, 1): 3, (1, -1): 8}[s, t]
            for j in range(-2, 3):
                u = x+s*22*cos(a+j*.31)
                v = y+t*22*sin(a+j*.31)
                z = h
                for k in range(max(2, height-abs(j)*3)):
                    r = vary(5.2, 7.2) - k*.32
                    lump(sand, (u, v, z), (r, r, r))
                    for n in range(4):
                        b = vary(0, tau)
                        bead = vary(2.2, 3.4)
                        lump(sand, (u+r*cos(b), v+r*sin(b), z+vary(-2, 2)),
                             (bead, bead, bead))
                    z += r*1.18
                    u += vary(-1.6, 1.6)
                    v += vary(-1.6, 1.6)
    ob = obj('Bucket mould', sand)
    sand.free()
    ob.data.remesh_voxel_size = 1.22
    bpy.ops.object.voxel_remesh()
    cutter = obj('Slots', cuts)
    cuts.free()
    bpy.context.view_layer.objects.active = ob
    cut = ob.modifiers.new('Carve', 'BOOLEAN')
    cut.object = cutter
    cut.solver = 'FLOAT'
    bpy.ops.object.modifier_apply(modifier=cut.name)
    bpy.data.objects.remove(cutter, do_unlink=True)
    bpy.ops.object.voxel_remesh()
    smooth = ob.modifiers.new('Soften edges', 'SMOOTH')
    smooth.factor = .85
    smooth.iterations = 4
    bpy.ops.object.modifier_apply(modifier=smooth.name)
    for v in ob.data.vertices:
        p = v.co.copy()
        v.co += noise.noise_vector(p*.055)*1.8 + noise.noise_vector(p*.32)*.63
        # Flatten the buried halves of the slumps against the road bed.
        if v.co.z < -1:
            v.co.z = -1 + (v.co.z+1)*.05
    return ob


def shell(bm, center, size, tilt, side, steps, half):
    # Nine flutes, salmon growth rings, convex fan from hinge to scalloped lip.
    prev = []
    for j, r in enumerate((.07, .44, .52, .74, .84, 1)):
        row = []
        for i in range(steps//2 if half > 0 else 0,
                       (steps//2 if half < 0 else steps)+1):
            a = (i/steps-.5)*1.98 + tilt
            rib = .5-.5*cos(tau*9*i/steps)
            d = size*r*(1+.046*rib)
            depth = size*(.22*sin(2.85*r) + .095*rib*r)*cos(a-tilt)
            row.append(bm.verts.new(center + Vector((side*depth, d*sin(a), d*cos(a)))))
            if len(row) > 1 and j:
                k = len(row)-1
                quad = (prev[k-1], prev[k], row[k], row[k-1])
                face = bm.faces.new(quad if side > 0 else quad[::-1])
                face.material_index = 4 if j in (2, 4) else 3
                face.smooth = True
        prev = row


def decorate(bm, bvh, side, lod):
    for s in (-1, 1):
        for y in (0, side*25):
            shell(bm, Vector((s*75.6, y, 112 if not y else 109)),
                  20 if not y else 15, y*.018, s, 36 if not lod else 10,
                  0 if y else side)
        if lod == 2:
            continue
        for i, (y, z) in enumerate(((63, 20), (62, 44), (62, 69), (57, 91),
                                    (45, 106), (24, 128), (8, 134))):
            p = bvh.ray_cast((130*s, side*y, z), (-s, 0, 0))[0]
            lump(bm, p, (2.3, vary(3, 5.6), vary(2, 3.6)), 5 if i % 2 else 3)
        if not lod:
            for _ in range(12):
                x = s*vary(72, 109)
                y = side*vary(42, 83)
                r = vary(1.2, 3.6)
                lump(bm, (x, y, .3), (r, .74*r, .61*r),
                     rand.choice((3, 5, 6)), vary(0, pi))


castle = fortress()
for lod, (suffix, budget) in enumerate((('', 31000), ('_mid', 8500), ('_far', 2300))):
    reduce = castle.modifiers.new('Erosion', 'DECIMATE')
    reduce.ratio = budget / len(castle.data.loop_triangles)
    bpy.ops.object.modifier_apply(modifier=reduce.name)
    for side, name in ((1, 'back'), (-1, 'front')):
        root = obj(name+suffix)
        root['moppe_mesh'] = root.name
        root.location.x = .35*lod
        root.empty_display_size = .02
        bm = bmesh.new()
        bm.from_mesh(castle.data)
        bvh = BVHTree.FromBMesh(bm)
        seam = bmesh.ops.bisect_plane(bm, geom=[*bm.verts, *bm.edges, *bm.faces],
                                      plane_co=(0, 0, 0), plane_no=(0, side, 0),
                                      clear_inner=True, dist=.0001)
        edges = [e for e in seam['geom_cut'] if isinstance(e, bmesh.types.BMEdge)]
        bmesh.ops.holes_fill(bm, edges=edges)
        for f in bm.faces:
            p = f.calc_center_median()
            z = p.z + noise.noise(p*.053)*15
            f.material_index = 0 if z < 16 else 2 if z > 138 else 1
            f.smooth = True
        decorate(bm, bvh, side, lod)
        bmesh.ops.scale(bm, vec=(.001,)*3, verts=list(bm.verts))
        obj('Ramparts ' + root.name, bm).parent = root
        bm.free()
    bpy.context.view_layer.objects.active = castle
bpy.data.objects.remove(castle, do_unlink=True)
mast = obj('mast')
mast['moppe_point'] = 'mast'
mast.location = (.062, .088, .165)
mast.empty_display_size = .01
bpy.context.preferences.filepaths.save_version = 0
bpy.ops.wm.save_as_mainfile(filepath=str(Path(__file__).resolve().parents[2] /
                                        'models/k5_castle.blend'), compress=True)
