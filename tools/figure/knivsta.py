"""Build the walkers and their Arrow assets on the gardener's rest rig.

nix run .#blender -- -b --factory-startup --python-exit-code 1 -P tools/figure/knivsta.py
"""
from math import atan2, cos, pi, sin, sqrt, tau
from pathlib import Path
from random import Random
import sys

import bpy
from mathutils.bvhtree import BVHTree

HERE = Path(__file__).resolve().parent
ROOT = HERE.parent.parent
sys.path.insert(0, str(HERE))

from gardener_body import arms, legs
from gardener_clothes import belt, shirt_weight, tee
from gardener_export import export
from gardener_face import PROFILE, bite, eyes_and_ears, model, neck, portrait, surface
from gardener_form import (PALETTE, SIDES, Studio, V, Y, Z, curve, gauss,
                           mix_bones, paint, power, rings, section, smooth, sweep)
from shapes import merge


def spectacles(s):
    s.group = 'shades'
    for side, _ in SIDES:
        rim = []
        for i in range(48):
            a = tau*i/48
            u, v = power(sin(a), .96 if s.mbrock else .66), power(cos(a), .72)
            x = .036+.028*u+.001*v
            h = 1.680+.019*v+.0015*u*(not s.mbrock)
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
    # The horseshoe leaves the dome open between the temples.
    def root(a, t):
        front = max(0, cos(a))
        low = 1.641+.063*cos(a)+.029*front+.029*gauss(abs(a)-1.58, .36)
        low += .005*gauss(abs(a)-.67, .26)-.003*gauss(a+.15, .28)
        high = 1.792
        if s.mbrock:
            high = 1.744-.045*front-.031*gauss(abs(a)-1.10, .19)
            low = min(low, high-.005)
            a += .25*t*sin(a)
        y = low+(high-low)*t
        if not s.mbrock:
            # Comb from the brow past the temples into the knot, rather
            # than letting the locks converge vertically on the crown.
            h = (low-1.68)/.112
            d = V((sin(a), h/sqrt(1-h*h), cos(a)))
            d = d.lerp(V((.035, .22, -1)), t).normalized()
            a = atan2(d.x, d.z)
            y = 1.68+.112*d.y
        row = next(i for i, r in enumerate(PROFILE) if r[0] >= min(y, 1.792))
        p, q = PROFILE[row-1], PROFILE[row]
        f = (y-p[0])/(q[0]-p[0])
        w, back, face = [u+(v-u)*f for u, v in zip(p[1:], q[1:])]
        r = .001+.004*sin(pi*t)+.0004*cos(39*a+4*t)
        return V(((w+r)*sin(a), y+.005*sin(pi*t),
                  (back+face)/2+((face-back)/2+r)*cos(a)))

    s.group = 'hair'
    start = 1.10 if s.mbrock else 0
    if not s.mbrock:
        cap = rings([j/22 for j in range(22)], 86, lambda t, a: root(a, t))
        s.add('Underlayer', cap, 'hair', 'head')
        rng = Random(34)
        for i in range(55):
            a = rng.uniform(-1.65, 1.65)
            path = [root(a+.064*sin(j*.33), j/22) for j in range(12)]
            for j, p in enumerate(path):
                p.z += .0029*cos(a)*sin(j*.28)
                p.y += .0032*sin(j*.24)-.002*gauss(j, 2)
            s.wire('Flyaway', rng.choice(('hair_sun', 'hair_shade')), path,
                   .00046, 'head', 5)
    for sign, _ in SIDES:
        for i in range(44):
            a = start+(pi-start)*i/43
            path = [root(sign*a, j/22) for j in range(23)]
            key = ('hair', 'hair_sun', 'hair', 'hair', 'hair_shade', 'hair')[i % 6]
            s.wire('Comb', key, path, [.0006+.0017*sin(pi*j/22)**.45
                                      for j in range(len(path))], 'head', 6)
    s.group = 'hat'
    if not s.mbrock:
        centre = V((.004, 1.703, -.121))
        s.oval('Knot', 'hair', centre, (.045, .046, .039), 'head', 24, 16)
        for i in range(19):
            a = tau*i/19
            path = [centre+V((.044*cos(a+t)*cos(t), .046*sin(a+t)*cos(t),
                              .040*sin(t))) for t in (j*.16 for j in range(-9, 9))]
            s.wire('Twist', 'hair_sun' if i % 3 else 'hair_shade', path,
                   .003, 'head')
        return

    # Cut a continuous edge across the cheeks instead of stepping along
    # the head's latitude rings. Both meshes follow the same jaw key.
    s.group = 'smile'

    def beard(t, a):
        a *= .55
        high = 1.598+.057*(abs(a)/1.73)**1.85+.005*gauss(a, .16)
        y = 1.566+t*(high-1.566)
        i = next(i for i, row in enumerate(PROFILE) if row[0] >= y)
        p, q = PROFILE[max(0, i-1)], PROFILE[i]
        u = (y-p[0])/(q[0]-p[0]) if i else 0
        w, b, f = [r+(v-r)*u for r, v in zip(p[1:], q[1:])]
        raised = (.006*sin(a)**2+.007*(1-cos(a)))*smooth(1.628, 1.565, y)
        skin = model(V((w*sin(a), y+raised, (b+f)/2+(f-b)*cos(a)/2)))
        length = .0024+.00048*cos(47*a+6*t)+.0015*gauss(a, .54)
        return skin+V((sin(a), -.72*(1-t), cos(a)))*length

    trim = rings([i/26 for i in range(27)], 84, beard)
    trim.faces = [f for f in trim.faces if f[0] % 84 != 83]
    s.add('Beard', trim, 'stubble', 'head', morph=bite)
    rng = Random(12)
    hairs = []
    for _ in range(460):
        a, t = rng.uniform(-3, 3), rng.uniform(.25, 1)
        p = beard(t, a)
        q = beard(t-.068, a*.986)+V((sin(.55*a), 0, cos(.55*a)))*.0008
        hairs.append(sweep([p, q], [.00063, .00015], 4))
    s.add('Pepper', merge(*hairs), 'pepper', 'head', morph=bite)
    s.group = 'hat'
    for side, _ in SIDES:
        line = [surface(side*.031*t, 1.626-.013*t**2)+Z*.001
                for t in (j/14 for j in range(15))]
        s.wire('Moustache', 'hair', line, [.002+.002*sin(pi*i/14)
                                           for i in range(15)], 'head', 9)


def crew_cut(s):
    # Follow the temples down to the sideburns and break up the hairline.
    rng = Random(42)

    def strand(a, t):
        arch = gauss(abs(a)-1.46, .28)
        low = 1.660+.092*cos(a)+.027*arch+.018*gauss(abs(a)-.81, .31)
        low = max(1.585, low)
        y = min(1.792, low+(1.792-low)*t)
        a += .21*t+.13*t*sin(a)
        i = next(i for i, row in enumerate(PROFILE) if row[0] >= y)
        p, q = PROFILE[i-1], PROFILE[i]
        u = (y-p[0])/(q[0]-p[0])
        w, b, f = [r+(v-r)*u for r, v in zip(p[1:], q[1:])]
        r = .0015+.001*sin(a*27+5*t)+.001*t
        return V(((w+r)*sin(a), y+.002*t, (f+b)/2+((f-b)/2+r)*cos(a)))

    s.group = 'hair'
    s.add('Close crop', rings([i/18 for i in range(19)], 84, lambda t, a: strand(a, t),
                              (False, True)), 'hair', 'head')
    for i in range(150):
        a = tau*i/150-pi
        t = rng.uniform(-.064, .055)
        path = [strand(a+.025*sin(j*1.3+i), t+j*(1-t)/10) for j in range(11)]
        key = rng.choice(('hair_sun', 'hair', 'hair_shade', 'hair_sun'))
        s.wire('Crop', key, path, [.0003+.0009*sin(pi*j/10) for j in range(11)],
               'head', 5)
    s.group = 'hat'
    for side, _ in SIDES:
        for i in range(10):
            a = side*(1.26+i*.026)
            path = [strand(a, t) for t in (-.53, -.34, -.12, 0, .14)]
            s.wire('Sideburn', 'hair_sun' if i % 3 else 'hair', path,
                   [.0005, .0016, .002, .002, .001], 'head')


def expression(s):
    def crease(points, width, key='skin_shadow'):
        line = [surface(x, y)+Z*.00023 for x, y in curve(points, 3)]
        s.wire('Expression', key, line, [.00012+width*sin(pi*i/(len(line)-1))
                                        for i in range(len(line))], 'head', 5, Z)

    s.group = 'eyes'
    for side, _ in SIDES:
        crease([(side*x, y) for x, y in [(.017, 1.676), (.031, 1.672),
                                          (.043, 1.674), (.049, 1.679)]], .00065)
        if s.marcel:
            for i in range(3):
                crease([(side*.044, 1.681), (side*.052, 1.68-.003*i),
                        (side*.060, 1.682-.006*i)], .00055)
            crease([(side*.006, 1.694), (side*.005, 1.702),
                    (side*.008, 1.715)], .00038)
        s.group = 'smile'
        crease([(side*x, y) for x, y in [(.016, 1.636), (.024, 1.630),
                                          (.031, 1.618), (.030, 1.609)]],
               .00095 if s.marcel else .0005)
        s.group = 'eyes'
    if s.marcel:
        s.group = 'shades'
        for y in (1.717, 1.724):
            crease([(.01*i, y+.00019*i*i) for i in range(-4, 5)], .00024)
        # Light individual hairs across the chin and above the lip.
        s.group = 'smile'
        rng = Random(82)
        whiskers = []
        head = s.layers['smile'].objects['Portrait'].data
        skin = BVHTree.FromPolygons([v.co for v in head.vertices],
                                   [p.vertices[:] for p in head.polygons])
        for i in range(520):
            x = rng.uniform(-.043, .043)
            y = rng.uniform(1.578, 1.60)
            if i < 120:
                x *= .58
                y = rng.uniform(1.625, 1.631)
            hit, normal, _, _ = skin.ray_cast((x, -.2, y), (0, 1, 0))
            if hit is None:
                continue
            p = V((x, y, -hit.y))
            n = V((normal.x, normal.z, -normal.y))
            q = p+n*.00074-Y*.00094
            whiskers.append(sweep([p-n*.0002, q], [.00032, .00009], 4))
        s.add('Whiskers', merge(*whiskers), 'whisker', 'head', morph=bite)


def features(s):
    neck(s)
    portrait(s)
    for side, _ in SIDES:
        eyes_and_ears(s, side)
    if s.marcel:
        crew_cut(s)
    else:
        spectacles(s)
        hair(s)
    expression(s)
    # Apply the same sculpt to the neutral and open mouth and to details
    # laid on the skin. Keep the neck seam on the shirt's original ring.
    for part in ('smile', 'eyes', 'face', 'hair', 'hat', 'shades'):
        for obj in list(s.layers[part].objects):
            if (s.mbrock or s.marcel) and obj.name.startswith(
                    ('Stud', 'Drop', 'Silver drop', 'Chain')):
                bpy.data.objects.remove(obj, do_unlink=True)
                continue
            mesh = obj.data
            if obj.name.startswith('Brow') and not s.mbrock:
                if 'brow' not in s.paints:
                    s.paints['brow'] = paint('brow')
                mesh.materials[0] = s.paints['brow']
            sets = [mesh.vertices]
            if mesh.shape_keys:
                sets.extend(key.data for key in mesh.shape_keys.key_blocks)
            for points in sets:
                for v in points:
                    x, z, y = v.co
                    if part == 'eyes' and not obj.name.startswith(('Brow', 'Expression')):
                        # Bend both lids and the whites around the eye socket.
                        z += .49*(abs(x)-.031)-.0016
                    jaw = gauss(y-1.593, .035)
                    nose = gauss(y-1.651, .027)*gauss(x, .014)*smooth(-.08, -.11, z)
                    if s.marcel:
                        # Broad temples, high cheek pads, a deep bridge and a
                        # square chin. Lift the cheeks into the lower lids.
                        front = smooth(-.025, -.070, z)
                        cheek = gauss(abs(x)-.043, .021)*gauss(y-1.651, .023)*front
                        grin = gauss(y-1.614, .016)*smooth(-.063, -.092, z)
                        eye = gauss(y-1.682, .012)*front
                        z -= .009*nose+.008*cheek+.004*jaw
                        z -= .005*gauss(y-1.701, .010)*front
                        y += .006*grin*gauss(abs(x)-.029, .014)+.004*cheek
                        y -= .008*jaw+.32*eye*(y-1.682)
                        y -= .003*gauss(y-1.702, .011)*front
                        if obj.name.startswith('Brow'):
                            y += .35*(y-1.699)+.005*gauss(abs(x)-.014, .014)
                        if obj.name.startswith(('Upper lip', 'Lower lip')):
                            y = 1.612+(y-1.612)*.82
                        x *= 1+.065*smooth(1.49, 1.55, y)+.095*jaw+.10*grin
                        x *= 1+.15*gauss(y-1.54, .047)+.035*gauss(y-1.736, .038)
                    elif s.mbrock:
                        x *= 1+.055*smooth(1.49, 1.55, y)+.14*jaw+.13*gauss(y-1.55, .032)
                        z -= .007*nose+.006*jaw
                        y -= .009*jaw+.002*gauss(y-1.615, .012)*gauss(x, .019)
                    else:
                        grin = gauss(y-1.615, .014)*smooth(-.065, -.093, z)
                        cheek = gauss(abs(x)-.042, .021)*gauss(y-1.655, .020)*smooth(-.03, -.07, z)
                        x *= 1+.038*jaw+.14*grin+.04*cheek
                        y += .007*grin*gauss(abs(x)-.029, .014)+.003*cheek-.004*jaw
                        z -= .004*nose+.005*cheek+.003*jaw
                        if y > 1.71:
                            y -= .009*smooth(1.71, 1.79, y)
                    v.co = x, z, y


def sportswear(s, strip, shape, weights, side, tag):
    thigh, foot = 'thigh.'+tag, 'foot.'+tag
    hem = 21 if s.mbrock else 5
    if not s.marcel:
        s.add('Lower leg', section(strip[:hem+2], 20, shape), 'skin', weights)
    rows = [(y, x, z, w+.005, d+.005) for y, x, z, w, d in strip[hem:-2]]
    if s.mbrock:
        rows = [(y, x, z, .092, .102) for y, x, z, w, d in rows]
    rows += [(.87, side*.092, -.002, .102, .114),
             (.92, side*.081, -.002, .104, .108),
             (.975, side*.064, -.002, .089, .088),
             (.995, side*.055, -.002, .083, .080)]

    def bind(p):
        if p.y < .7:
            return weights(p)
        return mix_bones(thigh, 'pelvis', smooth(.76, .93, p.y))

    if s.marcel:
        def twill(p, a):
            knee = gauss(p.y-.48, .079)
            ankle = gauss(p.y-.157, .052)
            hip = gauss(p.y-.82, .08)
            fold = .006*sin(106*p.y+4*a+side)*knee
            fold += .005*cos(147*p.y+3*a)*ankle+.005*sin(72*p.y-5*a)*hip
            fold += .0025*cos(8*a+4*p.y)+.003*gauss(a, .09)
            return p+V((sin(a), 0, cos(a)))*fold

        rows = [(.117, side*.11, 0, .061, .069)] + [
            (y, x, z, max(.061, w+.009), max(.069, d+.011))
            for y, x, z, w, d in strip[:-2]] + rows[-4:]
        cloth = section(curve(rows, 3), 28, twill)
        s.add('Chinos', cloth, 'shorts', bind)
    else:
        cloth = section(rows, 28, None if s.mbrock else shape)
        s.add('Walking shorts' if s.mbrock else 'Capris', cloth, 'shorts', bind)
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


def collar_panel(s, name, panel, key):
    # Both faces show when the collar stands away from the neck. The game
    # culls back faces, unlike the two-sided Blender studio material.
    cloth = s.add(name, panel, key, 'chest')
    lining = cloth.modifiers.new('Facing', 'SOLIDIFY')
    lining.thickness = .0015


def oxford(s):
    # The pale shirt shows above the knit and just beyond the ribbed cuffs.
    def stand(t, a):
        front = max(0, cos(a))
        lip = V((.072*sin(a), 1.532-.069*front**6, .078*cos(a)+.006))
        return s.neckline(a).lerp(lip, t)

    collar_panel(s, 'Oxford', rings([0, .35, .8, 1], 64, stand), 'cotton')
    for side, tag in SIDES:
        def point(t, a):
            a = side*(.32+(a+pi)*.5)
            lip = stand(1, a)
            tip = gauss(abs(a)-.69, .34)
            return lip+V((.013*sin(a), -.024-.029*tip, .019*cos(a)+.01*tip))*t

        leaf = rings([0, .15, .75, 1], 42, point)
        leaf.faces = [f for f in leaf.faces if f[0] % 42 != 41]
        if side > 0:
            leaf.faces = [f[::-1] for f in leaf.faces]
        collar_panel(s, 'Folded point', leaf, 'cotton')
        s.wire('Edge stitch', 'porcelain', leaf.verts[-42:], .0011, 'chest')
        s.group = 'arms'
        s.add('French cuff', section([(.911, .286*side, .059, .031, .038),
                                     (.947, .283*side, .053, .032, .039)], 24),
              'cotton', 'forearm.'+tag)
        s.group = 'collar'
    s.group = 'belt'
    s.add('Watch strap', section([(.919, -.286, .058, .033, .040),
                                  (.939, -.284, .054, .033, .04)], 24),
          'leather', 'forearm.L')
    s.oval('Watch', 'silver', (-.318, .928, .056), (.006, .021, .021), 'forearm.L')
    s.oval('Dial', 'ink', (-.323, .928, .056), (.003, .018, .018), 'forearm.L')


def top(s):
    tee(s, polo=True, straight=s.mbrock or s.marcel)
    s.group = 'collar'
    if not (s.mbrock or s.marcel):
        def fold(t, a):
            edge = s.neckline(a)
            lip = V((.095*sin(a), 1.539-.097*max(0, cos(a))**6, .099*cos(a)))
            return edge.lerp(lip, t)
        collar = rings([0, .28, .75, 1], 64, fold)
        collar_panel(s, 'Standing collar', collar, 'jersey')
        s.wire('Collar edge', 'jersey_edge', collar.verts[-64:], .0025,
               'chest', 6, Y, True)
    for side, tag in SIDES:
        line = [(side*x, y, z) for x, y, z in [(.008, 1.361, .131),
                (.008, 1.399, .120), (.010, 1.438, .087)]]
        s.wire('Placket', 'jersey_dark', curve(line), .0017, shirt_weight)
        if s.mbrock or s.marcel:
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
        s.oval('Button', 'ink', (0, y, z), (.006, .006, .002), 'chest')
        for x in (-.0015, .0015):
            s.oval('Stitch', 'silver', (x, y, z+.002), (.0008, .0008, .0005), 'chest')
    if s.marcel:
        oxford(s)
    elif s.mbrock:
        pack(s)
    else:
        belt(s, tools=False)


def build(name):
    bpy.ops.wm.read_factory_settings(use_empty=True)
    bpy.context.preferences.filepaths.save_version = 0
    s = Studio(ROOT/'models/hiker.blend')
    s.rig['model'] = name
    s.mbrock = name == "mbrock"
    s.marcel = name == 'marcel'
    PALETTE.update(cotton=('c5def2', 'linen'), porcelain=('e7f3ff', 'plain'),
                   whisker=('b49e94', 'hair'), brow=('735342', 'hair'))
    PALETTE.update(ink=('17171d', 'plain'), rubber=('29292b', 'plain'),
                   upper=('765336' if s.mbrock else '222328', 'leather'),
                   canvas=('c39156', 'twill'), stubble=('74564b', 'hair'),
                   pepper=('7c6053', 'hair'), iris=('597882', 'plain'))
    colours = (('523931', '42312c', '705341', '216b99', '3784ab', '15476a',
                '374635', '53604a', '79583a') if s.mbrock else
               ('928884', '726967', 'c4bfbd', '18233d', '26334b', '101728',
                'd9c6aa', 'bda785', '302828') if s.marcel else
               ('c6a575', 'ad895d', 'dfc595', '24242a', '38383b', '19191f',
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
    for name in ('marcel', 'cecilia', 'mbrock'):
        build(name)
