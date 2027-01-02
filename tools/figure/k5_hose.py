"""nix run .#blender -- -b -t 12 -P tools/figure/k5_hose.py
Then export_model.py -- k5_hose_model on models/k5_hose.blend.
All dimensions below in mm. Blender -Y is the stream direction.
"""
from math import cos, sin, pi, tau
from pathlib import Path
from random import Random

import bpy
from mathutils import Vector

ROOT = Path(__file__).resolve().parents[2]
bpy.ops.wm.read_factory_settings(use_empty=True)
scene = bpy.context.scene
scene.unit_settings.length_unit = 'MILLIMETERS'


def finish(name, color, rough, metal=0, coat=0, water=False):
    mat = bpy.data.materials.new(name)
    mat.use_nodes = True
    mat.diffuse_color = (*color, 1)
    mat['moppe_named_paint'] = True
    if metal:
        mat['moppe_surface'] = 'metal'
    tree = mat.node_tree
    bsdf = tree.nodes.get('Principled BSDF')
    inputs = bsdf.inputs
    inputs['Base Color'].default_value = mat.diffuse_color
    inputs['Metallic'].default_value = metal
    inputs['Roughness'].default_value = rough
    inputs['Coat Weight'].default_value = coat
    if water:
        inputs['Transmission Weight'].default_value = .96
        inputs['IOR'].default_value = 1.333
        return mat

    # Object-space PBR textures stay in the blend, including on cut edges.
    def node(kind, x, y):
        n = tree.nodes.new('ShaderNode' + kind)
        n.location = x, y
        return n

    link = tree.links.new
    coord = node('TexCoord', -1350, 0).outputs['Object']
    noise = node('TexNoise', -1070, 320)
    noise.inputs['Scale'].default_value = 430 if metal else 1100
    noise.inputs['Detail'].default_value = 6
    noise.inputs['Roughness'].default_value = .78
    link(coord, noise.inputs[0])
    tint = node('ValToRGB', -730, 410)
    low, high = tint.color_ramp.elements
    low.position, high.position = .32, .65
    low.color = (*(c * (.23 if metal else .54) for c in color), 1)
    high.color = (*(min(1, c * 1.4) for c in color), 1)
    link(noise.outputs[0], tint.inputs[0])
    link(tint.outputs[0], inputs['Base Color'])
    gloss = node('MapRange', -430, 0)
    variation = .42 if metal else .14
    gloss.inputs['To Min'].default_value = rough + variation
    gloss.inputs['To Max'].default_value = max(.06, rough - variation)
    link(noise.outputs[0], gloss.inputs[0])
    link(gloss.outputs[0], inputs['Roughness'])
    scale = node('VectorMath', -1110, -220)
    scale.operation = 'MULTIPLY'
    scale.inputs[1].default_value = (1, 16, 2) if metal else (6, 6, 6)
    link(coord, scale.inputs[0])
    grain = node('TexNoise', -840, -180)
    grain.inputs['Scale'].default_value = 990
    link(scale.outputs[0], grain.inputs[0])
    bump = node('Bump', -410, -310)
    bump.inputs['Distance'].default_value = .00013 if metal else .000055
    bump.inputs['Strength'].default_value = .48
    link(grain.outputs[0], bump.inputs['Height'])
    link(bump.outputs[0], inputs['Normal'])
    return mat


brass = finish('brass', (.55, .36, .12), .33, .91)
bright = finish('burnished', (.80, .60, .27), .23, .97)
old = finish('tarnish', (.20, .125, .045), .49, .73)
patina = finish('verdigris', (.042, .142, .095), .61, .26)
rubber = finish('boot', (.017, .018, .021), .73)
black = finish('washer', (.009, .011, .012), .38)
green = finish('moss', (.022, .085, .035), .36, coat=.27)
groove = finish('groove', (.010, .040, .018), .43, coat=.19)
gold = finish('tracer', (.96, .62, .055), .37, coat=.22)
dew = finish('dew', (.84, .94, .99), .047, water=True)


def mesh(name, points, faces, paints, smooth=True):
    data = bpy.data.meshes.new(name)
    data.from_pydata([Vector(p) * .001 for p in points], [], faces)
    slots = list(dict.fromkeys(paints))
    for mat in slots:
        data.materials.append(mat)
    for poly, paint in zip(data.polygons, paints, strict=True):
        poly.material_index = slots.index(paint)
        poly.use_smooth = smooth
    obj = bpy.data.objects.new(name, data)
    collection.objects.link(obj)
    obj.parent = assembly
    return obj


def radial(a, z, r):
    return Vector((r*cos(a), -z, r*sin(a)))


def strip(name, rows, paints):
    n = len(rows[0])
    faces = []
    for j in range(len(rows)-1):
        for i in range(n):
            a, b = j*n+i, j*n+(i+1) % n
            faces.append((a, b, b+n, a+n))
    mesh(name, [v for row in rows for v in row], faces, paints)


def turn(name, profile, mat, hexagon=False):
    rows, paints = [], []
    for z, r, *edge in profile:
        row = []
        for i in range(count):
            a = tau*i/count
            if hexagon:
                # Closely spaced samples either side of each wrench corner.
                side, k = divmod(i, count//6)
                t = k/(count//6)
                a = (side + (1-cos(pi*t))/2)*pi/3
                radius = r*cos(pi/6)/cos(a - (side+.5)*pi/3)
            else:
                radius = r
            if mat == rubber and abs(sin(2*a+.85)) < .27:
                radius = max(radius, 14.4+(z+52)*.09)
            row.append(radial(a, z, radius))
        if rows:
            paints.extend([edge[0] if edge else mat]*count)
        rows.append(row)
    strip(name, rows, paints)


def fitting():
    turn('Turned barrel and rolled lip', [(-15, 16), (9, 16),
         (10, 15.8, old), (24.8, 15.8), (25.3, 16.6), (26.5, 16.6),
         (27, 16.1, bright), (27, 13.2), (26.6, 12.9, bright),
         (20, 12.9, old), (20, 10, black)], brass)
    turn('Recessed gasket and dark bore', [(21, 13.1), (25.7, 13.1),
         (26.1, 12.6), (26.1, 11.1), (25.6, 10.5), (22, 10.5),
         (20, 10), (-28, 10), (-28, .01)], black)
    turn('Spanner flats', [(.1, 18), (.3, 20.6, old), (1.5, 22, bright),
         (2, 22), (7, 22), (7.5, 22), (8.7, 20.6, bright), (9, 15.8)],
         brass, True)
    turn('Compression collar', [(-22, 14), (-22, 18), (-21.5, 19, bright),
         (-20, 19), (-19.6, 18.7, old), (-19.3, 19.6, bright),
         (-18.8, 19.6), (-18.5, 19), (-1.8, 19, patina if not lod else old),
         (-1.4, 19.6), (-.7, 19.6, bright), (0, 18), (.4, 17, old)], brass)
    turn('Lock seal', [(-24, 15), (-23.5, 17.2), (-22, 17.2),
         (-21.6, 16)], black)
    profile = [(-53, 12), (-52, 14)]
    for i in range(5):
        z, r = -52 + i*5.76, 14.6 + i*.62
        profile.extend([(z+.5, r), (z+3.5, r), (z+4.1, r-2.5),
                        (z+5.3, r-2.5, black)])
    turn('Flexible strain relief', profile if lod < 2 else
         [(-53, 13), (-50, 14.6), (-23, 17)], rubber)
    if lod == 2:
        return
    # One continuous six-turn crest, feathered into the cut at both ends.
    rows, paints = [], []
    for i in range(count*6+1):
        a = tau*i/count
        z = 10.9 + 2.1*i/count
        f = min(1, i*3/count, (count*6-i)*3/count)
        rows.append([radial(a, z+dz, 15.65+f*h) for dz, h in
                     [(-.98, 0), (-.24, 1.55), (.2, 1.55), (.98, 0)]])
        if i:
            paints.extend((old, bright, brass))
    faces = [(i, i+4, i+5, i+1) for i in range(4*(len(rows)-1)) if i%4 != 3]
    mesh('Continuous male thread', [v for row in rows for v in row],
         faces, paints, False)
    if lod:
        return
    verts, faces, paints = [], [], []
    for j in range(13):
        for i in range(56):
            a, z = tau*(i+.5*(j%2))/56, -17.65 + j*1.25
            base = len(verts)
            for s, r in [(1, 18.95), (.69, 19.34)]:
                for da, dz in [(1, 0), (0, 1), (-1, 0), (0, -1)]:
                    verts.append(radial(a+da*pi/56*s, z+dz*1.25*s, r))
            verts.append(radial(a, z, 19.69))
            oxidized = sin(4*a+j*.26) + cos(7*a-j*.41) + j*.1 > .48
            for k in range(4):
                m = base+k
                n = base+(k+1)%4
                faces.append((m, n, n+4, m+4))
                paints.append(patina if oxidized else old)
                faces.append((m+4, n+4, base+8))
                paints.append(bright if rng.random() < .35 else brass)
    mesh('Cross cut knurl', verts, faces, paints, False)


# Depth is measured back from station 18. Follow the inside of the arc
# until past the finish, then descend from the 92 mm sand to the lawn.
route = [Vector(p) for p in [
    (0, 45, 0), (0, 77, -5), (8, 127, -32), (41, 184, -71),
    (96, 227, -76), (201, 265, -76), (323, 301, -76),
    (432, 384, -76), (500, 509, -76), (574, 609, -76),
    (680, 652, -76), (748, 655, -105), (836, 647, -168),
    (1035, 589, -169), (1260, 639, -210)]]


def hose():
    path = [route[0]]
    for i, b in enumerate(route[:-1]):
        a, c, d = route[max(0, i-1)], route[i+1], route[min(i+2, len(route)-1)]
        for j in range(1, 33):
            t = j/32
            path.append(b + ((c-a)*t + (2*a-5*b+4*c-d)*t*t +
                             (3*(b-c)+d-a)*t**3)/2)
    rows, paints = [], []
    distance = next_sample = 0
    n = [24, 12, 8][lod]
    side = Vector((1, 0, 0))
    for a, b in zip(path, path[1:]):
        tangent = (b-a).normalized()
        up = side.cross(tangent).normalized()
        side = tangent.cross(up)
        end = distance + (b-a).length
        while next_sample <= end:
            center = a + tangent*(next_sample-distance)
            rib = not lod and next_sample < 410
            phase = len(rows)%4
            r = [11.78, 12.14, 12.14, 11.78][phase] if rib else 11.94
            twist = -.66 + .18*sin(next_sample*.009)
            row = []
            for i in range(n):
                angle = twist - tau*i/n
                tracer_edge = i in (n//2, n//2-1, 0, n-1) and not lod
                if tracer_edge and i % (n//2):
                    angle += .10 - tau/n
                outward = side*cos(angle) + up*sin(angle)
                row.append(center + (12.05 if tracer_edge else r)*outward)
                if rows:
                    stripe = i == n//2-1 or i == n-1
                    paints.append(gold if stripe and not lod else
                                  groove if rib and phase == 0 else green)
            if not lod and next_sample < 130 and rng.random() < .52:
                angle = rng.uniform(.7, 3.8)
                normal = side*cos(angle) + up*sin(angle)
                bead(center + normal*r, normal, rng.uniform(.2, .95))
            rows.append(row)
            next_sample += .8 if rib else [8, 13, 25][lod]
        distance = end
    strip('Reinforced hose', rows, paints)


def bead(at, normal, size):
    bpy.ops.mesh.primitive_ico_sphere_add(subdivisions=2, radius=size*.001,
                                         location=at*.001)
    obj = bpy.context.object
    obj.name = 'Dew'
    obj.parent = assembly
    obj.rotation_euler = normal.to_track_quat('Z', 'Y').to_euler()
    obj.scale = (1, 1.12, .79)
    obj.data.materials.append(dew)
    for poly in obj.data.polygons:
        poly.use_smooth = True


for lod, name in enumerate(['body', 'body_mid', 'body_far']):
    rng = Random(65)
    collection = bpy.data.collections.new(name)
    scene.collection.children.link(collection)
    assembly = bpy.data.objects.new(name, None)
    assembly['moppe_mesh'] = name
    assembly.empty_display_size = .004
    collection.objects.link(assembly)
    assembly.location.x = lod*1.45
    count = [72, 30, 12][lod]
    fitting()
    hose()
    if not lod:
        for j in range(62):
            a = rng.uniform(.32, 3.84)
            rib = rng.randrange(5)
            z = -52 + rib*5.76 + rng.uniform(.7, 3.3)
            r = 14.6 + .62*rib
            bead(radial(a, z, r), radial(a, 0, 1), .22+rng.random()**3*.89)
        for j in range(25):
            a = rng.uniform(0, tau)
            bead(radial(a, 26.1, 11.8), Vector((0, -1, 0)), rng.uniform(.16, .64))

scene.render.engine = 'CYCLES'
scene.cycles.samples = 16
scene.cycles.use_denoising = True
scene.render.resolution_x, scene.render.resolution_y = 1280, 720
scene.world = bpy.data.worlds.new('Summer sky')
scene.world.use_nodes = True
scene.world.node_tree.nodes['Background'].inputs[0].default_value = (.3, .35, .42, 1)
scene.view_settings.look = 'AgX - Medium High Contrast'
target = Vector((0, .015, 0))
for location, energy, size, color in [
        ((-.07, -.062, .14), .66, .114, (1, .85, .63)),
        ((.08, .08, .07), .67, .068, (.75, .88, 1)),
        ((.02, -.13, .02), .18, .035, (1, .92, .78))]:
    bpy.ops.object.light_add(type='AREA', location=location)
    lamp = bpy.context.object
    lamp.data.energy, lamp.data.size, lamp.data.color = energy, size, color
    lamp.rotation_euler = (target-lamp.location).to_track_quat('-Z', 'Y').to_euler()
bpy.ops.object.camera_add(location=(-.133, -.103, .049))
scene.camera = cam = bpy.context.object
cam.data.clip_start = .001
cam.data.clip_end = .34
cam.data.lens = 57
cam.rotation_euler = (target-cam.location).to_track_quat('-Z', 'Y').to_euler()
bpy.context.preferences.filepaths.save_version = 0
bpy.ops.wm.save_as_mainfile(filepath=str(ROOT/'models/k5_hose.blend'),
                            compress=True)
