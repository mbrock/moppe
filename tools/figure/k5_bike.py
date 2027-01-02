"""The Little Country's K5. Run from the repository root:

    nix run .#blender -- -b -P tools/figure/k5_bike.py
    nix run .#blender -- -b models/k5_bike.blend -P \
        tools/figure/export_model.py -- k5_bike_model

Rebody the MX on its original rolling chassis. All dimensions below are in
the unscaled bike's metres. The game scales the complete rig and rider.
"""

import math
import os
import random
import sys

import bpy

sys.path.insert(0, os.path.dirname(__file__))
from bike import (
    FORK,
    FRONT,
    GRIP,
    HEAD,
    LIGHT,
    ORIGIN,
    PIVOT,
    REAR,
    Group,
    drum,
    mirror,
    panel,
    radial,
    ring,
    sections,
)
from shapes import FORWARD, RIGHT, UP, Cage, V, loft, material


class Kit(Group):
    def __init__(self, name, origin=ORIGIN):
        self.body = bpy.data.objects[name]
        self.origin = origin
        self.mats = bpy.data.materials


def finish(name, colour, metal, rough, coat, tag, grain):
    # Principled values and the detail swatch survive the Arrow export.
    # For Cycles use object-space grain across the castings.
    m = material(name, [c / 255 for c in bytes.fromhex(colour)],
                 metallic=metal, roughness=rough, coat=coat)
    m['moppe_surface'] = tag
    nodes, link = m.node_tree.nodes, m.node_tree.links.new
    bsdf = nodes['Principled BSDF']
    tex = nodes.new('ShaderNodeTexCoord')
    noise = nodes.new('ShaderNodeTexNoise')
    noise.inputs['Scale'].default_value = grain
    noise.inputs['Detail'].default_value = 4
    link(tex.outputs['Object'], noise.inputs['Vector'])
    bump = nodes.new('ShaderNodeBump')
    bump.inputs['Distance'].default_value = .00065
    bump.inputs['Strength'].default_value = .34
    link(noise.outputs['Fac'], bump.inputs['Height'])
    link(bump.outputs['Normal'], bsdf.inputs['Normal'])
    for key, spread in [('Base Color', .18), ('Roughness', .35)]:
        ramp = nodes.new('ShaderNodeValToRGB')
        base = m.diffuse_color[:3] if key == 'Base Color' else [rough] * 3
        for stop, factor in zip(ramp.color_ramp.elements, [1-spread, 1+spread]):
            stop.color = (*[v * factor for v in base], 1)
        link(noise.outputs['Fac'], ramp.inputs['Fac'])
        link(ramp.outputs[0], bsdf.inputs[key])


def coachwork(g):
    g.add('Petrol tank', 'tangerine', sections([
        (-.099, .492, .055, .033), (-.065, .493, .116, .066),
        (.012, .501, .137, .089), (.172, .515, .138, .119),
        (.242, .515, .131, .117), (.313, .521, .077, .070),
        (.321, .524, .042, .036)]), levels=2)
    g.bar('Filler neck', 'charcoal', [(0, .609, .198), (0, .632, .198)], .04)
    g.bar('Petrol cap', 'steel', [(0, .628, .198), (0, .648, .198)], .044, 32)
    for i in range(24):
        a = i * math.tau / 24
        p = V((.044 * math.cos(a), .638, .198 + .044 * math.sin(a)))
        g.bar('Knurl', 'alloy', [p-UP*.008, p+UP*.008], .002, 5)
    g.add('Seat pan', 'foam', sections([
        (-.666, .538, .051, .027), (-.607, .534, .10, .052),
        (-.33, .51, .105, .041), (-.13, .505, .092, .044),
        (-.065, .51, .081, .039), (-.044, .51, .055, .024)]), levels=2)
    for i in range(15):
        z = -.61 + .037*i
        h = .553 + .12 * (z+.195)**2
        w = .102 - .018 * (i/14)**3
        g.add('Quilt', 'foam', sections([(z+dz, h-.016, w, d)
              for dz, d in [(-.021, .014), (-.017, .021),
                            (.017, .021), (.021, .014)]]), levels=1)
    g.add('Rear mudguard', 'porcelain', sections([
        (-.932, .36, .064, .009), (-.90, .424, .085, .014),
        (-.804, .492, .098, .018), (-.645, .507, .105, .018),
        (-.482, .488, .105, .017), (-.352, .432, .081, .012)]), levels=2)
    g.box('Lucas housing', 'rubber', (0, .465, -.878), (.141, .074, .082), .016)
    g.box('Stop lens', 'stop', (0, .468, -.915), (.119, .056, .034), .011)
    g.bar('Luggage rail', 'steel', [(-.094, .505, -.529), (-.099, .574, -.69),
          (-.085, .576, -.738), (-.058, .575, -.758), (.058, .575, -.758),
          (.085, .576, -.738), (.099, .574, -.69), (.094, .505, -.529)],
          .011, 10, UP)
    for s in (-1, 1):
        g.bar('Rear bracket', 'steel', [(s*.099, .574, -.69),
              (s*.079, .495, -.674)], .009)
        g.bar('Main tube', 'tangerine', [(s*.021, .51, .346),
              (s*.057, .42, .261), (s*.086, .391, .035),
              (s*.093, .165, -.113), (s*.091, .045, -.129)], .019, 12)
        g.bar('Seat welt', 'grip', [(s*w, y, z) for w, y, z in [
            (.056, .539, -.657), (.097, .523, -.603), (.105, .506, -.37),
            (.099, .502, -.21), (.086, .51, -.091)]], .0038, 6, UP)
        # Printed oval with a Swedish pennant and the two speed stripes.
        for x, scale, colour in [(.137, 1, 'porcelain'), (.138, .94, 'frame'),
                                 (.139, .88, 'porcelain')]:
            panel(g, 'Tank badge', colour, s, x, [
                (.117 + .133*scale*math.cos(a),
                 .505 + .052*scale*math.sin(a) + .008*math.cos(a))
                for a in (i * math.tau/32 for i in range(32))],
                .025 if scale == 1 else .0015, .001 if scale == 1 else 0)
        for x, colour, z, w, h in [(.14, 'blue', .182, .052, .032),
                                   (.141, 'signal', .187, .007, .032),
                                   (.141, 'signal', .182, .052, .007)]:
            g.box('Pennant', colour, (s*x, .51, z), (.0015, h, w))
        for y, length in [(.511, .104), (.497, .089)]:
            panel(g, 'Coach line', 'frame', s, .141, [
                (.143, y), (.143, y+.008), (.143-length, y-.003)], .002, 0)
        panel(g, 'Race plate', 'porcelain', s, .127, [
            (-.466, .413), (-.444, .449), (-.223, .457), (-.198, .449),
            (-.181, .414), (-.185, .335), (-.22, .281), (-.264, .27),
            (-.34, .275), (-.384, .302)], .031, .012)
        panel(g, 'Five', 'ink', s, .1285, [(-.307-s*(x+.14*y), .365+y)
              for x, y in [(-.044, .07), (.049, .07), (.049, .043), (-.015, .043),
              (-.018, .018), (.009, .022), (.034, .016), (.05, .001), (.054, -.029),
              (.046, -.054), (.024, -.07), (-.015, -.073), (-.041, -.06),
              (-.052, -.036), (-.019, -.033), (-.008, -.047), (.011, -.045),
              (.021, -.033), (.021, -.014), (.009, -.003), (-.009, -.004),
              (-.019, -.013), (-.048, -.01)]], .003, 0)
        for z, y in [(-.218, .419), (-.422, .421), (-.264, .295)]:
            g.bar('Plate rivet', 'steel', [
                  (s*.126, y, z), (s*.133, y, z)], .008, 6)


def motor(g):
    # Narrow iron cylinder with deep spaces between the aluminium fins.
    axis = V((0, 1, .29)).normalized()
    axes = RIGHT, axis, RIGHT.cross(axis)
    base = V((0, .175, .088))
    g.bar('Cylinder', 'cast', [base, base+axis*.15], .063, 16)
    for i in range(9):
        d = .176+.006*math.sin(i*.4)
        g.box('Cooling fin', 'alloy', base+axis*(.022+i*.014),
              (d, .006, d), .0025, axes)
    g.box('Cylinder head', 'alloy', base+axis*.151, (.17, .025, .17), .011, axes)
    for i in range(-3, 4):
        g.box('Head fin', 'rim', base+axis*.173+RIGHT*i*.023,
              (.009, .046-.002*i*i, .155), .004, axes)
    g.bar('Plug boot', 'rubber', [(-.032, .34, .141), (-.032, .386, .141),
          (-.032, .392, .135), (-.032, .392, .117)], .013)
    g.bar('Ignition lead', 'charcoal', [(-.032, .392, .121), (-.036, .394, .092),
          (-.042, .386, .065), (-.045, .373, .043), (-.045, .37, .016),
          (-.036, .382, -.003), (-.025, .425, -.018)], .005)
    g.bar('Intake stub', 'rubber', [(0, .286, .074), (0, .28, -.114)], .028, 12)
    for name, colour, lo, hi, r in [('Bowl', 'magnesium', .222, .25, .037),
                                    ('Carb', 'alloy', .25, .315, .033),
                                    ('Tap', 'brass', .314, .329, .024)]:
        g.bar(name, colour, [(0, lo, -.018), (0, hi, -.018)], r, 14)
    g.bar('Fuel line', 'brass', [(0, .326, -.018), (-.011, .343, -.021),
          (-.014, .355, -.045), (-.014, .375, -.055), (-.014, .468, -.055)], .006)
    g.add('Gear cover', 'rim', sections([
        (-.094, .088, .113, .023), (-.076, .088, .139, .069),
        (.053, .09, .152, .102), (.123, .09, .14, .083), (.158, .09, .107, .032)]),
        levels=2)
    arm = Kit('swingarm', PIVOT)
    for s in (-1, 1):
        for y in [.074, .087]:
            g.bar('Cast rib', 'steel', [(s*.136, y, -.042), (s*.146, y, .04),
                  (s*.138, y, .092)], .003)
        for z, y in [(-.049, .119), (-.05, .059), (.086, .138), (.087, .045)]:
            g.bar('Case screw', 'titanium', [
                  (s*.115, y, z), (s*.14, y, z)], .007, 6)
        g.bar('Pivot lug', 'frame', [PIVOT+RIGHT *
              s*.077, PIVOT+RIGHT*s*.114], .038, 14)
        arm.bar('Swingarm', 'tangerine', [PIVOT+RIGHT*s*.096,
                REAR+RIGHT*s*.099], .019, 12)
        g.bar('Plate ear', 'frame', [
              (s*.101, .441, -.331), (s*.105, .388, -.342)], .014)


def front_end(g):
    g.add('Pressed mudguard', 'porcelain', sections([
        (.292, .337, .056, .011), (.334, .414, .085, .016),
        (.446, .462, .09, .019), (.61, .473, .096, .020),
        (.77, .435, .092, .018), (.856, .368, .081, .015),
        (.901, .293, .057, .008)]), levels=2)
    g.add('Lamp bucket', 'tangerine', loft([(LIGHT + FORWARD*d, r, r)
          for d, r in [(-.127, .023), (-.084, .069), (-.028, .078), (-.012, .074)]],
        RIGHT, 28))
    for colour, start, end, r in [('steel', -.03, .003, .079),
                                  ('glass', .002, .005, .068),
                                  ('headlamp', .005, .007, .062)]:
        g.bar('Headlight', colour, [
              LIGHT+FORWARD*start, LIGHT+FORWARD*end], r, 32)
    for i in range(-6, 7):
        p = LIGHT + FORWARD*.007 + RIGHT*i*.009
        dy = UP * math.sqrt(.062**2 - (i*.009)**2)
        g.bar('Lens flute', 'brass', [p-dy, p+dy], .001, 4)
    for s in (-1, 1):
        p = FRONT + RIGHT * s*.095
        g.add('Gaiter', 'rubber', loft([(p + FORK*(.246 + .02*i + d), r, r)
              for i in range(11) for d, r in [(0, .032), (.006, .043),
                                              (.013, .043)]], RIGHT, 16))
        g.bar('Fork crown', 'tangerine', [p+FORK*.47, p+FORK*.664], .033, 16)
        g.bar('Lamp ear', 'alloy', [p+FORK*.628, (s*.062, .568, .441)], .013)
        g.bar('Indicator', 'signal', [(s*.119, .528, .389),
              (s*.136, .528, .389)], .024, 16)
        g.bar('Bar bend', 'steel', [(s*x, y, z) for x, y, z in [
              (.107, .693, .257), (.136, .697, .254), (.152, .707, .25),
              (.174, .746, .235), (.193, .767, .223), (.213, .775, .215),
              (.25, .777, .202), (.375, .777, .16)]], .015, 12, UP)
        g.bar('Control cable', 'rubber', [(s*(.24-.17*t),
              .78+.35*t-.58*t*t, .226+.139*t) for t in [i/16 for i in range(17)]],
              .0045, 6, FORWARD)
        g.bar('Brake lever', 'steel', [(s*x, y, z) for x, y, z in [
              (.24, .777, .22), (.25, .78, .25), (.268, .774, .258),
              (.314, .768, .245), (.385, .751, .218)]], .006, 8, UP)
        g.add('Lever ball', 'steel', drum(V((s*.385, .751, .218)),
              [(-.009, .004), (-.005, .01), (.005, .01), (.009, .004)], 10))
        axis = V((s, 0, -.335)).normalized()
        for i in range(12):
            a = mirror(GRIP, s) + axis*(.010*i-.052)
            g.bar('Grip rib', 'rubber', [a, a+axis*.005], .022, 12)


def wheels(g, front):
    # Round the blocks and leave a few sun-bleached patches of dried dirt
    # on their top faces. Keep the existing rolling envelope and spoke dish.
    for o in g.body.children:
        if o.name.startswith(('Shoulder knobs', 'Drive blocks')):
            bevel = o.modifiers.new('Broken edges', 'BEVEL')
            bevel.width = .0016
            bevel.segments = 1
            o.data.materials.append(g.mats['dust'])
            for poly in o.data.polygons:
                if poly.index % 10 == 9 and poly.index // 10 % 7 == 1:
                    poly.material_index = 1
    if front:
        g.add('Drum brake', 'alloy', drum(FRONT, [(-.072, .03), (-.061, .069),
              (-.052, .079), (-.041, .079), (-.036, .042)], 32))
        g.add('Brake lip', 'steel', ring(FRONT-RIGHT*.054, .076, .003, .003))
        for i in range(8):
            p = FRONT+radial(i*math.tau/8)*.061
            g.bar('Hub stud', 'titanium', [p-RIGHT*.059, p-RIGHT*.066], .005, 6)
    for s in (-1, 1):
        at = g.origin + RIGHT*s*(.041 if front else .051)
        radius = .242 if front else .23
        g.add('Mould line', 'grip', ring(at, radius, .0017, .0018, 56, 5))
        p = g.origin + RIGHT*s*.018
        g.bar('Valve', 'brass', [p+UP*(radius-.068), p+UP*(radius-.032)], .004)


def weather():
    # Small enamel losses on the finished curved surfaces. Keep each chip
    # on the same moving assembly, so it survives export and steering.
    rng = random.Random(505)
    graph = bpy.context.evaluated_depsgraph_get()
    for name, count, colour in [('Petrol tank', 115, 'alloy'),
                                ('Pressed mudguard', 135, 'dust'),
                                ('Rear mudguard', 100, 'dust'),
                                ('Race plate', 40, 'dust'),
                                ('Race plate.001', 40, 'dust'),
                                ('Swingarm', 40, 'alloy'),
                                ('Swingarm.001', 40, 'alloy')]:
        obj = bpy.data.objects[name]
        mesh = obj.evaluated_get(graph).data
        cage = Cage()
        for tri in rng.choices(mesh.loop_triangles,
                               weights=[t.area for t in mesh.loop_triangles],
                               k=count):
            a, b, c = [mesh.vertices[i].co for i in tri.vertices]
            p = a.lerp(b, rng.random()).lerp(c, rng.random())
            n = tri.normal
            u = (a-b).normalized() * rng.uniform(.001, .006)
            v = n.cross(u) * rng.uniform(.15, .65)
            start = len(cage.verts)
            for x, y in [(-1, 0), (0, -1), (1, .2), (.38, .45), (0, 1)]:
                q = p + n*.00045 + u*x + v*y
                cage.verts.append(V((q.x, q.z, -q.y)))
            cage.faces.append(list(range(start, start+5)))
        Kit(obj.parent.name).add('Stone chips', colour, cage, smooth=False)


def distant(coll):
    # Keep the rig identical; share the small moving parts. Strip detail
    # before decimating so the silhouette wins over stitching and hardware.
    for key in ['chassis', 'steering', 'front_wheel', 'rear_wheel', 'swingarm']:
        src = bpy.data.objects[key]
        dst = src.copy()
        dst.name = dst['moppe_mesh'] = key + '_far'
        if 'moppe_point' in dst:
            del dst['moppe_point']
        coll.objects.link(dst)
        for obj in src.children:
            if obj.name.startswith(('Knurl', 'Lens flute', 'Quilt', 'Grip rib',
                                    'Plate rivet', 'Mould line', 'Valve', 'Nipples', 'Rotor vents',
                                    'Case screw', 'Cleat', 'Shoulder knobs', 'Links', 'Weld',
                                    'Head fin', 'Hub stud', 'Cast rib', 'Lever ball',
                                    'Sidewall bead', 'Bead lips', 'Heat slot', 'Stone chips')):
                continue
            o = obj.copy()
            o.parent = dst
            coll.objects.link(o)
            o.hide_render = True
            o.hide_set(True)
            o.modifiers.clear()
            if len(o.data.polygons) > 30:
                o.modifiers.new('Distant', 'DECIMATE').ratio = .38


def build():
    root = os.path.abspath(os.path.join(
        os.path.dirname(__file__), '../../models'))
    bpy.ops.wm.open_mainfile(filepath=os.path.join(root, 'bike.blend'))
    bpy.context.preferences.filepaths.save_version = 0
    bpy.data.objects['chassis'].users_collection[0].name = 'K5 • The Little Country'
    for key, remove in {
        'chassis': ('Airbox', 'Bolt', 'Breather', 'Cap', 'Cell', 'Coolant', 'Dzus',
                    'Filler', 'Forged spar', 'Grab strap', 'Grip rib', 'Kick',
                    'Louvre', 'Lower scoop', 'Number board', 'Race 17', 'Radiator',
                    'Rear cowl', 'Return', 'Saddle', 'Shroud', 'Slip', 'Speed flash',
                    'Stop', 'Strap mount', 'Sun', 'Sweep', 'Tail underside', 'Tank',
                    'Cooling fin', 'Barrel', 'Clutch', 'Ignition', 'Lip', 'Hex socket',
                    'Throttle body', 'Intake', 'Seal', 'Heel plate', 'Undertray'),
        'steering': ('Accent', 'Bark buster', 'Cowl', 'Crest', 'Daylight', 'Fender',
                     'Guard stripe', 'Handguard', 'Mask', 'Plate', 'Projector',
                     'Race 17', 'Stud', 'Underside', 'Pad', 'Tie', 'Brace', 'Riser',
                     'Hydraulics', 'Lever', 'Dashboard', 'Display', 'Tach', 'Upper hose'),
        'fork_sliders': ('Fork flash', 'Guard', 'Speed lines', 'Brake', 'Lower hose'),
        'front_wheel': ('Disc spider', 'Rotor'),
        'swingarm': ('Swingarm', 'Chain skate', 'Recess')
    }.items():
        for o in bpy.data.objects[key].children:
            if o.name.startswith(remove) or o.name in ('Tail', 'Head'):
                bpy.data.objects.remove(o, do_unlink=True)
    for args in [('tangerine', 'ac1c0c', .12, .25, .6, 'metal', 230),
                 ('frame', '851e15', .38, .36, .3, 'metal', 110),
                 ('porcelain', 'ffe5b0', .05, .36, .45, 'plain', 190),
                 ('rim', 'c4bbb0', .85, .24, .12, 'metal', 200),
                 ('foam', '241e1d', 0, .54, .06, 'leather', 320),
                 ('ink', '1c1715', .05, .42, .12, 'plain', 175),
                 ('rubber', '231f1c', 0, .81, 0, 'leather', 215),
                 ('grip', '39322e', 0, .65, .05, 'leather', 250),
                 ('lug', '322b25', 0, .74, 0, 'leather', 200),
                 ('dust', '564637', 0, .86, 0, 'plain', 100),
                 ('blue', '074783', .05, .41, .1, 'plain', 150)]:
        finish(*args)
    for obj in bpy.data.objects:
        if obj.name.split('.')[0] in ('Cradle', 'Swingarm', 'Seat rails',
                                      'Tail stay', 'Downtube'):
            obj.data.materials[0] = bpy.data.materials['tangerine']
        if obj.name.startswith(('Coil', 'Handlebar')) or (obj.name.startswith(
                ('Grip', 'Stanchion')) and obj.active_material.name in ('blue', 'frame')):
            obj.data.materials[0] = bpy.data.materials['steel']
    coachwork(Kit('chassis'))
    motor(Kit('chassis'))
    front_end(Kit('steering', HEAD))
    wheels(Kit('front_wheel', FRONT), True)
    wheels(Kit('rear_wheel', REAR), False)
    weather()
    coll = bpy.data.collections.new('K5 • distance')
    bpy.context.scene.collection.children.link(coll)
    distant(coll)
    bpy.ops.outliner.orphans_purge(do_recursive=True)
    bpy.ops.wm.save_as_mainfile(filepath=os.path.join(root, 'k5_bike.blend'),
                                compress=True)


if __name__ == '__main__':
    build()
