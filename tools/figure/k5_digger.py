"""Kalna sand digger. Dimensions in game millimetres, x along the boom.

nix run .#blender -- -b -P tools/figure/k5_digger.py
nix run .#blender -- -b models/k5_digger.blend -P tools/figure/export_model.py -- k5_digger_model
"""

from math import acos, atan2, cos, pi, sin
from pathlib import Path
import sys

import bpy
import numpy as np

root = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(Path(__file__).parent))
from shapes import (Cage, FORWARD as Z, RIGHT as X, UP as Y, V, assembly,
                    material, part, slab, tube)

bpy.ops.wm.read_factory_settings(use_empty=True)
scene = bpy.context.scene
scene.unit_settings.length_unit = 'MILLIMETERS'
folder = root / 'models/k5_digger'
folder.mkdir(parents=True, exist_ok=True)


def tile(name):
    """Periodic 160 mm swatch: linear pigment gain, roughness, relief."""
    n = 512
    y, x = np.mgrid[:n, :n] / n
    rng = np.random.default_rng(1957)

    def noise(w, h):
        grid = rng.standard_normal((h, w))
        i, j = (x*w).astype(int), (y*h).astype(int)
        u, v = x*w-i, y*h-j
        return sum(grid[(j+b) % h, (i+a) % w] * abs(1-a-u) * abs(1-b-v)
                   for a in range(2) for b in range(2))

    grit = noise(n, n)
    cloud = noise(9, 9) + .45*noise(36, 36)
    if name == 'ash':
        r = np.hypot(4*(x-.31), 9*(y-.62))
        ring = y*43 + .56*noise(3, 8) + .21*noise(7, 23) + 2*np.exp(-r*r)
        grain = np.sin(2*pi*ring) + .82*noise(12, 280) - 3*np.exp(-6*r*r)
        gain = .76 + .12*grain + .06*grit + .06*cloud
        rough, height = .62-.07*grain, .5+.1*grain+.05*grit
    elif name == 'rubber':
        gain = .77 + .11*grit + .09*cloud
        rough, height = .61+.06*grit, .5+.12*grit
    else:
        pits = np.clip((noise(76, 76)+.35*cloud+.32*grit-1.53)*4, 0, 1)
        gain = .94 + .04*cloud + .04*grit - .82*pits
        rough = .36 + .09*cloud + .05*grit + .29*pits
        height = .66 + .025*grit - .48*pits
    im = bpy.data.images.new(name, n, n, alpha=False)
    im.colorspace_settings.name = 'Non-Color'
    rgba = np.stack((gain, rough, height, np.ones_like(x)), axis=-1)
    im.pixels.foreach_set(rgba.clip(0, 1).astype('f').ravel())
    im.filepath_raw = str(folder / (name + '.png'))
    im.file_format = 'PNG'
    im.save()
    im.pack()
    return im


paint, ash, tyre = map(tile, ('enamel', 'ash', 'rubber'))


def finish(name, colour, metal, rough, image=None):
    mat = material(name, colour, metallic=metal, roughness=rough,
                   coat=.32 if image == paint else .04)
    if image != tyre:
        mat['moppe_surface'] = 'wood' if image == ash else 'metal'
    if image:
        tree = mat.node_tree
        link = tree.links.new

        def node(kind, x, y):
            obj = tree.nodes.new('ShaderNode' + kind)
            obj.location = x, y
            return obj

        bsdf = tree.nodes['Principled BSDF']
        coords = node('TexCoord', -1430, 0)
        scale = node('VectorMath', -1210, 0)
        scale.operation = 'SCALE'
        scale.inputs['Scale'].default_value = 6.25
        link(coords.outputs['Object'], scale.inputs[0])
        tex = node('TexImage', -1000, 0)
        tex.image, tex.projection, tex.projection_blend = image, 'BOX', .2
        link(scale.outputs[0], tex.inputs[0])
        rgb = node('SeparateColor', -670, 0)
        link(tex.outputs[0], rgb.inputs[0])
        tint = node('VectorMath', -430, 160)
        tint.operation = 'SCALE'
        tint.inputs[0].default_value = mat.diffuse_color[:3]
        link(rgb.outputs[0], tint.inputs['Scale'])
        link(tint.outputs[0], bsdf.inputs['Base Color'])
        link(rgb.outputs[1], bsdf.inputs['Roughness'])
        bump = node('Bump', -430, -240)
        bump.inputs['Distance'].default_value = .00045
        link(rgb.outputs[2], bump.inputs['Height'])
        link(bump.outputs[0], bsdf.inputs['Normal'])
    return mat


yellow = finish('Marigold', (.99, .655, .082), .19, .36, paint)
gold = finish('Sun faded', (1, .695, .112), .15, .38, paint)
red = finish('Safety catch', (.83, .139, .067), .18, .4, paint)
iron = finish('Blued steel', (.258, .231, .209), .72, .43, paint)
edge = finish('Bare edge', (.49, .452, .407), .76, .4)
silver = finish('Zinc', (.79, .776, .73), .83, .29)
bronze = finish('Oilite', (.57, .38, .207), .71, .43)
black = finish('Vulcanised', (.155, .149, .148), 0, .61, tyre)
grey = finish('Worn tread', (.226, .214, .203), 0, .61, tyre)
wood = finish('Ash', (.915, .701, .467), 0, .62, ash)
honey = finish('Oiled ash', (.829, .596, .353), 0, .62, ash)


def group(name, at=V(), angle=0):
    global pivot
    key = name + ('_far' if far else '')
    pivot = assembly(key, collection, at*.001, mesh=key)
    pivot.rotation_euler.y = -angle


def make(name, cage, mat, bevel=0, smooth=False):
    for v in cage.verts:
        v *= .001
    b = 0 if far else bevel
    obj = part(pivot, name, cage, mat, levels=0, bevel=b*.001,
               smooth=smooth or b > 0)
    if b:
        mod = obj.modifiers['bevel']
        mod.limit_method = 'ANGLE'
        mod.segments = 2
        mod.harden_normals = True
    return obj


def rod(a, b, r, mat, sides=16, bevel=0):
    return make(mat.name, tube([a, b], r, sides=min(8, sides) if far else sides),
                mat, bevel)


def plate(name, outline, z, thickness, mat, bevel=1):
    cage = Cage()
    n = len(outline)
    cage.verts = [V((x, y, z+s*thickness/2)) for s in (-1, 1)
                  for x, y in outline]
    cage.faces = [list(reversed(range(n))), list(range(n, 2*n))]
    for i in range(n):
        j = (i+1) % n
        cage.faces.append([i, j, j+n, i+n])
    make(name, cage, mat, bevel)


def journal(at):
    rod(at-Z*32, at+Z*32, 10, iron)
    for s in (-1, 1):
        d = s*Z
        if not far:
            rod(at+d*33, at+d*36, 15, bronze, 20, .6)
            rod(at+d*36, at+d*38, 12, edge, 20, .4)
        rod(at+d*34, at+d*44, 10, silver, 6, .8)


def link(length, offset, mat):
    n = 4 if far else 10
    profile = []
    for x, side, sign in [(length, 0, 1), (0, pi, -1)]:
        for i in range(n+1):
            t = side+pi*(i/n-.5)
            profile.append((x+18*cos(t), 18*sin(t)))
        profile.extend([(x-sign*26, sign*12), (length-x+sign*26, sign*12)])
    if not offset:
        plate('Slider', profile, 0, 16, mat, 1.6)
        return
    for s in (-1, 1):
        plate('Strap', profile, s*offset, 12, mat, 1.6)
        if not far:
            rng = np.random.default_rng(int(length)+s)
            for x in rng.uniform(32, length-32, int(length/23)):
                y = rng.choice([-1, 1])*rng.uniform(7, 10)
                w = rng.uniform(1, 4)
                plate('Chip', [(x-w, y), (x, y-1), (x+w, y-.4),
                               (x+.6*w, y+.4), (x, y+1.4)],
                      s*(offset+6), .35, edge, 0)


def pedestal():
    group('pedestal')
    for d in (X, -X, Z, -Z):
        o = Y*32
        rod(o, o+d*275, 17, yellow, 24)
        rod(o+d*251, o+d*291, 26, black, 24, 3)
        if far:
            continue
        rod(o+d*32, o+d*39, 20, gold, 20, 2)
        bead = []
        for i in range(49):
            t = i*pi/24
            radial = Y*cos(t)+d.cross(Y)*sin(t)
            bead.append(o+d*(39+.7*(i % 2))+radial*17.6)
        make('Fillet weld', tube(bead, 2.2, d, 5), gold, smooth=True)
        rod(o+d*290, o+d*292, 19, grey, 20, .8)
        for i in range(12):
            t = i*pi/6
            radial = Y*cos(t)+d.cross(Y)*sin(t)
            for s in (-1, 1):
                p = o+d*271+radial*25
                rod(p, p+s*d*15+d.cross(radial)*7, 2.6, grey, 6)
    for a, b, r, mat in [(10, 85, 38, yellow), (82, 94, 45, yellow),
                         (94, 105, 36, iron), (105, 116, 45, gold),
                         (116, 181, 35, yellow), (180, 262, 23, yellow),
                         (250, 269, 54, iron)]:
        rod(a*Y, b*Y, r, mat, 28, 1.6)
    if not far:
        for i in range(8):
            p = Y*116 + 39*(X*cos(i*pi/4)+Z*sin(i*pi/4))
            rod(p, p+Y*5, 4.8, silver, 6, .5)
        make('Lock', slab(Y*96+Z*44, V((8, 14, 4))), red, 2)
        rod(Y*93+Z*47, Y*93+Z*51, 4, silver, 6)


def fair(points, steps):
    a = [V(points[0]), *map(V, points), V(points[-1])]
    for p, q, r, s in zip(a, a[1:], a[2:], a[3:]):
        for j in range(steps):
            t = j/steps
            yield q+.5*t*((r-p)+t*((2*p-5*q+4*r-s)+t*(3*(q-r)+s-p)))
    yield a[-1]


def saddle():
    group('turntable')
    rod(Y*153, pin, 19, yellow, 24)
    axis = (pin-Y*153).normalized()
    rod(Y*153+axis*29, Y*153+axis*42, 22, gold, 20, 3)
    journal(pin)
    profile = [(-146, 324, 88), (-108, 288, 133), (-24, 274, 134),
               (39, 272, 107), (95, 294, 64), (117, 299, 47)]
    cage = Cage()
    stations = list(fair(profile, 2 if far else 4))
    for x, y, w in stations:
        for i in range(-8, 9):
            a = i/8
            cage.verts.append(V((x, y+18*a*a, a*w)))
    for i in range(len(stations)-1):
        for j in range(16):
            if not far and i in (1, 2, 3) and j in (3, 5, 7, 9, 11):
                continue
            k = i*17+j
            cage.faces.append([k, k+1, k+18, k+17])
    v = cage.verts
    rim = v[:17]+v[33::17]+v[-2:-18:-1]+v[-34:0:-17]
    make('Rolled lip', tube(rim+[rim[0]], 8, Y, 6 if far else 10), grey, smooth=True)
    shell = make('Pressed saddle', cage, black, smooth=True)
    shell.modifiers.new('Skin', 'SOLIDIFY').thickness = .009
    if not far:
        shell.modifiers.new('Round slots', 'SUBSURF').levels = 1
        for s in (-1, 1):
            p = -24*X+276*Y+s*42*Z
            rod(p-Y*3, p+Y*2, 11, iron, 16, 1)
            rod(p, p+Y*5, 7, silver, 6, 1)
    hoop = [V((x, y, z)) for x, y, z in [(-130, 314, -81), (-159, 384, -66),
            (-163, 394, -58), (-163, 397, -46), (-163, 397, 46),
            (-163, 394, 58), (-159, 384, 66), (-130, 314, 81)]]
    make('Grab hoop', tube(list(fair(hoop, 2)), 11, X, 8 if far else 16),
         yellow, smooth=True)


def lever(s, start, reach, turn):
    group('short_grip' if s > 0 else 'long_grip', start, turn)
    a = s*32*Z
    centre = reach+s*100*Z
    d = (centre-a).normalized()
    if s < 0:
        rod(-Z*37, Z*24, 10, iron)
        rod(Z*23, Z*30, 9, silver, 6, .7)
    rod(a, centre, 11, gold)
    rod(a, a+d*24, 13, yellow, 16, 1.5)
    rod(centre-d*56, centre+d*62, 18, black, 20, 4)
    if not far:
        for i in range(-4, 5):
            p = centre+d*(i*12.6)
            rod(p-d*3, p+d*3, 20 if abs(i) == 4 else 19, grey, 16, 1.7)
        rod(centre+d*61, centre+d*63, 10, red, 16, .7)


def shovel():
    group('scoop', nose, curl)
    profile = [(-13, -117), (55, -120), (103, -107), (130, -80),
               (133, -30), (85, 27)]
    profile = list(fair(profile, 2 if far else 4))
    for s in (-1, 1):
        plate('Cheek', profile, s*70, 5, iron, 1.5)
        plate('Ear', [(22, -40), (62, -68), (78, -65), (84, -46), (56, 0)],
              s*74, 5, yellow, 1.4)
        rod(V((-13, -117, s*72)), V((85, 27, s*72)), 4, edge, 10)
        p = V((67, -51, 72*s))
        rod(p, p+s*Z*9, 9, silver, 6, 1)
    rod(V((67, -51, -72)), V((67, -51, 72)), 11, iron)
    inside = []
    for i, pt in enumerate(profile):
        tangent = profile[min(i+1, len(profile)-1)]-profile[max(0, i-1)]
        inside.append(pt+V((-tangent.y, tangent.x)).normalized()*5)
    inside.reverse()
    plate('Folded shell', profile+inside, 0, 138, iron, 1)
    rod(V((-13, -117, -72)), V((-13, -117, 72)), 8, iron)
    for z in (-57, -21, 21, 57):
        plate('Chisel', [(-48, -114), (-10, -123), (4, -121),
                         (4, -104), (-43, -108)], z, 17, edge, 1.2)


def ferry():
    group('fork', V((348, 9, 316)))
    for i in range(4):
        centre = (i-1.5)*34.5*X
        make('Deck', slab(centre, V((16.25, 5, 72.5))),
             wood if i % 2 else honey, 1.3)
        for s in (-1, 1):
            p = centre+s*61*Z
            if not far:
                rod(p+Y*4, p+Y*6, 4, silver, 12, .6)
    for s in (-1, 1):
        p = s*63*X+8*Y
        make('Curb', slab(p, V((4.5, 6.5, 68))), yellow, 1.5)
        for i in range(-2, 3):
            band = slab(p+2*Y+i*26*Z, V((4.9, 5, 6)))
            for v in band.verts:
                v.z += .7*(v.y-10)
            make('Warning band', band, black, .45)
        for end in (-1, 1):
            q = p+end*68*Z
            rod(q-X*4.7, q+X*4.7, 7, gold, 16, .7)
            rod(q-X*4.9, q+X*4.9, 4, iron, 12)

    # Alternative fittings, parked behind the machine for editing.
    group('plank', V((0, 10, -540)))
    make('Bridge plank', slab(V(), V((66.5, 5, 77.5))), honey, 1.2)
    group('yoke', V((300, 30, -540)))
    for s in (-1, 1):
        plate('Lifting shoe', [(-122, -9), (-95, -16), (61, -16),
                               (61, -5), (-88, -5), (-88, 97),
                               (-105, 108), (-122, 97)], s*28, 12, yellow, 2)
    journal(-105*X)
    journal(-105*X+90*Y)
    group('sleeve', V((450, 30, -540)))
    # Upper link reaches 448.3 mm at full lift. Keep the slider captive.
    link(245, 15, yellow)
    for s in (-1, 1):
        make('Guide', slab(245*X+s*15*Y, V((8, 2.5, 19))), yellow, 1)
    group('piston', V((750, 30, -540)))
    link(250, 0, edge)


# Assembly transforms are only for the studio pose. The game supplies
# the live joint positions, including the level ferry deck.
pin = V((312, 196, 0))
boom, curl = -.14, 0
nose = pin+478.71*V((cos(boom), sin(boom), 0))
rocker = nose+V((-23, 90, 0))
span = rocker-pin
a = atan2(span.y, span.x)+acos((176.73**2+span.length_squared-491.42**2)
                              / (2*176.73*span.length))
elbow = pin+176.73*V((cos(a), sin(a), 0))
for far in (False, True):
    collection = bpy.data.collections.new('Distance' if far else 'Workshop')
    scene.collection.children.link(collection)
    collection.hide_render = far
    pedestal()
    saddle()
    group('boom', pin, boom)
    link(478.71, 15, yellow)
    group('lever', pin, a)
    link(176.73, 28, yellow)
    journal(X*176.73)
    group('tie', elbow, atan2(rocker.y-elbow.y, rocker.x-elbow.x))
    link(491.42, 15, gold)
    group('knuckle', nose, curl)
    for s in (-1, 1):
        plate('Dog leg', [(-18, -10), (52, -63), (72, -68), (85, -50),
                          (20, 10), (-7, 98), (-26, 108), (-42, 92)],
              28*s, 12, yellow, 2)
    for at in (V(), V((-23, 90, 0)), V((67, -51, 0))):
        journal(at)
    lever(1, elbow, V((-22, 171, 0)), (1.6615-a)*.58)
    lever(-1, pin+V((75, -10, 0)), V((126, 296, 0)), 0)
    shovel()
    ferry()
    bpy.context.view_layer.update()
    bpy.context.view_layer.layer_collection.children[collection.name].hide_viewport = far

bpy.context.preferences.filepaths.save_version = 0
bpy.ops.wm.save_as_mainfile(filepath=str(root/'models/k5_digger.blend'), compress=True)
