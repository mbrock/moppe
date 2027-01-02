"""Kalna's raised playhouse, in millimetres in the turned walk frame.

nix run .#blender -- -b -t 8 --python-exit-code 1 -P tools/figure/k5_house.py
nix run .#blender -- -b models/k5_house.blend -P tools/figure/export_model.py -- k5_house_model
"""
from math import atan2, cos, pi, sin
from pathlib import Path
from random import Random
import sys

import bpy
from mathutils import Matrix, Vector as V

sys.path.insert(0, str(Path(__file__).parent))
from shapes import Cage, assembly, blender, loft, material, part, slab

bpy.ops.wm.read_factory_settings(use_empty=True)
bpy.context.preferences.filepaths.save_version = 0
scene = bpy.context.scene
rng = Random(1505)
X, Y, Z = (V(row) for row in Matrix.Identity(3))


def paint(name, rgb, rough=.68, metal=0, coat=.06):
    mat = material(name, tuple(c/255 for c in bytes.fromhex(rgb)),
                   metallic=metal, roughness=rough, coat=coat)
    mat['moppe_surface'] = 'metal' if metal else 'wood'
    if metal:
        return mat
    # Blender counterpart to the game's Wood swatch. Stretch along the
    # board, with independent fibre colour, relief and roughness.
    nodes, link = mat.node_tree.nodes, mat.node_tree.links.new
    bsdf = nodes['Principled BSDF']
    coord = nodes.new('ShaderNodeTexCoord')
    scale = nodes.new('ShaderNodeVectorMath')
    scale.operation = 'MULTIPLY'
    scale.inputs[1].default_value = (1, 1, .065)
    link(coord.outputs['Object'], scale.inputs[0])
    grain = nodes.new('ShaderNodeTexNoise')
    grain.noise_dimensions = '4D'
    link(nodes.new('ShaderNodeObjectInfo').outputs['Random'], grain.inputs['W'])
    grain.inputs['Scale'].default_value = 360
    grain.inputs['Detail'].default_value = 4
    grain.inputs['Distortion'].default_value = .26
    link(scale.outputs[0], grain.inputs[0])
    bump = nodes.new('ShaderNodeBump')
    bump.inputs['Distance'].default_value = .0006
    link(grain.outputs[0], bump.inputs['Height'])
    link(bump.outputs[0], bsdf.inputs['Normal'])
    ramp = nodes.new('ShaderNodeValToRGB')
    for stop, p, k in zip(ramp.color_ramp.elements, (.29, .69), (.43, 1.47)):
        stop.position = p
        stop.color = tuple(c*k for c in mat.diffuse_color[:3]) + (rough+.5-k*.5,)
    link(grain.outputs[0], ramp.inputs[0])
    link(ramp.outputs[0], bsdf.inputs['Base Color'])
    link(ramp.outputs[1], bsdf.inputs['Roughness'])
    return mat


pine = [paint('Heartwood', 'a97045'), paint('Pine', 'c38b55'),
        paint('Sapwood', 'd6a16b'), paint('Oiled pine', 'b98049')]
red = [paint('Oxide', '922f22'), paint('Madder', 'a13a2c'),
       paint('Falun', '83291e'), paint('Lake', '923324')]
roof = [paint('Tar', '403734'), paint('Split cedar', '56443a'),
        paint('Lichen', '655941'), paint('Rain', '483d39')]
white = paint('Limewash', 'eedbb8')
gold = paint('Sun', 'f8b644', .39, coat=.22)
iron = paint('Forged washer', '433b34', .57, .72)
zinc = paint('Bolt head', '897d6a', .36, .82)
bark = paint('Stained oak', '67391f')
stripe = paint('Vermilion', 'db3821', .48, coat=.23)


def kit(name, shift):
    collection = bpy.data.collections.new(name)
    scene.collection.children.link(collection)
    return assembly(name, collection, V((shift, 0, 0)), mesh=name)


def piece(name, cage, mat, at, turn, bevel=0):
    obj = part(root, name, cage, mat, levels=0, smooth=False,
               bevel=bevel*.001 if near else 0)
    obj.location = blender(site @ V(at))*.001
    basis = Matrix(((1, 0, 0), (0, 0, -1), (0, 1, 0)))
    obj.rotation_euler = (basis @ site @ turn @ basis.transposed()).to_euler()
    return obj


def board(name, mat, at, dims, radius=4, turn=Matrix.Identity(3)):
    # Keep the long grain on local Y (Blender Z), including the rakers.
    axis = 0 if name == 'Jamb' else max(range(3), key=dims.__getitem__)
    spin = Matrix.Rotation(pi/2, 3, ('Z', 'Y', 'X')[axis])
    if axis == 1:
        spin = Matrix.Identity(3)
    half = V(abs(x)*.0005 for x in spin.transposed() @ V(dims))
    obj = piece(name, slab(V(), half), mat, at, turn @ spin, radius)
    if near and name in ('Ribbon', 'Sill', 'Seat', 'Casement'):
        obj.data.materials.append(pine[1] if mat == white else pine[0])
        obj.modifiers['bevel'].material = 1


def beam(name, mat, a, b, width, depth, radius=4):
    d = V(b)-V(a)
    board(name, mat, (V(a)+V(b))*.5, (width, d.length, depth), radius,
          Y.rotation_difference(d).to_matrix())


def pin(mat, at, r, length, direction=Z, sides=10):
    rings = [(Z*z*.001, r*.001, r*.001) for z in (-length*.5, length*.5)]
    piece('Peg' if mat in pine else 'Fastening', loft(rings, X, sides), mat,
          at, Z.rotation_difference(direction).to_matrix())


def bolt(at, r, direction=Z):
    pin(iron, at, r, r*.23, direction, 12)
    pin(zinc, V(at)+direction*(r*.29), .64*r, .45*r, direction, 6)


def sun(at, radius, side):
    # Chip-carved eight-point rosette. The ridges catch light in pairs.
    cage = Cage()
    r = radius*.001
    cage.verts = [Z*r*.20, -Z*r*.19]
    for i in range(16):
        a = pi*i/8
        cage.verts.append((X*cos(a)+Y*sin(a))*r*(.31 if i%2 else 1))
        j, k = i+2, (i+1)%16+2
        cage.faces.extend(((0, j, k), (1, k, j)))
    piece('Auseklis', cage, gold, at,
          Matrix.Rotation(pi if side < 0 else 0, 3, 'Y'))


def fleck(at, along, size, mat):
    # Torn slivers of exposed wood, tapering down into the paint film.
    cage = Cage()
    cage.verts = [V((x, y, z))*size*.001 for x, y, z in (
        (-.5, 0, 0), (-.15, .07, 0), (.5, .03, 0), (.19, -.06, 0),
        (-.1, 0, .024), (-.1, 0, -.024))]
    for i in range(4):
        j = (i+1)%4
        cage.faces.extend(((4, j, i), (5, i, j)))
    piece('Scuff', cage, mat, at, Matrix.Rotation(along, 3, 'Z'))


def end_grain(side, row, y):
    # The camera passes the sawn ends. Inlay arcs on the inside face,
    # tapering the last ring into the corner of each cut.
    cage = Cage()
    for i in range(3):
        start = len(cage.verts)
        for j in range(11):
            z = (j-5)*4
            h = -10+i*6 + (z+row-4)**2*.014
            for offset in (0, .6-j*.04):
                cage.verts.append(V((-side*.08, h+offset, z))*.001)
            if j:
                a = start+2*j
                face = [a-2, a-1, a+1, a]
                cage.faces.append(face if side < 0 else face[::-1])
    piece('Latewood', cage, pine[0] if row%2 == 0 else roof[0],
          (side*(59+row*2), y, 0), Matrix.Identity(3))


def gateway(cutaway):
    for s in (-1, 1):
        if cutaway and s == 1:
            continue
        board('Through tenon', bark, (s*84, 63, 0), (32, 126, 39), 1)
        for i in range(4):
            x, y = s*84, 16+i*32
            board('Jamb', bark if i%2 else pine[2], (x, y, 0),
                  (50-4*i, 31, 48), 1.7)
            if i < 3:
                end_grain(s, i, y)
                for face in (-1, 1):
                    pin(pine[0] if i%2 else bark, (x, y, face*24), 3, 1.6)
    board('Lintel', bark, (0, 122, 0), (194, 33, 57), 2)
    board('Tongue', bark, (0, 139, 0), (182, 4, 50), .5)
    # Recess the bolt field between full-depth end caps, leaving the
    # 65 x 17 x 223 envelope clear even at the tip of the carving.
    board('Ribbon', stripe, (0, 148, 0), (196, 17, 59), 1.3)
    board('Crown', pine[2], (0, 164, 0), (159, 14, 62), 1.5)
    for s in (-1, 1):
        board('Cap', stripe, (s*104.75, 148, 0), (13.5, 17, 65), 1)
        sun((0, 126, s*28.6), 19, s)
        for x, y, size in [(-84, 154, 13), (-80, 152, 6), (-56, 141, 19),
                           (-60, 143, 6), (42, 154, 9), (87, 142, 14)]:
            fleck((x, y, s*29.5), .05, size, pine[1])
        for x, y, size in [(-64, 115, 24), (-63, 117, 10), (46, 128, 32)]:
            fleck((x, y, s*28.5), -.04, size, roof[0])
        for x in (-84, 84):
            bolt((x, 148, s*29.5), 3.6, Z*s)
            board('Mortise', roof[0], (x, 123, s*28), (13, 20, 2), .4)
            board('Wedged tenon', pine[0], (x, 123, s*29), (11, 18, 4), .8)
            board('Wedge', bark, (x+.6, 125, s*31), (1.7, 13, .65), .2,
                  Matrix.Rotation(.07, 3, 'Z'))


def staging():
    for side in (-1, 1):
        x = side*910
        for z in (-850, 850):
            board('Stilt', pine[0], (x, 478, z), (96, 1176, 96), 6)
            beam('Knee', pine[1], (x, 789, z), (x-side*282, 1073, z), 81, 75)
            if near:
                bolt((x, 1125, z/850*913), 21, Z*(z/850))
                pin(pine[3], (x, 808, z/850*899), 11, 4)
        board('Bearer', pine[0], (x, 1128, 0), (96, 124, 1700))
        board('Rim', pine[1], (0, 1128, side*862), (1970, 124, 102))
    for i in range(16 if not far else 1):
        board('Deck', rng.choice(pine), (0 if far else -930+i*124, 1216, 0),
              (1980 if far else 120, 52, 1810))
    # The walkable ladder tops, including the last one under the porch.
    for i in range(5):
        y, z = 194+213*i, 1465-125*i
        board('Tread', pine[2], (604, y, z), (640, 52, 142), 6)
        if near:
            for x in (319, 889):
                bolt((x, y, z+71), 10)
    for x in (310, 906):
        beam('Stringer', pine[0], (x, -43, 1604), (x, 1200, 875), 65, 97)
        beam('Banister', pine[1], (x, 568, 1594), (x, 1817, 861), 52, 58, 8)
        board('Newel', pine[1], (x, 278, 1594), (62, 642, 62))
        board('Newel', pine[1], (x, 1545, 843), (70, 620, 70))
        if near:
            for y, z in ((535, 1625), (1770, 878)):
                bolt((x, y, z), 13)
    for i in range(11):
        board('Paling', pine[1], (910, 1532, -840+i*152), (39, 580, 39))
    board('Rail', pine[2], (910, 1827, 0), (77, 65, 1767), 7)
    for i in range(5):
        board('Paling', pine[1], (318+i*148, 1532, -843), (38, 580, 38))
    board('Rail', pine[2], (619, 1827, -843), (650, 65, 68))
    # A seat over the mouth of the tunnel; keep the feet out of the path.
    for x in (30, 850):
        for z in (-690, 690):
            board('Foot', bark, (x, 177, z), (80, 404, 82))
        board('Apron', pine[0], (x, 385, 0), (86, 118, 1510))
    for i in range(10):
        board('Seat', red[i%4], (214, 459, -684+i*152), (1360, 30, 149))
    for z in (-690, 0, 690):
        board('Seat cleat', pine[1], (214, 433, z), (1310, 22, 68))


def cabin():
    for s in (-1, 1):
        for i in range(12):
            z = s*(841-5*(i%2))
            x = -875+i*99
            top = 3290-abs(x+330)*.87
            openings = ([(1242, 1760), (2330, top)] if 3 <= i < 9
                        else [(1242, top)])
            for bottom, end in openings:
                board('Cladding', rng.choice(red), (x, (bottom+end)/2, z),
                      (95, end-bottom, 58), rng.uniform(1.6, 3.6))
                if near:
                    for y in (bottom+42, end-49):
                        pin(iron, (x, y, z+s*29), 4, 4, Z*s, 6)
                    for _ in range(4):
                        pos = (x+rng.uniform(-40, 40),
                               bottom+rng.uniform(40, 185), z+s*29)
                        fleck(pos, pi/2, rng.uniform(14, 74), rng.choice(pine))
        z = s*841
        for x in (-916, 256):
            board('Corner', white, (x, 2006, z), (89, 1528, 100))
        for x in (-640, -20):
            board('Casing', white, (x, 2045, s*885), (54, 570, 49))
        board('Drip cap', white, (-330, 2356, s*891), (728, 56, 80))
        board('Sill', white, (-330, 1734, s*916), (762, 58, 145))
        board('Mullion', white, (-330, 2045, z), (32, 570, 53))
        board('Transom', white, (-182, 2045, z), (270, 28, 40))
        if not far:
            # Left light swung open around its outer stile.
            turn = Matrix.Rotation(-s*1.18, 3, 'Y')
            for dx, dy, w, h in [(16, 0, 32, 560), (276, 0, 32, 560),
                                 (146, 0, 230, 26), (146, 260, 230, 40),
                                 (146, -260, 230, 40)]:
                at = V((-618, 2045, s*918))+turn @ V((dx, dy, 0))
                board('Casement', white, at, (w, h, 34), 2, turn)
            for y in (1850, 2240):
                board('Hinge', iron, (-623, y, s*917), (21, 66, 23))
        sun((-330, 2720, s*878), 208, s)
        if near:
            pin(gold, (-330, 2720, s*912), 62, 33, Z*s, 24)
            for x in (-360, -300):
                pin(bark, (x, 2720, s*929), 5, 3)
    for x in (-918, 266):
        for i in range(16):
            z = -750+100*i
            bottom = 2480 if x > 0 and 250 <= z <= 750 else 1242
            board('Cladding', rng.choice(red), (x, (bottom+2760)/2, z),
                  (56, 2760-bottom, 98), 2.5)
        board('Wall plate', pine[0], (x, 2760, 0), (90, 85, 1850))
    for s in (-1, 1):
        turn = Matrix.Rotation(-s*atan2(.87, 1), 3, 'Z')
        ridge = V((-330, 3300, 0))
        def slope(u, h, z):
            return ridge+turn @ V((s*u, h, z))
        board('Sarking', roof[0], slope(503, 0, 0), (1006, 52, 2030), 3, turn)
        if near:
            for row in range(8):
                off = 86*(row%2)
                for col in range(12+row%2):
                    a = max(-1032, -1032+col*172-off)
                    b = min(1032, -860+col*172-off)
                    board('Shake', rng.choice(roof),
                          slope(64+row*126, rng.uniform(35, 42), (a+b)/2),
                          (132, 25, b-a-3), 2, turn)
        for face in (-1, 1):
            board('Bargeboard', white, slope(496, -4, face*1042),
                  (1044, 110, 64), 5, turn)
            if near:
                for u in (84, 846, 970):
                    pin(iron, slope(u, -4, face*1074), 7, 6)
    board('Ridge cap', roof[0], (-330, 3350, 0), (116, 75, 2160), 12)


for lod, name in enumerate(('house', 'house_mid', 'house_far')):
    near, far = lod == 0, lod == 2
    root = kit(name, lod*4)
    site = Matrix.Rotation(-.067, 3, 'Y')
    staging()
    cabin()

# Face down -X in the road frame. The parent transform previews the 4x
# garden placement but is removed by export_model, including its scale.
near = True
site = Matrix.Rotation(-pi/2, 3, 'Y')
for cut in (False, True):
    root = kit('gate_cutaway' if cut else 'gate', -2 if cut else -.35)
    root.location.y = -1.23
    root.rotation_euler.z = pi/2
    root.scale = (4, 4, 4)
    gateway(cut)

bpy.ops.wm.save_as_mainfile(filepath=str(Path(__file__).resolve().parents[2]
                                       / 'models/k5_house.blend'), compress=True)
