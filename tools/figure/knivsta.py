"""Build both walkers and their Arrow assets on the gardener's rest rig.

nix run .#blender -- -b --factory-startup --python-exit-code 1 -P tools/figure/knivsta.py
"""
from math import atan2, cos, pi, sin, sqrt, tau
from pathlib import Path
from random import Random
import sys

import bpy

HERE = Path(__file__).resolve().parent
ROOT = HERE.parent.parent
sys.path.insert(0, str(HERE))

from gardener_body import arms, legs
from gardener_clothes import belt, shirt_weight, tee
from gardener_export import export
from gardener_face import PROFILE, eyes_and_ears, neck, portrait, surface
from gardener_form import (PALETTE, SIDES, Studio, V, Y, Z, curve, gauss,
                           mix_bones, paint, power, rings, section, smooth)


def spectacles(s):
    s.group = 'shades'
    for side, _ in SIDES:
        rim = []
        for i in range(48):
            a = tau*i/48
            u, v = power(sin(a), .96 if s.marcel else .85), power(cos(a), .83)
            x = .036+.028*u+.002*v
            h = 1.680+.021*v+.004*u*(not s.marcel)
            rim.append(V((side*x, h, .114-.012*u-.007*u*u)))
        s.wire('Acetate', 'ink', rim, [.00225+.00065*cos(tau*i/48)
                                      for i in range(48)], 'head', 8, Z, True)
        hinge = rim[10]
        path = [hinge, (.070*side, 1.689, .091), (.075*side, 1.686, .061),
                (.077*side, 1.673, .008), (.078*side, 1.666, -.009),
                (.075*side, 1.651, -.018)]
        path = curve(path, 3)
        s.wire('Temple', 'ink', path, [(.0035, .0022)]*len(path), 'head', 8, Y)
        s.oval('Pin', 'silver', hinge+Z*.002, (.0015, .001, .001), 'head')
    bridge = [(.011*t, 1.688-.004*t*t, .122-.003*t*t)
              for t in (i/6 for i in range(-6, 7))]
    s.wire('Bridge', 'ink', bridge, .0023, 'head', 8)


def hair(s):
    # Loft the combed hair from a separate hairline around the skull.
    # Marcel's horseshoe leaves the dome open between the temples.
    def root(a, t):
        front = max(0, cos(a))
        low = 1.641+.063*cos(a)+.043*front+.029*gauss(abs(a)-1.58, .36)
        high = 1.792
        if s.marcel:
            high = 1.744-.045*front-.031*gauss(abs(a)-1.10, .19)
            low = min(low, high-.005)
            a += .25*t*sin(a)
        y = low+(high-low)*t
        if not s.marcel:
            # Comb from the brow past the temples into the knot, rather
            # than letting the locks converge vertically on the crown.
            h = (low-1.68)/.112
            d = V((sin(a), h/sqrt(1-h*h), cos(a)))
            d = d.lerp(V((0, .22, -1)), t).normalized()
            a = atan2(d.x, d.z)
            y = 1.68+.112*d.y
        row = next(i for i, r in enumerate(PROFILE) if r[0] >= min(y, 1.792))
        p, q = PROFILE[row-1], PROFILE[row]
        f = (y-p[0])/(q[0]-p[0])
        w, back, face = [u+(v-u)*f for u, v in zip(p[1:], q[1:])]
        r = .001+.006*sin(pi*t)+.0008*cos(39*a+4*t)
        return V(((w+r)*sin(a), y+.005*sin(pi*t),
                  (back+face)/2+((face-back)/2+r)*cos(a)))

    s.group = 'hair'
    start = 1.10 if s.marcel else 0
    if not s.marcel:
        cap = rings([j/22 for j in range(22)], 86, lambda t, a: root(a, t))
        s.add('Underlayer', cap, 'hair_shade', 'head')
    for sign, _ in SIDES:
        for i in range(44):
            a = start+(pi-start)*i/43
            path = [root(sign*a, j/22) for j in range(23)]
            key = ('hair', 'hair_sun', 'hair', 'hair_shade', 'hair')[i % 5]
            s.wire('Comb', key, path, [.001+.005*sin(pi*j/22)**.45
                                      for j in range(len(path))], 'head', 6)
    s.group = 'hat'
    if not s.marcel:
        centre = V((.004, 1.703, -.121))
        s.oval('Knot', 'hair', centre, (.045, .046, .039), 'head', 24, 16)
        for i in range(19):
            a = tau*i/19
            path = [centre+V((.044*cos(a+t)*cos(t), .046*sin(a+t)*cos(t),
                              .040*sin(t))) for t in (j*.16 for j in range(-9, 9))]
            s.wire('Twist', 'hair_sun' if i % 3 else 'hair_shade', path,
                   .003, 'head')
        return

    # A clipped beard follows the jaw key, including the salt at the chin.
    head = s.layers['smile'].objects['Portrait'].data
    index = len(head.materials)
    for key in ('stubble', 'pepper'):
        head.materials.append(paint(key))
    rng = Random(12)
    for poly in head.polygons:
        x, z, y = poly.center
        line = 1.604+.047*(abs(x)/.07)**2-.005*gauss(x, .014)
        if y < line and z < .019:
            poly.material_index = index+int(rng.random() < .29)
    for side, _ in SIDES:
        line = [surface(side*.031*t, 1.626-.013*t**2)+Z*.001
                for t in (j/14 for j in range(15))]
        s.wire('Moustache', 'hair', line, [.002+.002*sin(pi*i/14)
                                           for i in range(15)], 'head', 9)


def features(s):
    neck(s)
    portrait(s)
    for side, _ in SIDES:
        eyes_and_ears(s, side)
    spectacles(s)
    hair(s)
    # Apply the same sculpt to the neutral and open mouth and to details
    # laid on the skin. Keep the neck seam on the shirt's original ring.
    for part in ('smile', 'eyes', 'face', 'hair', 'hat', 'shades'):
        for obj in list(s.layers[part].objects):
            if s.marcel and obj.name.startswith(('Stud', 'Drop', 'Silver', 'Chain')):
                bpy.data.objects.remove(obj, do_unlink=True)
                continue
            mesh = obj.data
            sets = [mesh.vertices]
            if mesh.shape_keys:
                sets.extend(key.data for key in mesh.shape_keys.key_blocks)
            for points in sets:
                for v in points:
                    x, z, y = v.co
                    if part == 'eyes' and not obj.name.startswith('Brow'):
                        # Bend both lids and the whites around the eye socket.
                        z += .49*(abs(x)-.031)-.0016
                    jaw = gauss(y-1.593, .035)
                    nose = gauss(y-1.651, .027)*gauss(x, .014)*smooth(-.08, -.11, z)
                    if s.marcel:
                        x *= 1+.055*smooth(1.49, 1.55, y)+.14*jaw+.13*gauss(y-1.55, .032)
                        z -= .007*nose+.006*jaw
                        y -= .009*jaw+.002*gauss(y-1.615, .012)*gauss(x, .019)
                    else:
                        grin = gauss(y-1.615, .014)*smooth(-.065, -.093, z)
                        x *= 1-.067*jaw+.15*grin
                        y += .006*grin*gauss(abs(x)-.029, .014)
                        z -= .002*nose
                    v.co = x, z, y


def sportswear(s, strip, shape, weights, side, tag):
    thigh, foot = 'thigh.'+tag, 'foot.'+tag
    hem = 21 if s.marcel else 5
    s.add('Lower leg', section(strip[:hem+2], 20, shape), 'skin', weights)
    rows = [(y, x, z, w+.005, d+.005) for y, x, z, w, d in strip[hem:-2]]
    if s.marcel:
        rows = [(y, x, z, .092, .102) for y, x, z, w, d in rows]
    rows += [(.87, side*.092, -.002, .102, .114),
             (.92, side*.081, -.002, .104, .108),
             (.975, side*.064, -.002, .089, .088),
             (.995, side*.055, -.002, .083, .080)]

    def bind(p):
        if p.y < .7:
            return weights(p)
        return mix_bones(thigh, 'pelvis', smooth(.76, .93, p.y))

    cloth = section(rows, 28, None if s.marcel else shape)
    s.add('Walking shorts' if s.marcel else 'Capris', cloth, 'shorts', bind)
    s.wire('Turn-up', 'binding', cloth.verts[:28], .003, bind, 6, Y, True)
    s.wire('Flatlock', 'binding', cloth.verts[7*side % 28::28], .0018, bind)
    s.group = 'feet'
    x = .110*side
    s.add('Sock', section([(.06, x, 0, .036, .045),
                           (.155, x, -.005, .035, .044)]), 'ink', weights)
    for key, profile in [('rubber', [(0, .053, .139), (.01, .059, .146),
                                     (.028, .060, .146), (.035, .058, .145)]),
                         ('upper', [(.032, .057, .144), (.049, .055, .139),
                                      (.062, .053, .130), (.088, .046, .091),
                                      (.112, .040, .055)])]:
        rows = [(y, x, d-.069, w, d) for y, w, d in profile]
        s.add('Trainer', section(rows, 32, exponent=.72), key, foot)
    for i in range(5):
        y, z = .111-i*.007, .051+i*.021
        path = [(x+.036*t, y-.014*t*t, z+.006*t*(-1)**i)
                for t in (-1, -.5, 0, .5, 1)]
        s.wire('Lace', 'leather_worn', path, .002, foot)


def pack(s):
    s.group = 'belt'
    rows = [(1.006, 0, -.19, .121, .055), (1.025, 0, -.202, .153, .083),
            (1.129, 0, -.202, .161, .088), (1.313, 0, -.206, .162, .085),
            (1.423, 0, -.195, .153, .079), (1.481, 0, -.199, .164, .056)]

    def crease(p, a):
        p.z += .005*sin(12*a+8*p.y)+.003*cos(6*a+55*p.y)
        p.y += .008*sin(a*3)
        return p

    bag = section(curve(rows, 4), 36, crease, exponent=.46)
    s.add('Canvas', bag, 'canvas', 'chest')
    s.box('Rolled top', 'canvas', (0, 1.476, -.209), (.338, .052, .107),
          'chest', .021)
    for side, _ in SIDES:
        line = [(side*x, y, z) for x, y, z in [
            (.116, 1.385, -.178), (.105, 1.471, -.083), (.114, 1.484, .001),
            (.112, 1.451, .089), (.116, 1.354, .123), (.143, 1.254, .096),
            (.182, 1.163, .037), (.183, 1.111, -.057), (.129, 1.067, -.176)]]
        line = curve(line, 4)
        s.wire('Webbing', 'saddle_edge', line, [(.024, .007)]*len(line),
               'chest', 10)
        s.box('Slide', 'patina', line[16], (.054, .032, .017), 'chest', .004)
        s.wire('Piping', 'saddle', bag.verts[side*13 % 36::36], .003, 'chest')
        s.box('Tab', 'saddle_edge', (side*.087, 1.415, -.287),
              (.029, .142, .015), 'chest', .005)


def top(s):
    tee(s, polo=True, straight=s.marcel)
    s.group = 'collar'
    if not s.marcel:
        def fold(t, a):
            edge = s.neckline(a)
            lip = V((.094*sin(a), 1.542-.063*max(0, cos(a))**4, .092*cos(a)))
            return edge.lerp(lip, t)
        collar = rings([0, .28, .75, 1], 64, fold)
        s.add('Standing collar', collar, 'jersey', 'chest')
        s.wire('Collar edge', 'jersey_edge', collar.verts[-64:], .0025,
               'chest', 6, Y, True)
    for side, tag in SIDES:
        line = [(side*x, y, z) for x, y, z in [(.008, 1.361, .131),
                (.008, 1.399, .120), (.010, 1.438, .087)]]
        s.wire('Placket', 'jersey_dark', curve(line), .004, shirt_weight)
        if s.marcel:
            s.group = 'arms'
            rows = [(.928, .285, .057, .031, .038), (.969, .281, .047, .032, .041),
                    (1.077, .265, .022, .045, .052), (1.169, .255, 0, .043, .049),
                    (1.27, .232, -.005, .049, .056), (1.355, .217, -.004, .052, .059)]
            sleeve = section([(y, x*side, z, w, d) for y, x, z, w, d in curve(rows, 5)],
                             24, lambda p, a: p+V((sin(a), 0, cos(a)))*.0025*sin(136*p.y+3*a))
            s.add('Long sleeve', sleeve, 'jersey', lambda p: mix_bones(
                'forearm.'+tag, 'upper_arm.'+tag, smooth(1.115, 1.229, p.y)))
            s.wire('Wrist binding', 'jersey_edge', sleeve.verts[:24], .003,
                   'forearm.'+tag, 6, Y, True)
            s.group = 'collar'
    for y, z in [(1.376, .132), (1.407, .120)]:
        s.oval('Button', 'patina', (0, y, z), (.005, .005, .002), 'chest')
    if s.marcel:
        pack(s)
    else:
        belt(s, tools=False)


def build(name):
    bpy.ops.wm.read_factory_settings(use_empty=True)
    bpy.context.preferences.filepaths.save_version = 0
    s = Studio(ROOT/'models/hiker.blend')
    s.rig['model'] = name
    s.marcel = name == 'marcel'
    PALETTE.update(ink=('17171d', 'plain'), rubber=('29292b', 'plain'),
                   upper=('765336' if s.marcel else '222328', 'leather'),
                   canvas=('c39156', 'twill'), stubble=('74564b', 'hair'),
                   pepper=('896e60', 'hair'), iris=('597882', 'plain'))
    colours = (('523931', '42312c', '705341', '216b99', '3784ab', '15476a',
                '374635', '53604a', '79583a') if s.marcel else
               ('c69c61', 'ac7e4b', 'ddbb7e', '24242a', '38383b', '19191f',
                '202028', '38383e', '657383'))
    for key, rgb in zip(('hair', 'hair_shade', 'hair_sun', 'jersey', 'jersey_edge',
                         'jersey_dark', 'shorts', 'binding', 'leather'), colours):
        PALETTE[key] = rgb, PALETTE[key][1]
    for side, tag in SIDES:
        legs(s, side, tag, sportswear=sportswear)
        arms(s, side, tag)
    top(s)
    features(s)
    bpy.context.view_layer.update()
    bpy.data.orphans_purge(do_recursive=True)
    bpy.ops.wm.save_as_mainfile(filepath=str(ROOT/f'models/{name}.blend'), compress=True)
    export(ROOT)


if __name__ == '__main__':
    for name in ('cecilia', 'marcel'):
        build(name)
