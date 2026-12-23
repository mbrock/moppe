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
from gardener_face import PROFILE, bite, ear, model, neck, portrait, surface
from gardener_form import (PALETTE, SIDES, Studio, V, Y, Z, curve, gauss,
                           mix_bones, power, rings, section, smooth, swatches, sweep)
from shapes import Cage, merge


def spectacles(s):
    s.group = 'shades'
    for side, _ in SIDES:
        rim = []
        for i in range(48):
            a = tau*i/48
            u, v = power(sin(a), .96), power(cos(a), .72)
            if s.mbrock:
                x = .035+.027*u*(1+.06*v)+.002*v
                h = 1.677+.021*power(cos(a), .92)+.001*u
            else:
                x = .033+.028*u*(1+.11*v)+.001*v
                h = 1.675+.021*power(cos(a), .85)+.001*u
            rim.append(V((side*x, h, .108-.014*u-.006*u*u)))
        gauge = .00225 if s.mbrock else .00165
        s.wire('Acetate', 'ink', rim, [gauge+.00065*cos(tau*i/48)
                                      for i in range(48)], 'head', 8, Z, True)
        hinge = rim[9]
        s.box('Endpiece', 'ink', hinge, (.009, .005, .005), 'head', .0015)
        glint = [p+Z*.002 for p in rim[39:46]]
        s.wire('Polish', 'silver', glint, [.00009, .00021, .00032, .00035,
                                            .00029, .00017, .00006], 'head', 4)
        path = [hinge, (.070*side, 1.689, .091), (.075*side, 1.686, .061),
                (.077*side, 1.673, .008), (.078*side, 1.666, -.009),
                (.075*side, 1.651, -.018)]
        path = curve(path, 3)
        s.wire('Temple', 'ink', path, [(.0035, .0022)]*len(path), 'head', 8, Y)
        s.oval('Pin', 'silver', hinge+Z*.002, (.0015, .001, .001), 'head')
    bridge = [(.011*t, 1.688-.004*t*t, .118-.004*t*t)
              for t in (i/6 for i in range(-6, 7))]
    s.wire('Bridge', 'ink', bridge, .0023, 'head', 8)


def hair(s):
    # Loft the combed hair from a separate hairline around the skull.
    # The horseshoe leaves the dome open between the temples.
    def root(a, t, cap=False):
        front = max(0, cos(a))
        low = 1.641+.063*cos(a)+.029*front+.029*gauss(abs(a)-1.58, .36)
        low += .005*gauss(abs(a)-.67, .26)-.003*gauss(a+.15, .28)
        if not s.mbrock:
            low += .020*front+.005*gauss(a-.32, .24)
        high = 1.792
        if s.mbrock:
            high = 1.757-.040*front-.021*gauss(abs(a)-1.10, .19)
            low = min(low-.010*gauss(abs(a)-1.29, .23), high-.005)
            a += .25*t*sin(a)
        y = low+(high-low)*t
        if not s.mbrock and not cap:
            # Comb from the brow past the temples into the knot, rather
            # than letting the locks converge vertically on the crown.
            h = (low-1.68)/.112
            d = V((sin(a), h/sqrt(1-h*h), cos(a)))
            d = d.lerp(V((.035, .22, -1)), t)
            d.x += (.86*smooth(.08, .44, a)-.52)*sin(pi*t)*front
            d.normalize()
            a = atan2(d.x, d.z)
            y = 1.68+.112*d.y
        row = next(i for i, r in enumerate(PROFILE) if r[0] >= min(y, 1.792))
        p, q = PROFILE[row-1], PROFILE[row]
        f = (y-p[0])/(q[0]-p[0])
        w, back, face = [u+(v-u)*f for u, v in zip(p[1:], q[1:])]
        r = .001 if cap else .001+.0025*sin(pi*t)+.0004*cos(39*a+4*t)
        return V(((w+r)*sin(a), y+.002*sin(pi*t),
                  (back+face)/2+((face-back)/2+r)*cos(a)))

    s.group = 'hair'
    start = 1.04 if s.mbrock else 0
    if s.mbrock:
        cap = rings([j/14 for j in range(15)], 76,
                    lambda t, a: root(pi+a*(1-start/pi) if a <= 0 else
                                      -pi+a*(1-start/pi), t, True))
        cap.faces = [f for f in cap.faces if f[0] % 76 != 75]
        s.add('Underlayer', cap, 'hair_shade', 'head')
    else:
        cap = rings([j/24 for j in range(25)], 86, lambda t, a: root(a, t, True),
                    (False, True))
        s.add('Underlayer', cap, 'hair', 'head')
        rng = Random(34)
        for i in range(40):
            a = rng.uniform(-1.65, 1.65)
            path = [root(a+.064*sin(j*.55), j/13) for j in range(7)]
            for j, p in enumerate(path):
                p.z += .0029*cos(a)*sin(j*.48)
                p.y += .0032*sin(j*.43)-.002*gauss(j, 2)
            s.wire('Flyaway', rng.choice(('hair_sun', 'hair_shade')), path,
                   .00046, 'head', 3)
    steps = 14
    rng = Random(68)
    for sign, _ in SIDES:
        for i in range(74):
            a = start+(pi-start)*(i+rng.random())/74
            path = [root(sign*(a+.014*sin(i+j*.53)), j/steps) for j in range(steps+1)]
            key = rng.choice(('hair', 'hair_sun', 'hair', 'hair_shade', 'hair'))
            width = rng.uniform(.0004, .0013) if not s.mbrock else .0019
            radii = [.00029+width*sin(pi*j/steps)**.45 for j in range(len(path))]
            s.wire('Comb', key, path, radii, 'head', 4)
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
        high = 1.598+.052*(abs(a)/1.73)**1.65+.006*gauss(a, .16)
        high += .002*sin(41*a)+.001*cos(66*a)
        y = 1.566+t*(high-1.566)
        i = next(i for i, row in enumerate(PROFILE) if row[0] >= y)
        p, q = PROFILE[max(0, i-1)], PROFILE[i]
        u = (y-p[0])/(q[0]-p[0]) if i else 0
        w, b, f = [r+(v-r)*u for r, v in zip(p[1:], q[1:])]
        raised = (.006*sin(a)**2+.007*(1-cos(a)))*smooth(1.628, 1.565, y)
        skin = model(V((w*sin(a), y+raised, (b+f)/2+(f-b)*cos(a)/2)))
        length = .0016+.00048*cos(47*a+6*t)+.001*gauss(a, .54)
        return skin+V((sin(a), -.72*(1-t), cos(a)))*length

    trim = rings([i/26 for i in range(27)], 84, beard)
    trim.faces = [f for f in trim.faces if f[0] % 84 != 83]
    s.add('Beard', trim, 'stubble', 'head', morph=bite)
    rng = Random(12)
    hairs = []
    for _ in range(830):
        a, t = rng.uniform(-3, 3), rng.uniform(.25, 1.12)
        p = beard(t, a)
        q = beard(t-.068, a*.986)+V((sin(.55*a), 0, cos(.55*a)))*.0008
        hairs.append(sweep([p, q], [.00042, .00013], 3))
    s.add('Pepper', merge(*hairs), 'pepper', 'head', morph=bite)
    s.group = 'hat'
    for side, _ in SIDES:
        line = [surface(side*.028*t, 1.624-.009*t**2)+Z*.001
                for t in (j/14 for j in range(15))]
        s.wire('Moustache', 'stubble', line, [.001+.0026*sin(pi*i/14)
                                           for i in range(15)], 'head', 9)
        for i in range(40):
            x = side*(.001+i*.00064)
            y = 1.628-.008*(x/.026)**2+rng.uniform(-.001, .001)
            path = [surface(x+side*.003*t, y-.008*t)+Z*.0025
                    for t in (0, .35, .7, 1)]
            s.wire('Whisker', rng.choice(('stubble', 'pepper')), path,
                   [.00017, .0007, .00062, .00012], 'head', 3)


def crew_cut(s):
    # Follow the temples down to the sideburns and break up the hairline.
    rng = Random(42)

    def strand(a, t):
        arch = gauss(abs(a)-1.46, .28)
        low = 1.660+.101*cos(a)+.027*arch+.035*gauss(abs(a)-.81, .33)
        low += .002*sin(23*a)+.001*sin(46*a)+.004*gauss(a-.31, .21)
        low = max(1.585, low)
        y = min(1.792, low+(1.792-low)*t)
        a += .21*t+.13*t*sin(a)
        i = next(i for i, row in enumerate(PROFILE) if row[0] >= y)
        p, q = PROFILE[i-1], PROFILE[i]
        u = (y-p[0])/(q[0]-p[0])
        w, b, f = [r+(v-r)*u for r, v in zip(p[1:], q[1:])]
        r = .0007+.00055*sin(a*27+5*t)+.0005*t
        return V(((w+r)*sin(a), y+.002*t, (f+b)/2+((f-b)/2+r)*cos(a)))

    s.group = 'hair'
    # Grey at the temples, with a fine, thinning patch at the crown.
    s.add('Close crop', rings([i/18 for i in range(19)], 100, lambda t, a: strand(a, t),
                              (False, True)), 'salt', 'head')
    for i in range(235):
        a = tau*(i+rng.random())/235-pi
        # The same fraction of a long nape strand would reach past the neck.
        t = rng.uniform(-.035-.155*max(0, cos(a)), .055)
        path = [strand(a+.025*sin(j*1.8+i), t+j*(1-t)/7) for j in range(8)]
        key = rng.choice(('hair_sun', 'hair', 'hair_shade', 'hair'))
        if abs(a) > 1:
            key = rng.choice(('hair_sun', 'hair_sun', 'hair'))
        s.wire('Crop', key, path, [.00018+.00054*sin(pi*j/7) for j in range(8)],
               'head', 3)
    s.group = 'hat'
    for side, _ in SIDES:
        for i in range(10):
            a = side*(1.26+i*.026)
            path = [strand(a, t) for t in (-.53, -.34, -.12, 0, .14)]
            s.wire('Sideburn', 'hair_sun' if i % 3 else 'hair', path,
                   [.0005, .0016, .002, .002, .001], 'head')


def smiling_eye(s, side):
    # Millimetres about the socket. The upper lid peaks towards the nose;
    # the lower one rises against the iris as the cheek lifts.
    s.group = 'eyes'
    centre = surface(side*.031, 1.683)

    def lids(x):
        t = x/14
        arch = 1-t*t
        slant = (-2.1 if s.marcel else -.7 if s.mbrock else 1.35)*t
        top = (3.85 if s.marcel else 5.1 if s.mbrock else 4.25)*arch*(1-.24*t)
        lower = 3.35 if s.mbrock else 2.15 if s.marcel else 2.4
        return slant-lower*arch*(1+.35*t), slant+top

    def globe(x, y, depth=0):
        z = 4.4-.48*x-.018*x*x-.032*y*y+depth
        return centre+V((side*x, y, z))*.001

    # Clip the circular iris and pupil at the lids instead of squashing
    # them into ovals. All four layers follow the same corneal curvature.
    for key, radius, depth in [('sclera', 14, 0), ('pupil', 6.3, .20),
                               ('iris', 5.5, .38), ('pupil', 3.1, .53)]:
        patch = Cage()
        for i in range(25):
            # Leave the two tips just inside the lid seam so the last
            # column still has area when the arcs meet.
            a = (i/24-.5)*(pi-.03)
            x = radius*sin(a)
            lo, hi = lids(x)
            if key != 'sclera':
                h = radius*cos(a)
                lo, hi = max(lo, .6-h), min(hi, .6+h)
            for j in range(5):
                k = len(patch.verts)
                patch.verts.append(globe(x, lo+(hi-lo)*j/4, depth))
                if i and j:
                    quad = [k-6, k-1, k, k-5]
                    patch.faces.append(quad if side > 0 else quad[::-1])
        s.add(key, patch, key, 'head')
    s.oval('Catchlight', 'eye_light', globe(-1.6*side, 2, .67),
           (.00095, .0008, .00038), 'head')

    xs = [i*14/12 for i in range(-12, 13)]
    taper = [1-(x/14)**2 for x in xs]
    for upper in (False, True):
        path = [globe(x, lids(x)[upper], .6) for x in xs]
        border = [p+Y*(.0016 if upper else -.0012) for p in path]
        s.wire('Lid', 'skin' if upper else 'blush', border,
               [(.0005+.0015*t, .0008+.001*t) for t in taper], 'head', 8, Y)
        s.wire('Lash' if upper else 'Waterline', 'eyelash' if upper else 'fold',
               [p+Z*.001 for p in path],
               [.00022+(.00079 if upper else .00021)*t for t in taper],
               'head', 6, Y)

    if s.marcel:
        arch = [(7, 1.696), (17, 1.698), (32, 1.697), (44, 1.695), (54, 1.690)]
    elif s.mbrock:
        arch = [(9, 1.697), (21, 1.698), (35, 1.703), (46, 1.701), (55, 1.696)]
    else:
        arch = [(12, 1.696), (23, 1.699), (36, 1.702), (46, 1.701), (55, 1.695)]
    brow, radii = [], []
    for i, (x, y) in enumerate(curve(arch, 4)):
        t = i/16
        fullness = smooth(0, .22, t)*(1-t*t)**.8
        if not s.marcel:
            y += .003*sin(pi*t)
        brow.append(surface(side*x*.001, y)+Z*(.00055*fullness))
        width = .0037 if s.marcel else .0027 if s.mbrock else .002
        radii.append((.0002+width*fullness, .00025+.001*fullness))
    s.wire('Brow', 'brow', brow, radii, 'head', 8, Y)
    for i in range(1, 14):
        p, q = brow[i], brow[i+2]
        lift = Y*radii[i][0]
        s.wire('Brow hair', 'hair_shade',
               [p-lift, p.lerp(q, .42)+Z*.0016, q+lift*.87],
               [.00016, .00035, .00008], 'head', 4, Z)


def expression(s):
    def crease(points, width, key='skin_shadow'):
        line = [surface(x, y)+Z*.00023 for x, y in curve(points, 3)]
        s.wire('Expression', key, line, [.00012+width*sin(pi*i/(len(line)-1))
                                        for i in range(len(line))], 'head', 5, Z)

    s.group = 'eyes'
    for side, _ in SIDES:
        crease([(side*x, y) for x, y in [(.017, 1.676), (.031, 1.672),
                                          (.043, 1.674), (.049, 1.679)]], .00065)
        if not s.mbrock:
            crease([(side*x, y) for x, y in [(.014, 1.685), (.023, 1.690),
                                              (.035, 1.691), (.048, 1.685)]],
                   .00065, 'fold')
        if s.marcel:
            crease([(side*x, y) for x, y in [(.022, 1.669), (.038, 1.666),
                                              (.051, 1.670), (.057, 1.673)]], .00053)
            for i in range(3):
                crease([(side*.044, 1.681), (side*.052, 1.68-.003*i),
                        (side*.060, 1.682-.006*i)], .00055)
            crease([(side*.006, 1.694), (side*.005, 1.702),
                    (side*.008, 1.715)], .00038)
        s.group = 'smile'
        if s.marcel:
            crease([(side*x, y) for x, y in [(.031, 1.631), (.038, 1.621),
                                              (.039, 1.611), (.035, 1.603)]], .0006)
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
        for i in range(790):
            x = rng.uniform(-.043, .043)
            y = rng.uniform(1.578, 1.60)
            if i < 120:
                x *= .58
                y = rng.uniform(1.625, 1.631)
            elif i >= 520:
                x = rng.choice((-1, 1))*rng.uniform(.034, .060)
                y = rng.uniform(1.590, 1.619)
            hit, normal, _, _ = skin.ray_cast((x, -.2, y), (0, 1, 0))
            if hit is None:
                continue
            p = V((x, y, -hit.y))
            n = V((normal.x, normal.z, -normal.y))
            q = p+n*.00074-Y*.00094
            whiskers.append(sweep([p-n*.0002, q], [.00034, .00009], 3))
        s.add('Whiskers', merge(*whiskers), 'whisker', 'head', morph=bite)


def features(s):
    neck(s)
    portrait(s)
    for side, _ in SIDES:
        smiling_eye(s, side)
        ear(s, side)
    if s.marcel:
        crew_cut(s)
    else:
        spectacles(s)
        hair(s)
    expression(s)
    # Apply the same sculpt to the neutral and open mouth and to details
    # laid on the skin. Keep the neck seam on the shirt's original ring.
    for part in ('smile', 'eyes', 'face', 'hair', 'hat', 'shades'):
        if part == 'shades' and not s.marcel:
            continue  # Keep the frames rigid over the cheeks.
        for obj in list(s.layers[part].objects):
            if (s.mbrock or s.marcel) and obj.name.startswith(
                    ('Stud', 'Drop', 'Silver drop', 'Chain')):
                bpy.data.objects.remove(obj, do_unlink=True)
                continue
            mesh = obj.data
            sets = [mesh.vertices]
            if mesh.shape_keys:
                sets.extend(key.data for key in mesh.shape_keys.key_blocks)
            if obj.name.startswith('Smile'):
                rest = [v.co.z for v in mesh.vertices]
            for points in sets:
                for i, v in enumerate(points):
                    x, z, y = v.co
                    jaw = gauss(y-1.593, .035)
                    nose = gauss(y-1.651, .027)*gauss(x, .014)*smooth(-.08, -.11, z)
                    front = smooth(-.025, -.070, z)
                    lip = gauss(y-1.615, .014)*smooth(.057, .031, abs(x))*front
                    corner = smooth(.009, .029, abs(x))
                    # The cheek turns inward at the outer corner of the eye.
                    # The fold below the lid catches the sky even in shade.
                    socket = gauss(abs(x)-.033, .022)*front
                    lid = y-1.672-.002*((abs(x)-.031)/.014)**2
                    z += socket*(.0018*gauss(lid, .0027)-.002*gauss(lid-.004, .004))
                    if not s.mbrock:
                        # Shorten the midface, keeping the teeth, lips and
                        # their open-jaw targets in the same moving frame.
                        lift = smooth(1.57, 1.604, y)*smooth(1.678, 1.624, y)*front
                        # Pull the corners into the fold, leaving a full
                        # cheek just outside it. One side leads the smile.
                        fold = abs(x)-.030+.62*(y-1.617)
                        pad = gauss(y-1.625, .017)*front
                        z += (.0032 if s.marcel else .002)*gauss(fold, .005)*pad
                        z -= (.006 if s.marcel else .004)*gauss(fold-.011, .010)*pad
                        y += (.006 if s.marcel else .003)*lift+.047*x*lip
                        z += .004*lip-.003*gauss(y-1.602, .014)*front
                        z += .0025*lip*corner
                        if obj.name.startswith('Lower lip'):
                            y -= (.003 if s.marcel else .004)*lip*(1-corner)
                        elif obj.name.startswith('Smile'):
                            # Widen the opening without scaling jaw travel.
                            y += (.68*(rest[i]-1.615)-.0016)*(1-corner)
                        elif obj.name.startswith('Incisor'):
                            y += (-.08 if s.marcel else .81)*(v.co.z-1.615)*(1-corner)-.0011
                            z += .00035*corner
                        y -= .005*gauss(y-1.684, .016)*front
                    if s.marcel:
                        # Broad temples, high cheek pads, a deep bridge and a
                        # square chin. Lift the cheeks into the lower lids.
                        cheek = gauss(abs(x)-.043, .021)*gauss(y-1.659, .022)*front
                        z -= .008*nose+.012*cheek+.009*jaw
                        # A rounded tip, distinct alar wings, and a second
                        # softer smile fold in the pad beyond each corner.
                        wing = gauss(abs(x)-.013, .005)*gauss(y-1.646, .007)
                        z -= .004*wing*front
                        z += .0016*gauss(fold-.009, .004)*pad
                        z -= .003*gauss(fold-.016, .008)*pad
                        z -= .003*socket*gauss(lid+.004, .004)
                        z -= .009*gauss(y-1.695, .014)*front
                        z += .002*gauss(abs(x)-.006, .0028)*gauss(y-1.701, .015)*front
                        y += .002*lip*corner+.004*cheek
                        y -= .011*jaw+.004*gauss(y-1.702, .011)*front
                        y -= .001*gauss(y-1.647, .013)*gauss(x, .022)*front
                        if obj.name.startswith('Brow'):
                            y += .32*(y-1.695)+.001*gauss(abs(x)-.014, .014)
                        x *= 1+.044*smooth(1.49, 1.55, y)-.07*jaw+.23*lip
                        x *= 1+.18*gauss(y-1.54, .047)+.35*nose
                        x *= 1+.044*gauss(y-1.735, .048)+.012*cheek
                    elif s.mbrock:
                        # A quiet mouth at rest. Keep the jaw's full travel.
                        if obj.name.startswith('Smile'):
                            y -= .75*(rest[i]-1.615)*(1-corner)
                        elif obj.name.startswith('Incisor'):
                            y += .001
                            z += .001
                        elif obj.name.startswith('Lower lip'):
                            y += .0023*(1-corner)
                            z -= .0015
                        elif obj.name.startswith('Upper lip'):
                            y -= .0019*(1-corner)
                            z -= .0015
                        z -= .010*nose+.008*jaw+.004*gauss(y-1.703, .018)*front
                        z += .011*smooth(1.701, 1.786, y)*front
                        y -= .007*jaw+.002*lip*corner+.005*nose
                        x *= 1+.035*smooth(1.49, 1.55, y)+.085*jaw+.13*gauss(y-1.55, .032)
                        x *= 1-.14*lip+.16*nose
                    else:
                        cheek = gauss(abs(x)-.042, .021)*gauss(y-1.657, .020)*front
                        x *= 1-.035*jaw+.18*lip+.028*cheek+.11*nose
                        x *= 1-.048*gauss(y-1.637, .046)
                        y += .002*lip*corner+.007*cheek-.006*jaw
                        y -= .004*gauss(y-1.647, .015)*gauss(x, .02)*front
                        z -= .011*cheek+.006*jaw+.003*nose
                        z += .0025*gauss(abs(x)-.031, .005)*gauss(y-1.619, .007)*front
                        if y > 1.71:
                            y -= .003*smooth(1.71, 1.79, y)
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
    # Keep the face, neck and hands on one complexion. The portrait uses
    # the gardener's cheek and shadow bands, tinted for each walker.
    if s.marcel:
        base, flush, shade = 'dda28a', 'c57266', 'a76b5b'
    elif s.mbrock:
        base, flush, shade = 'e1aa8a', 'c77d66', 'ba8067'
    else:
        base, flush, shade = 'efbda2', 'da8979', 'c58875'
    PALETTE['skin'] = base, 'skin'
    swatches('sun', base, flush, 7, 'skin')
    swatches('warm', base, shade, 5, 'skin')
    PALETTE.update(cotton=('c5def2', 'linen'), porcelain=('e7f3ff', 'plain'),
                   whisker=('ab9487', 'hair'), salt=('ae9489', 'hair'),
                   brow=('665048' if s.marcel else '584238' if s.mbrock else '957352', 'hair'))
    PALETTE.update(lips=('b16f63' if s.marcel else 'be6d62', 'skin'),
                   rose=('c68475' if s.marcel else 'da8879', 'skin'))
    PALETTE.update(teeth=('ceaf99' if s.marcel else 'f2dfc7', 'plain'),
                   sclera=('c5afa3' if s.marcel else 'dfcdbf', 'plain'))
    PALETTE.update(ink=('17171d', 'plain'), rubber=('29292b', 'plain'),
                   upper=('765336' if s.mbrock else '222328', 'leather'),
                   canvas=('c39156', 'twill'), stubble=('916d55', 'hair'),
                   pepper=('644a39', 'hair'), iris=('465861' if s.marcel else '587477', 'plain'))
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
