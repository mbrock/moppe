"""The Little Country sand kit. Run with bpy 4.5, numpy, scipy and Pillow,
then export_model.py -- k5_sand_model on models/k5_sand.blend.
Dimensions below are millimetres. Texture repeat is one road width.
"""

from math import cos, sin, pi, exp, hypot, tau
from pathlib import Path
from random import Random

import bpy
import numpy as np
from mathutils import Vector
from PIL import Image
from scipy.ndimage import gaussian_filter

ROOT = Path(__file__).resolve().parents[2]
OUT = ROOT / 'models/k5_sand'


def tiles():
    OUT.mkdir(exist_ok=True)
    rng = np.random.default_rng(755)
    v, u = (np.indices((1024, 1024)) + .5) / 1024

    def noise(radius):
        a = gaussian_filter(rng.standard_normal(u.shape), radius, mode='wrap')
        return a / a.std()

    def save(name, a):
        Image.fromarray(np.clip(a.round(), 0, 255).astype('uint8')).save(
            OUT / (name + '.png'))

    # Coarse patches of sorted aggregate, with isolated quartz glints.
    wash, gravel, grit, dust = (noise(s) for s in (46, 7, 1.3, .45))
    quartz = np.clip(grit + .25 * gravel - 1.45, 0, 1)
    grain = 8 * grit + 11 * dust + 37 * quartz
    relief = 5 * wash + 5 * gravel + 8 * grit + 8 * dust + 20 * quartz
    for name, base in [('dry', (228, 183, 123)), ('wet', (181, 115, 65))]:
        wet = name == 'wet'
        height = 138 + relief * (.68 if wet else 1)
        tone = grain + 4 * wash + 3 * gravel
        rough = (148 if wet else 221) + 7 * grit - 24 * quartz + 6 * wash
        if wet:
            # Soft displaced lips flanking compressed, staggered chevrons.
            for i, centre in enumerate((.32, .68)):
                x = (u - centre) * 188 + .32 * np.sin(tau * v) + .08 * grit
                d = abs(x)
                bed = np.exp(-(d / 5.6)**4)
                lip = np.exp(-((d - 6.8) / 1.45)**2)
                phase = 43 * v - d * .147 + .5 * (x > 0) + i * .33
                tooth = np.clip(.6 + 1.35 * np.cos(tau * phase), 0, 1)
                lug = tooth * np.clip(5.7 - d, 0, 1) * np.minimum(d, 1)
                height += 23 * lip - 37 * bed - 50 * lug
                tone += 10 * lip - 6 * bed - 11 * lug
                rough -= 28 * bed + 12 * lug
        # Cavity shading over two scales, never a directional shadow.
        ao = np.full_like(height, 251)
        for radius in (2, 12):
            mean = gaussian_filter(height, radius, mode='wrap')
            ao -= np.maximum(0, mean - height) * 1.25
        save(name + '_albedo', base + tone[..., None] * [1, .97, .91])
        save(name + '_height', height)
        save(name + '_roughness', rough)
        save(name + '_ao', ao)


def material(name, rgb, roughness):
    mat = bpy.data.materials.new(name)
    mat.use_nodes = True
    mat.diffuse_color = [((c / 255 + .055) / 1.055)**2.4 for c in rgb] + [1]
    bsdf = mat.node_tree.nodes.get('Principled BSDF')
    bsdf.inputs['Base Color'].default_value = mat.diffuse_color
    bsdf.inputs['Roughness'].default_value = roughness
    return mat


def sandy(mat, tile):
    tree = mat.node_tree
    bsdf = tree.nodes.get('Principled BSDF')
    bump = tree.nodes.new('ShaderNodeBump')
    bump.location = (-330, -350)
    bump.inputs['Distance'].default_value = .0036
    tree.links.new(bump.outputs[0], bsdf.inputs['Normal'])
    for i, (channel, socket) in enumerate([
            ('albedo', bsdf.inputs['Base Color']),
            ('roughness', bsdf.inputs['Roughness']),
            ('height', bump.inputs['Height'])]):
        tex = tree.nodes.new('ShaderNodeTexImage')
        tex.location = (-740, 400 - 340 * i)
        tex.image = bpy.data.images.load(str(OUT / f'{tile}_{channel}.png'))
        tex.image.filepath = '//k5_sand/' + tex.image.name
        if i:
            tex.image.colorspace_settings.name = 'Non-Color'
        tree.links.new(tex.outputs[0], socket)


def assembly(name, far):
    obj = bpy.data.objects.new(name + ('_far' if far else ''), None)
    obj['moppe_mesh'] = obj.name
    obj.empty_display_size = .01
    bpy.context.collection.objects.link(obj)
    obj.hide_render = far
    return obj


def mesh(parent, name, points, faces, materials, uv=None):
    data = bpy.data.meshes.new(name)
    data.from_pydata(np.asarray(points) * .001, [], faces)
    for mat in materials:
        data.materials.append(mat)
    if uv is not None:
        layer = data.uv_layers.new()
        for loop in data.loops:
            layer.data[loop.index].uv = uv[loop.vertex_index]
    obj = bpy.data.objects.new(name, data)
    bpy.context.collection.objects.link(obj)
    obj.parent = parent
    if parent and parent.hide_render:
        obj.hide_render = True
        obj.hide_set(True)
    return obj


def stones(parent, samples, far):
    # Irregular fractured prisms. Only the larger cobbles keep a chamfer.
    rng = Random(782)
    for bevel in (False, True):
        points, faces, paints = [], [], []
        for x, y, z, r, colour, normal in samples:
            if bevel != (r >= 4 and not far):
                continue
            n = 6 if bevel else 4
            start = len(points)
            a = rng.uniform(0, tau)
            width = rng.uniform(.52, .94)
            h = rng.uniform(.4, .95) * r
            turn = Vector((0, 0, 1)).rotation_difference(normal)
            for i in range(n):
                t = i * tau / n + rng.uniform(-.21, .21)
                dx = cos(t) * r * rng.uniform(.78, 1.18)
                dy = sin(t) * r * width
                for top in (0, 1):
                    k = rng.uniform(.45, .85) if top else 1
                    offset = Vector((k * (dx * cos(a) - dy * sin(a)),
                                     k * (dx * sin(a) + dy * cos(a)),
                                     .8 * h + .18 * dx if top else -.8 * h))
                    points.append(Vector((x, y, z)) + turn @ offset)
                j, k = start + 2 * i, start + 2 * ((i + 1) % n)
                faces.append((j, k, k + 1, j + 1))
            faces.append(tuple(range(start + 1, start + 2 * n, 2)))
            faces.append(tuple(reversed(range(start, start + 2 * n, 2))))
            paints.extend([colour] * (n + 2))
        if points:
            obj = mesh(parent, 'Cobbles' if bevel else 'Chips', points,
                       faces, minerals)
            obj.data.polygons.foreach_set('material_index', np.int32(paints))
            if bevel:
                mod = obj.modifiers.new('Rolled edges', 'BEVEL')
                mod.width = .00068
                mod.segments = 2
                mod.harden_normals = True


def grid(nx, ny):
    return [(i, i + 1, i + nx + 2, i + nx + 1)
            for j in range(ny) for i in range(j * (nx + 1), j * (nx + 1) + nx)]


def pit(far):
    root = assembly('pit', far)
    rng = Random(92)
    nx, ny = (33, 29) if far else (99, 87)

    def elevation(x, y):
        radius = hypot(x + 617, y - 161)
        fade = max(0, min(1, (abs(radius - 755) - 142) / 95))
        return -1.2 + fade * (7 + 3 * sin(x / 65 + sin(y / 50))
                              + 2 * cos(y / 41) + 1.4 * sin((x + y) / 25))

    points = [(x, y, elevation(x, y)) for y in np.linspace(-870, 870, ny + 1)
              for x in np.linspace(-990, 990, nx + 1)]
    floor = mesh(root, 'Wind ripples', points, grid(nx, ny), [sand],
                 [(x / 188, y / 188) for x, y, z in points])
    floor.data.shade_smooth()
    samples = []
    for i in range(110):
        cx, cy = rng.uniform(-940, 940), rng.uniform(-820, 820)
        for j in range(13):
            x, y = cx + rng.gauss(0, 24), cy + rng.gauss(0, 12)
            r = rng.uniform(4, 7) if j == 0 else rng.uniform(1, 3.8)
            colour = rng.choice([0, 1, 1, 1, 2, 3, 4, 5])
            if (abs(x) < 977 and abs(y) < 857 and (not far or not j)
                    and abs(hypot(x + 617, y - 161) - 755) > 119):
                samples.append((x, y, elevation(x, y), r, colour, (0, 0, 1)))
    stones(root, samples, far)


def heap(second, far):
    root = assembly('heap_b' if second else 'heap', far)
    rng = Random(143 + second)
    # The apron runs out into the centre of the tray. On the road side
    # a scoop has taken a bite right up to the shoulder, 31 mm away.
    sign = -1 if second else 1

    def surface(t, a):
        f = a * sign
        ridge = .07 * sin(5 * f + .7) + .035 * cos(11 * f + t * 3)
        r = (t + ridge * t + .012 * sin(33 * f) * t) * (1 + .07 * second)
        x = 179 * r * cos(a) + sign * (1 - t) * 17
        y = 166 * r * sin(a) + 20 * t
        z = 140 - 145 * t**1.23 + 5 * sin(4 * f + t * 4) * sin(pi * t)
        z += 120 * max(0, t - .75)**2 - 7.5 * t
        z += 1.3 * sin(23 * a + 38 * t) * sin(pi * t)
        if y < 0:
            cut = 16 * exp(-((x - sign * 12) / 39)**2)
            # Stay inside the inner arc even at the ends of the apron.
            y = max(y, -26 + cut + x * x / 1230 - 2 * sin(x / 7)
                    + 12 * max(0, 1 - t * 1.6))
        return x, y, z

    n, rings = (24, 9) if far else (80, 32)
    points = [surface(0, 0)]
    faces = []
    for j in range(rings):
        for i in range(n):
            points.append(surface((j + 1) / rings, i * tau / n))
            k, l = 1 + j * n + i, 1 + j * n + (i + 1) % n
            faces.append((k, l, l - n, k - n) if j else (0, k, l))
    bank = mesh(root, 'Shovel cut', points, faces, [sand],
                [(x / 188, (y - .74 * z) / 188) for x, y, z in points])
    bank.data.shade_smooth()
    samples = []
    for i in range(14 if far else 490):
        t = rng.uniform(.24 if i < 14 else .01, .89)**.5
        face = bank.data.polygons[int(t * rings) * n + rng.randrange(n)]
        if face.normal.z < .3:
            continue
        r = rng.uniform(4, 6.5) if i < 14 else rng.uniform(.75, 2.9)
        colour = rng.choice([0, 1, 1, 1, 2, 3, 4, 5])
        samples.append((*(face.center * 1000), r, colour, face.normal))
    stones(root, samples, far)


def cluster(small, far):
    root = assembly('grit' if small else 'gravel', far)
    rng = Random(17 + small)
    samples = []
    for i in range(18 if small else 39):
        x, y = rng.uniform(-27, 27), rng.uniform(-9, 9)
        r = rng.uniform(4, 8) if i < 3 else rng.uniform(.8, 2.8)
        scale = .38 if small else 1
        samples.append((x * scale, y * scale, 0, r * scale, rng.randrange(6),
                        (0, 0, 1)))
    stones(root, samples[:3] if far else samples, far)


if __name__ == '__main__':
    tiles()
    bpy.ops.wm.read_factory_settings(use_empty=True)
    sand = material('sand', (228, 183, 123), .87)
    sand['moppe_named_paint'] = True
    sand['moppe_surface'] = 'wood'  # Remapped to the sand atlas by K5.
    sandy(sand, 'dry')
    minerals = [material(*m) for m in [
        ('Quartz', (246, 221, 184), .39), ('Ochre', (196, 134, 72), .72),
        ('Feldspar', (222, 153, 115), .65), ('Slate', (82, 74, 73), .54),
        ('Granite', (148, 128, 111), .61), ('Flint', (124, 79, 48), .49)]]
    for far in (False, True):
        pit(far)
        for second in (False, True):
            heap(second, far)
            cluster(second, far)
    # Lay out the kit without changing the exported assembly frames.
    for name, x in [('heap', -.26), ('heap_b', .26), ('gravel', -.05),
                    ('grit', .05)]:
        bpy.data.objects[name].location = (x, 0, .005)
    bpy.context.preferences.filepaths.save_version = 0
    bpy.ops.wm.save_as_mainfile(filepath=str(ROOT / 'models/k5_sand.blend'),
                               compress=True, relative_remap=False)
