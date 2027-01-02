"""The station quarters. Rebuild with Blender -b -t 4 --factory-startup
--python tools/figure/city.py, then export_model.py -- city_model.

Each block fills a 12 by 10 m plot, open front door on +Z. The basement
and jambs extend below street grade so each plot can step independently.
The second row in Blender is the distant silhouette of the first.
"""

from collections import defaultdict
import math
import os
import sys

import bpy

sys.path.insert(0, os.path.dirname(__file__))
from shapes import (V, RIGHT, UP, FORWARD, Cage, assembly, blob, loft,
                    material, merge, part, slab, torus, tube)

OUT = os.path.join(os.path.dirname(__file__), '../../models/city.blend')

# Name, upper floors, plaster, roof, joinery, fascia lettering.
HOUSES = [
    ('saffron', 3, 'ochre', 'tile', 'pine', 'BAGERI'),
    ('rose', 4, 'rose', 'copper', 'wine', 'BOKHANDEL'),
    ('sea', 2, 'sea', 'tile', 'navy', 'FISK'),
    ('brick', 5, 'brick', 'slate', 'pine', 'APOTEK'),
    ('cream', 3, 'cream', 'tile', 'wine', 'KAFÉ'),
    ('guild', 3, 'umber', 'tile', 'navy', 'KONDITORI'),
    ('flora', 2, 'sage', 'copper', 'pine', 'BLOMMOR'),
    ('cinema', 4, 'honey', 'copper', 'wine', 'BIO RÖDA KVARN'),
    ('hotel', 9, 'ivory', 'copper', 'navy', 'HOTELL'),
    ('hall', 3, 'brick', 'copper', 'pine', 'RÅDHUS'),
    ('mansard', 3, 'peach', 'slate', 'navy', 'MODE'),
    ('jugend', 4, 'stucco', 'slate', 'pine', 'TOBAK'),
    ('warehouse', 5, 'oxblood', 'slate', 'pine', 'JÄRNHANDEL'),
    ('grand', 6, 'sand', 'copper', 'wine', 'GRAND HOTELL'),
    ('church', 0, 'oxblood', 'copper', 'oak', ''),
]


def palette():
    paints = {
        'ochre': 'eab257', 'rose': 'd98969', 'sea': '8baead',
        'brick': 'a14e38', 'cream': 'f3dcab', 'ivory': 'fff1d4',
        'stone': '756964', 'granite': 'afa29a', 'tile': 'b55336',
        'pine': '19554c', 'wine': '852e37', 'navy': '21435c',
        'iron': '212a30', 'slate': '4d5361', 'copper': '48948b',
        'gilt': 'ffc468', 'glass': '355366', 'sky': '658598',
        'smoke': '23353f', 'display': '779ba6', 'blind': 'e9cda0',
        'amber': 'ffbf6b', 'oak': 'a56439', 'shadow': '212836',
        'umber': '994534', 'sage': 'b8c196', 'honey': 'f0c58d',
        'bark': '594438', 'leaf': '72843b', 'lime': 'a6b941',
        'gold': 'eba332', 'russet': 'c16026', 'petal': 'ef5455',
        'light': 'ffe7ac',
        'peach': 'efb08c', 'stucco': 'cbbb9c', 'oxblood': '81392b',
        'sand': 'e4cc9c', 'canopy': '4b7a37', 'crown': '8aa748',
        'ember': 'a9441f', 'flame': 'dd8a2a', 'cane': 'c79a5c',
        'skin': 'e2b08f', 'hair': '4a3326', 'denim': '3d5675',
        'flax': 'e0c27e',
    }
    finish = {
        'gilt': dict(metallic=.75, roughness=.25),
        'copper': dict(metallic=.42, roughness=.46),
        'iron': dict(metallic=.65, roughness=.42),
        'glass': dict(roughness=.1, coat=.85),
        'sky': dict(roughness=.15, coat=.6),
        'smoke': dict(roughness=.18, coat=.72),
        'display': dict(roughness=.09, coat=.8, transmission=.94),
        'amber': dict(emit=True, emission=1.6),
        'light': dict(emit=True, emission=1.2),
    }
    # Keep woven awnings separate from the enamelled joinery they match.
    for key in ('pine', 'wine', 'navy', 'ivory'):
        paints['cloth_' + key] = paints[key]
        finish['cloth_' + key] = dict(roughness=.92, sheen=.36)
        if key != 'ivory':
            finish[key] = dict(roughness=.43, coat=.24, coat_roughness=.3)
    result = {key: material(key, tuple(v / 255 for v in bytes.fromhex(rgb)),
                            **finish.get(key, {})) for key, rgb in paints.items()}
    for key in ('pine', 'wine', 'navy', 'ivory'):
        result['cloth_' + key]['moppe_surface'] = 'canvas'
    for key in ('pine', 'wine', 'navy', 'oak', 'cane'):
        result[key]['moppe_surface'] = 'wood'
    for key in ('iron', 'gilt', 'copper'):
        result[key]['moppe_surface'] = 'metal'
    result['blind']['moppe_surface'] = 'linen'
    for _, _, wall, *_ in HOUSES:
        result[wall]['moppe_named_paint'] = True
    for key in ('stone', 'granite', 'oak', 'cane', 'slate', 'copper', 'tile'):
        result[key]['moppe_named_paint'] = True
    return result


class Block:
    def __init__(self, target, paints, far):
        self.target = target
        self.paints = paints
        self.far = far
        self.parts = defaultdict(list)
        self.face(0)

    def face(self, side):
        self.out = (FORWARD, RIGHT, -FORWARD, -RIGHT)[side]
        self.across = UP.cross(self.out)

    def point(self, x, y, z):
        return self.across * x + UP * y + self.out * z

    def box(self, paint, x, y, z, w, h, d):
        self.parts[paint].append(slab(self.point(x, y, z), (w/2, h/2, d/2),
                                      (self.across, UP, self.out)))

    def pane(self, paint, x, y, z, w, h):
        c = Cage()
        c.verts = [self.point(x + s*w/2, y + t*h/2, z)
                   for s, t in ((-1, -1), (1, -1), (1, 1), (-1, 1))]
        c.faces = [[0, 1, 2, 3]]
        self.parts[paint].append(c)

    def roof(self, paint, rings, sides=4, x=0, z=0):
        # A square's corners lie on the diagonals of its circumellipse.
        scale = math.sqrt(2) if sides == 4 else 1
        self.parts[paint].append(loft(
            [(V((x, y, z)), w*scale, d*scale) for y, w, d in rings],
            RIGHT, sides=sides, turn=math.pi/sides))

    def gable(self, wall, roof, y, w, d, rise, x=0, z=0, eave=.45):
        """A wall-coloured prism with its ridge running out from the
        face and two roof planes lapping it, the gable end to the street."""
        c = Cage()
        for s in (-1, 1):
            c.verts += [self.point(x - w/2, y, z + s*d/2),
                        self.point(x + w/2, y, z + s*d/2),
                        self.point(x, y + rise, z + s*d/2)]
        c.faces = [[0, 1, 2], [3, 5, 4], [0, 3, 4, 1], [1, 4, 5, 2],
                   [2, 5, 3, 0]]
        centre = self.point(x, y + rise/3, z)
        c.orient(lambda p: centre)
        self.parts[wall].append(c)
        run = math.hypot(w/2, rise)
        for s in (-1, 1):
            down = (self.across*(s*w/2) - UP*rise).normalized()
            normal = (self.across*(s*rise) + UP*(w/2)).normalized()
            mid = self.point(x + s*w/4, y + rise/2, z) + normal*.09
            self.parts[roof].append(slab(mid, (run/2 + eave, .09,
                                               d/2 + eave*.6),
                                         (down, normal, self.out)))

    def _facet(self, x, z, a, r, y, w, hgt):
        """A pane on one face of an octagonal turret at angle `a`."""
        out = V((math.cos(a), 0, math.sin(a)))
        side = UP.cross(out)
        c = Cage()
        centre = V((x, y, z)) + out*r
        c.verts = [centre + side*(s*w/2) + UP*(t*hgt/2)
                   for s, t in ((-1, -1), (1, -1), (1, 1), (-1, 1))]
        c.faces = [[0, 1, 2, 3]]
        return c

    def title(self, text, y=3.53, z=5.26, size=.57, paint='light'):
        font = bpy.data.curves.new(text, 'FONT')
        font.body = text
        font.align_x = font.align_y = 'CENTER'
        font.size = size
        font.resolution_u = 4
        font.space_character = 1.4
        obj = bpy.data.objects.new(text, font)
        self.target.users_collection[0].objects.link(obj)
        obj.parent = self.target
        obj.rotation_euler.x = math.pi/2
        obj.location = (0, -z, y)
        font.materials.append(self.paints[paint])
        bpy.context.view_layer.objects.active = obj
        obj.select_set(True)
        bpy.ops.object.convert(target='MESH')
        bpy.ops.object.select_all(action='DESELECT')

    def entrance(self, wall, trim, half, inside, outside, top):
        # A 2 m clear passage, including through the church tower.
        depth = outside - inside
        mid = (inside + outside)/2
        for s in (-1, 1):
            self.box(wall, s*(half+1)/2, (top-1.4)/2, mid,
                     half-1, top+1.4, depth)
            self.box(trim, s*1.1, .8, outside, .2, 4.4, .27)
            self.box('gilt', s*1.05, .8, outside+.15, .05, 4.4, .05)
        self.box(wall, 0, (top+3)/2, mid, 2, top-3, depth)
        self.box(trim, 0, 3.05, outside, 2.4, .3, .27)
        self.box('amber', 0, 3, outside+.15, 1.93, .12, .05)
        if not self.far:
            # A dressed sill bridges the paving and the lower oak floor.
            self.box('granite', 0, .05, mid, 2, .12, depth)
            for s in (-1, 1):
                # Open leaves folded into the reveals, brass pull and kick plate.
                self.box('oak', s*.976, 1.47, outside-.49, .048, 2.72, .96)
                self.box('gilt', s*.949, .24, outside-.49, .008, .24, .92)
                self.box('gilt', s*.913, 1.18, outside-.82, .035, .42, .035)
                for y in (.99, 1.37):
                    self.box('gilt', s*.93, y, outside-.82, .065, .025, .025)

    def storefront(self, trim, title):
        marquee = title.startswith('BIO') or title.endswith('HOTELL')
        canvas = title in ('BAGERI', 'KAFÉ', 'BLOMMOR', 'FISK', 'KONDITORI')
        self.box(trim, 0, 3.5, 5.1, 11.9, .78, .24)
        if marquee:
            self.box(trim, 0, 3.44, 5.77, 11.52, .83, 1.82)
            for y in (3.06, 3.83):
                self.box('amber', 0, y, 5.79, 11.62, .08, 1.88)
        if title == 'RÅDHUS':
            for x in (-5.5, -1.5, 1.5, 5.5):
                self.roof('ivory', [(-1.3, .33, .33), (.5, .33, .33),
                                    (.58, .24, .24), (3.6, .24, .24),
                                    (3.8, .4, .4)], 8, x, 5.65)
            self.box('cream', 0, 3.94, 5.4, 12.2, .32, 1.57)
        for x in (-3.3, 3.3):
            self.pane('glass' if self.far else 'smoke', x, 1.8, 5.025,
                      4, 2.52)
        if self.far:
            if canvas:
                for x in (-3.3, 3.3):
                    self.box(trim, x, 2.73, 5.66, 4.32, .32, 1.39)
            return
        if marquee:
            self.title(title, 3.45, 6.71, .67)
            for i in range(-13, 14):
                self.box('light', i*.4, 3, 6.44, .11, .09, .11)
        else:
            self.title(title)
        self.box('gilt', 0, 3.16, 5.24, 11.9, .045, .05)
        self.box('copper', 0, 3.85, 5.22, 12.04, .065, .27)
        for x in (-3.3, 3.3):
            # Put the merchandise behind a continuous pane. The transom
            # above it borrows the sky except where a lamp is burning.
            self.pane('display', x, 1.55, 5.215, 4, 1.9)
            self.box(trim, x, -.36, 5.05, 4.3, 1.9, .36)
            self.box('oak', x, .59, 5.16, 4.3, .08, .29)
            for k in (-1.5, -.5, .5, 1.5):
                self.pane('shadow', x+k, .29, 5.24, .91, .39)
                self.pane(trim, x+k, .29, 5.25, .81, .31)
            # The bookseller's two lit shelves, just behind the mullions.
            if title == 'BOKHANDEL':
                colours = ('gilt', 'brick', 'cream', 'sea', 'pine', 'rose')
                for row in range(2):
                    y = .83 + row*.57
                    self.pane('oak', x, y, 5.12, 3.98, .085)
                    for k in range(24):
                        h = .24 + .04*((k*3+row) % 5)
                        self.pane(colours[(k+row) % 6], x+(k-11.5)*.16,
                                  y+.04+h/2, 5.105, .135, h)
            elif title == 'APOTEK':
                self.pane('amber', x+.5, 1.79, 5.11, .78, .23)
                self.pane('amber', x+.5, 1.79, 5.12, .23, .78)
            elif title in ('KAFÉ', 'BAGERI', 'KONDITORI'):
                self.pane('oak', x, 1.15, 5.12, 3.96, .11)
                for k in range(8):
                    a = x+(k-3.5)*.5
                    self.pane('cream', a, 1.23, 5.16, .42, .06)
                    self.parts['gilt' if title == 'BAGERI' else 'rose'].append(
                        blob(V((a, 1.31, 5.12)), (.18, .1, .06), 6, 3))
                for a in (x-1.5, x+1.5):
                    self.pane('iron', a, 2.3, 5.12, .04, .44)
                    self.roof('amber', [(1.93, .21, .08), (2.15, .07, .04)],
                              8, a, 5.14)
            elif title == 'BLOMMOR':
                for k in range(8):
                    a = x+(k-3.5)*.5
                    self.pane('tile', a, .8, 5.12, .32, .36)
                    self.pane('lime', a, 1.13, 5.12, .22, .37)
                    for j in (-1, 0, 1):
                        self.pane(('petal', 'light', 'gold')[j], a+.12*j,
                                  1.33-.11*abs(j), 5.14, .13, .15)
            elif title.startswith('BIO'):
                for offset, colour in ((-1, 'rose'), (1, 'navy')):
                    self.pane('gilt', x+offset, 1.58, 5.11, 1.53, 1.73)
                    self.pane(colour, x+offset, 1.58, 5.12, 1.4, 1.6)
                    self.pane('amber', x+offset, 2.06, 5.14, 1.13, .22)
            for k in range(-2, 3):
                if title.startswith('BIO') and k % 2:
                    continue
                self.box(trim, x+k, 1.82, 5.16, .105, 2.6, .21)
                self.box('gilt', x+k, 1.57, 5.27, .019, 1.84, .018)
            self.box(trim, x, 2.52, 5.16, 4.1, .1, .25)
            for k in (-1.5, -.5, .5, 1.5):
                self.pane('amber' if x*k < 0 else 'sky', x+k, 2.81,
                          5.17, .86, .41)
            if not canvas:
                continue
            # Canvas and its hanging valance, alternately dyed and plain.
            slope = self.out - .32*UP
            for i in range(9):
                c = trim if i % 2 == 0 or title == 'KAFÉ' else 'ivory'
                a = x + (i-4)*.48
                self.parts['cloth_' + c].append(slab(
                    self.point(a, 2.89, 5.67), (.24, .04, .7),
                    (self.across, slope.cross(self.across).normalized(),
                     slope.normalized())))
                self.box('cloth_' + c, a, 2.58, 6.31, .48, .23, .08)
            self.box('cloth_ivory', x, 2.47, 6.35, 4.32, .032, .024)
            for s in (-1, 1):
                self.parts['iron'].append(tube(
                    [self.point(x+s*2, 1.95, 5.22),
                     self.point(x+s*2, 2.65, 6.28)], .025))
        for x in (-5.62, 5.62):
            self.box(trim, x, 1.12, 5, .44, 4.2, .41)
            self.box('gilt', x, 2.92, 5, .52, .17, .49)

    def windows(self, floors, trim, name):
        hotel = name == 'hotel'
        phase = sum(map(ord, name))
        for side in range(4):
            self.face(side)
            depth = 6 if side % 2 else 5
            n = 4 if side % 2 else 5
            for i in range(n):
                x = (i-(n-1)/2)*2.34
                if hotel:
                    self.box(trim, x, 4+floors*1.5, depth, 1.85, floors*3, .1)
                for row in range(0 if side else 1, floors+1):
                    y = 2.54 + 3*row if row else 2.05
                    seed = (i*13 + row*7 + side*3 + phase) % 17
                    pane = ('amber' if seed == 0 else
                            'sky' if seed < 5 else
                            'smoke' if seed > 12 else 'glass')
                    z = depth + (.065 if hotel else .018)
                    if self.far:
                        self.pane('ivory', x, y, z, 1.56, 2.04)
                        self.pane(pane, x, y, z+.05, 1.39, 1.85)
                        continue
                    # Splayed stone reveals. Only three exposed edges; the
                    # projecting sill closes the fourth. Keep the glass back
                    # against the wall, with a separate sky-facing fanlight.
                    frame = Cage()
                    for w, h, d in ((.81, 1.06, depth), (.81, 1.06, depth+.2),
                                    (.71, .96, depth+.2), (.65, .9, z)):
                        frame.verts.extend(self.point(x+s*w, y+t*h, d)
                                           for s, t in ((1, -1), (1, 1),
                                                        (-1, 1), (-1, -1)))
                    frame.faces = [[j, j+1, j+5, j+4]
                                   for ring in (0, 4, 8)
                                   for j in range(ring, ring+3)]
                    self.parts['ivory'].append(frame)
                    self.pane(pane, x, y-.33, z, 1.31, 1.3)
                    self.pane('sky' if pane == 'glass' else pane,
                              x, y+.61, z, 1.31, .58)
                    if seed in (1, 4, 11):
                        drop = {1: .38, 4: .82, 11: 1.17}[seed]
                        self.pane('blind', x, y+.9-drop/2, z+.012, 1.31, drop)
                    self.pane(trim, x, y, z+.03, .064, 1.92)
                    self.pane(trim, x, y+.32, z+.04, 1.34, .083)
                    self.box('granite', x, y-1.04, depth+.12, 1.8, .14, .34)
                    if not hotel and row == floors:
                        self.box('cream', x, y+1.05, depth+.08, 1.75, .18, .3)
                    if name in ('flora', 'cream') and not side and row == 1:
                        self.box(trim, x, y-.85, 5.34, 1.48, .24, .32)
                        self.box('leaf', x, y-.69, 5.34, 1.42, .15, .3)
                        for k in range(6):
                            self.box('petal' if k % 3 else 'gold',
                                     x+(k-2.5)*.25, y-.59+.06*(k % 2),
                                     5.46, .21, .19, .19)
                if (i in (0, n-1) and side == 0 and not self.far
                        and name in ('cream', 'rose', 'hotel', 'saffron', 'grand',
                             'mansard')):
                    # Painted steel Juliette balconies.
                    self.box('iron', x, 7.49, 5.29, 1.95, .13, .8)
                    self.box('iron', x, 8.33, 5.65, 1.96, .07, .07)
                    for k in range(-5, 6):
                        self.box('iron', x+k*.185, 7.91, 5.65, .04, .86, .04)
        self.face(0)

    def belfry(self, h):
        self.box('brick', 0, h+7, 0, 6.6, 15, 6.6)
        self.box('cream', 0, h+8, 0, 7, .42, 7)
        self.box('iron', 0, h+14, 0, 7.5, .52, 7.5)
        for side in range(4):
            self.face(side)
            for x in (-1.75, 0, 1.75):
                self.pane('shadow', x, h+5, 3.35, 1.03, 4.3)
            for paint, z, radius in [('gilt', 3.36, 2.25), ('navy', 3.44, 2)]:
                self.parts[paint].append(loft([
                    (self.point(0, h+11, d), radius, radius)
                    for d in (z-.1, z)], UP, sides=24))
            if not self.far:
                for k in range(12):
                    a = k*math.pi/6
                    self.pane('gilt', 1.73*math.cos(a), h+11+1.73*math.sin(a),
                              3.47, .18, .18)
            self.pane('ivory', 0, h+11.73, 3.51, .16, 1.62)
            self.pane('ivory', -.52, h+11, 3.53, 1.2, .16)
        self.face(0)
        self.roof('copper', [(h+14, 4, 4), (h+16, 2.3, 2.3),
                             (h+19, 2, 2), (h+21, .8, .8)])
        self.roof('iron', [(h+20, 1, 1), (h+29, .08, .08)], 8)
        self.parts['gilt'].append(blob(V((0, h+29, 0)), (.48, .48, .48)))

    def church(self, wall, roof):
        """Ålstad's brick church: a nave with lancets and a west tower
        carrying a copper broach spire over the street."""
        self.box('stone', 0, -1.75, -.6, 8.2, 3.5, 8.8)
        self.box('stone', 0, -1.75, 4.75, 4.6, 3.5, 1.9)
        for s in (-1, 1):
            self.box(wall, s*3.8, 4.75, -.6, .4, 9.5, 8.6)
            self.box(wall, s*2.95, 4.75, 3.55, 1.3, 9.5, .3)
        self.box(wall, 0, 4.75, -4.45, 7.2, 9.5, .9)
        self.entrance(wall, 'ivory', 2.3, 3.4, 5.7, 9.5)
        self.gable(wall, roof, 9.5, 8, 8.6, 5.2, z=-.6, eave=.4)
        self.box('ivory', 0, 9.4, -.6, 8.3, .25, 8.9)
        for side in (1, 3):
            self.face(side)
            for z in (-3, -.6, 1.8):
                self.pane('ivory', z, 5.6, 4.06, 1.3, 4.6)
                self.pane('sky', z, 5.4, 4.08, 1, 4.1)
                self.arch('ivory', z, 7.9, 4.06, 1.3, .8)
                self.arch('sky', z, 7.45, 4.08, 1, .65)
                if not self.far:
                    for k in (5.2, 6.4):
                        self.pane('iron', z, k, 4.1, 1, .05)
                    self.pane('iron', z, 5.4, 4.11, .05, 4.1)
            for z in (-4.5, -1.8, 1.2, 3.6):
                self.box(wall, z, 4.5, 4.15, .6, 8.4, .5)
        self.face(0)
        # The tower, flush with the shopfronts and stepping in once.
        t = 3.4
        self.box(wall, 0, 12.75, t, 4.6, 6.5, 4.6)
        self.box('ivory', 0, 16.1, t, 4.9, .35, 4.9)
        self.box(wall, 0, 19, t, 4.1, 6, 4.1)
        self.box('ivory', 0, 22.1, t, 4.5, .4, 4.5)
        for side in range(4):
            self.face(side)
            c = FORWARD*t
            x0, z0 = c.dot(self.across), c.dot(self.out)
            for x in (-.8, .8):
                self.pane('shadow', x0 + x, 19.4, z0 + 2.06, .8, 3.4)
                self.arch('shadow', x0 + x, 21.1, z0 + 2.06, .8, .5)
        self.face(0)
        # West door, a rose window and a clockless face of brick lacework.
        self.roof('ivory', [(3.2, 1.05, .1), (4.3, .1, .1)], 4, 0, t + 2.3)
        self.parts['ivory'].append(loft(
            [(V((0, 8.5, t + 2.3)), 1.2, 1.2),
             (V((0, 8.5, t + 2.36)), 1.2, 1.2)], RIGHT, sides=16))
        self.parts['amber'].append(loft(
            [(V((0, 8.5, t + 2.34)), 1, 1),
             (V((0, 8.5, t + 2.4)), 1, 1)], RIGHT, sides=16))
        if not self.far:
            for k in range(8):
                a = k*math.pi/4
                self.pane('ivory', .5*math.cos(a), 8.5 + .5*math.sin(a),
                          t + 2.42, .12, .12)
            for x in (-1.2, 1.2):
                self.pane('sky', x, 12.6, t + 2.31, .6, 2.2)
        for x in (-2.05, 2.05):
            for z in (t - 2.05, t + 2.05):
                self.roof('copper', [(22.2, .3, .3), (24.2, .03, .03)], 4,
                          x, z)
        self.roof('copper', [(22.2, 2.1, 2.1), (25, 1.4, 1.4),
                             (37, .06, .06)], 8, 0, t)
        self.roof('gilt', [(36.8, .04, .04), (39.2, .03, .03)], 4, 0, t)
        self.box('gilt', 0, 38.7, t, .7, .07, .07)
        self.parts['gilt'].append(blob(V((0, 37.4, t)), (.24,)*3, 8, 4))
        for x in (-2.3, 2.3):
            self.box('iron', x, 4.5, -4.95, .13, 9, .14)

    def arch(self, paint, x, y, z, w, h):
        """A pointed head on a pane: a triangle `h` tall over width `w`."""
        c = Cage()
        c.verts = [self.point(x - w/2, y, z), self.point(x + w/2, y, z),
                   self.point(x, y + h, z)]
        c.faces = [[0, 1, 2]]
        self.parts[paint].append(c)

    def interior(self, name, trim, title):
        church = name == 'church'
        half = 3.6 if church else 4.65
        front = 3.4 if church else 4
        ceiling = 9.275 if church else 3.825
        # Oak boards, an inlaid runner and a painted dado.
        for i in range(16):
            self.box('cane' if i % 3 else 'oak', (i-7.5)*half/8,
                     .025, front/2-2, half/8, .05, front+4)
        self.box('wine' if church else trim, 0, .055, 0, 1.85, .01, 6.5)
        for s in (-1, 1):
            self.box('flax', s*.83, .065, 0, .055, .01, 6.46)
            self.box('oak', s*(half-.04), .55, front/2-2, .1, 1.05, front+4)
            self.box('gilt', s*(half-.05), 1.1, front/2-2, .14, .07, front+4)
            for z in (-2.45, 0, 2.45):
                x = s*(half-.13)
                self.box(trim, x, 2.12, z, .1, 1.68, 1.58)
                self.box('light', x-s*.06, 2.12, z, .04, 1.47, 1.38)
                self.box('oak', x-s*.1, 2.12, z, .05, 1.53, .06)
                self.box('oak', x-s*.1, 2.36, z, .05, .06, 1.41)
            # Pendant lights above the two rows of fittings.
            x = s*(2.1 if church else 2.8)
            for z in (-1.5, 1.5):
                self.box('iron', x, (ceiling+3)/2, z, .04, ceiling-3, .04)
                self.roof('gilt', [(2.89, .41, .41), (3.12, .1, .1)], 8, x, z)
                self.roof('light', [(2.68, .13, .13), (2.9, .32, .32)], 8, x, z)
            self.fittings(name, trim, x)

        self.box('cream', 0, 1.91, -3.96, half*2, 3.8, .1)
        if church:
            for x in (-2, 0, 2):
                self.pane('navy', x, 4.5, -3.88, 1.48, 4.8)
                self.arch('navy', x, 6.9, -3.88, 1.48, .91)
                for i, c in enumerate(('amber', 'rose', 'light')):
                    self.pane(c, x+(i-1)*.42, 4.5, -3.85, .35, 4.46)
            self.box('gilt', 0, 2.6, -3.71, .16, 2.9, .14)
            self.box('gilt', 0, 3.2, -3.7, 1.38, .16, .14)
        elif name == 'cinema':
            self.box('iron', 0, 2, -3.84, 5.4, 2.85, .16)
            self.pane('light', 0, 2, -3.74, 5.16, 2.63)
            self.title('RÖDA KVARN', 2, -3.71, .52, 'wine')
            for s in (-1, 1):
                for i in range(6):
                    self.box('wine' if i % 2 else 'oxblood', s*(2.8+i*.27),
                             1.92, -3.78, .28, 3.78, .29 if i % 2 else .47)
        else:
            self.box(trim, 0, 2.95, -3.84, 7, .84, .18)
            self.title(title, 2.95, -3.72, .56)
            for y in (.62, 1.21, 1.8, 2.39):
                self.box('oak', 0, y, -3.71, 6.6, .08, .46)
            for x in (-3.25, -1.1, 1.1, 3.25):
                self.box('bark', x, 1.23, -3.73, .09, 2.4, .39)
            colours = ('pine', 'brick', 'cane', 'navy', 'sage', 'wine')
            for row in range(3):
                for i in range(18):
                    x = (i-8.5)*.36
                    y = .66 + row*.59
                    h = .26+.05*((i*3+row) % 5)
                    self.box(colours[(i+row) % 6], x, y+h/2, -3.71,
                             .24, h, .28)
                    self.pane('ivory', x, y+.16, -3.56, .15, .06)

    def fittings(self, name, trim, x):
        # One collision rectangle per side: 1.4 by 4 m, centred at (x, 0).
        if name in ('church', 'cinema'):
            for z in (-1.6, 0, 1.6):
                for dx in (-.64, .64):
                    self.box('oak', x+dx, .38, z, .12, .66, .68)
                self.box('oak', x, .5, z, 1.4, .1, .72)
                self.box('oak', x, .77, z+.32, 1.4, .72, .13)
                if name == 'cinema':
                    for dx in (-.32, .32):
                        self.box('wine', x+dx, .61, z-.05, .59, .12, .55)
                        self.box('wine', x+dx, .96, z+.21, .59, .62, .15)
            return
        if name == 'cream' or (x < 0 and name in ('hotel', 'grand', 'guild')):
            for z in (-1, 1):
                self.roof('iron', [(.05, .34, .34), (.11, .06, .06),
                                   (.82, .06, .06)], 8, x, z)
                self.roof('ivory', [(.82, .55, .55), (.9, .55, .55)], 12, x, z)
                self.box('amber', x, 1, z, .12, .2, .12)
                for s in (-1, 1):
                    self.box('oak', x, .26, z+s*.73, .48, .42, .4)
                    self.box(trim, x, .51, z+s*.73, .55, .1, .49)
                    self.box(trim, x, .78, z+s*.95, .55, .53, .1)
            return
        self.box(trim, x, .52, 0, 1.28, .94, 3.88)
        self.box('gilt', x, .92, 0, 1.31, .04, 3.92)
        self.box('oak', x, 1.05, 0, 1.4, .12, 4)
        if name in ('hall', 'hotel', 'grand'):
            self.box('pine', x, 1.12, 0, .91, .02, 1.45)
            self.box('ivory', x, 1.15, 0, .59, .04, .42)
            self.roof('gilt', [(1.11, .17, .17), (1.24, .06, .06)], 8, x, 1)
            self.box('gilt', x, 1.39, -1, .05, .56, .05)
            self.roof('amber', [(1.58, .29, .29), (1.9, .17, .17)], 8, x, -1)
            return
        for i in range(6):
            z = (i-2.5)*.63
            c = ('rose', 'pine', 'gold', 'navy')[i % 4]
            if name in ('saffron', 'guild', 'sea'):
                self.box('ivory', x, 1.14, z, 1.15, .06, .5)
                food = {'saffron': 'gold', 'guild': 'rose', 'sea': 'sky'}
                self.parts[food[name]].append(blob(
                    V((x, 1.29, z)), (.49, .14, .21), 8, 4))
            elif name == 'flora':
                self.roof('tile', [(1.11, .16, .16), (1.44, .25, .25)], 8, x, z)
                self.parts['leaf'].append(blob(V((x, 1.57, z)), (.29,)*3, 6, 3))
                self.parts[c].append(blob(V((x, 1.82, z)), (.18,)*3, 6, 3))
            elif name in ('brick', 'jugend'):
                self.roof(c, [(1.11, .2, .2), (1.49, .2, .2),
                              (1.56, .08, .08)], 8, x, z)
                self.box('gilt', x, 1.6, z, .16, .09, .16)
            else:
                for j in range(2+i % 3):
                    self.box(c, x, 1.16+j*.1, z, .68, .1, .46)
                    self.box('ivory', x, 1.16+j*.1, z, .69, .06, .44)

    def house(self, name, floors, wall, roof, trim, title):
        if not self.far:
            self.interior(name, trim, title)
        if name == 'church':
            return self.church(wall, roof)
        h = 4 + 3*floors
        self.box('stone', 0, -1.75, 0, 12.08, 3.5, 10.08)
        for x in (-5.325, 5.325):
            self.box('granite', x, 2, 0, 1.35, 4, 10)
        self.box('granite', 0, 2, -4.5, 9.3, 4, 1)
        self.entrance('granite', trim, 4.65, 4, 5, 4)
        self.box(wall, 0, h/2+2, 0, 12, h-4, 10)
        self.box('cream', 0, 4, 0, 12.45, .35, 10.45)
        self.box('ivory', 0, h, 0, 12.53, .43, 10.53)
        self.box('iron', 0, h+.27, 0, 12.68, .18, 10.68)
        self.storefront(trim, title)
        self.windows(floors, trim, name)
        if name == 'hall':
            self.belfry(h)
        elif name == 'hotel':
            self.box('navy', 0, h+1.3, 0, 9, 2.43, 7)
            self.box('copper', 0, h+2.6, 0, 9.6, .43, 7.6)
            self.roof('iron', [(h+2, .2, .2), (h+9, .055, .055)], 8)
            if not self.far:
                self.title(title, h+1.36, 3.55, 1.4)
        elif name == 'cinema':
            # Deco fins carry the neon above the parapet.
            for i in range(-2, 3):
                rise = 4-abs(i)*1.2
                self.box('wine', i*2.34, h+rise/2, 3.8, 2.32, rise, 2.7)
                self.box('amber', i*2.34, h+rise/2, 5.19, .13, rise, .14)
                for s in (-1, 1):
                    self.box('cream', i*2.34+s, (h+rise+4)/2, 5.23,
                             .24, h+rise-4, .52)
            if not self.far:
                self.title('BIO', h+1.56, 5.56, 1.5)
        elif name == 'mansard':
            # A steep slated mansard with arched dormers in its lower slope.
            self.roof(roof, [(h+.3, 6.3, 5.3), (h+3.3, 5.55, 4.55),
                             (h+3.6, 4.1, 3.1), (h+4.3, 3.2, 2.2)])
            self.box('iron', 0, h+3.42, 0, 11.25, .1, 9.25)
            for x in (-3.9, -1.3, 1.3, 3.9):
                self.box('ivory', x, h+1.75, 4.65, 1.25, 2.1, 1.1)
                self.pane('navy', x, h+1.6, 5.21, .82, 1.3)
                self.roof('ivory', [(h+2.25, .62, .6), (h+2.8, .2, .6)],
                          4, x, 4.65)
            for x in (-3.3, 3.3):
                self.box('brick', x, h+4.6, 0, .9, 1.6, .9)
                self.box('iron', x, h+5.4, 0, 1.1, .16, 1.1)
        elif name == 'jugend':
            # An onion-domed corner turret and a two-storey oriel.
            self.roof(roof, [(h+.3, 6.32, 5.32), (h+3.4, 4.6, 3.6),
                             (h+5.2, 1.2, .2)])
            tx, tz = -4.75, 3.75
            self.roof(wall, [(h-9, 1.75, 1.75), (h+2.2, 1.75, 1.75)], 8,
                      tx, tz)
            self.roof('ivory', [(h+2.1, 1.95, 1.95), (h+2.5, 1.95, 1.95)], 8,
                      tx, tz)
            self.roof('copper~', [(h+2.45, 1.8, 1.8), (h+3.4, 2.15, 2.15),
                                 (h+4.4, 1.55, 1.55), (h+5.4, .5, .5),
                                 (h+6.5, .1, .1)], 8, tx, tz)
            self.roof('gilt', [(h+6.3, .07, .07), (h+8, .03, .03)], 4,
                      tx, tz)
            self.parts['gilt'].append(blob(V((tx, h+7.2, tz)), (.2,)*3, 8, 4))
            for k in range(8):
                a = k*math.pi/4 + math.pi/8
                for y in range(3):
                    self.parts['glass'].append(self._facet(
                        tx, tz, a, 1.78, h-6.2+3*y, .78, 1.7))
            self.box(wall, 1.17, 8.5, 5.6, 4.2, 6.2, 1.2)
            self.box('ivory', 1.17, 11.75, 5.7, 4.6, .4, 1.4)
            self.box('ivory', 1.17, 5.3, 5.65, 4.4, .3, 1.3)
            for y in (7.05, 10.05):
                for x in (-.5, 1.17, 2.84):
                    self.pane('shadow', x, y, 6.22, 1.36, 2.04)
                    self.pane('sky', x, y, 6.24, 1.18, 1.86)
            self.box('brick', 3, h+3.2, -.8, 1, 3.6, 1.21)
        elif name == 'warehouse':
            # A street gable with loading doors and a hoist beam.
            self.gable(wall, roof, h+.2, 12.1, 10.1, 6.2)
            for x in (-1.6, 1.6):
                self.pane('navy', x, h+1.9, 5.08, .95, 1.45)
                self.pane('ivory', x, h+1.9, 5.07, 1.1, 1.6)
            self.parts['ivory'].append(loft(
                [(V((0, h+3.9, 5.0)), .62, .62), (V((0, h+3.9, 5.1)), .62, .62)],
                RIGHT, sides=12))
            self.parts['amber'].append(loft(
                [(V((0, h+3.9, 5.08)), .46, .46),
                 (V((0, h+3.9, 5.14)), .46, .46)], RIGHT, sides=12))
            self.box('oak', 0, h+5.4, 5.6, .32, .32, 2.2)
            self.box('iron', 0, h+4.6, 6.5, .04, 1.5, .04)
            self.box('iron', 0, h+3.85, 6.5, .25, .12, .25)
            for row in range(1, floors+1):
                y = 2.54 + 3*row
                self.pane('oak', 0, y, 5.2, 1.5, 2.3)
                self.pane('iron', 0, y, 5.21, .06, 2.3)
            for k in range(1, 6):
                self.box('ivory', 0, h+.1+k*1.05, 5.15, 12.4 - k*2.04, .12,
                         .2)
        elif name == 'grand':
            # Copper mansard, twin corner domes and a pediment.
            self.roof(roof, [(h+.3, 6.3, 5.3), (h+3.2, 5.4, 4.4),
                             (h+3.6, 3.6, 2.6)])
            self.box('iron', 0, h+3.5, 0, 10.8, .1, 8.8)
            self.gable(wall, roof, h+.4, 5.2, 1.2, 2.7, z=4.6, eave=.25)
            self.parts['amber'].append(loft(
                [(V((0, h+1.45, 5.25)), .55, .55),
                 (V((0, h+1.45, 5.31)), .55, .55)], RIGHT, sides=12))
            for tx in (-4.6, 4.6):
                tz = 3.7
                self.roof('ivory', [(h-.4, 1.5, 1.5), (h+2.6, 1.5, 1.5)], 8,
                          tx, tz)
                for k in range(8):
                    a = k*math.pi/4 + math.pi/8
                    self.parts['sky'].append(self._facet(
                        tx, tz, a, 1.52, h+1.1, .6, 1.4))
                self.roof('copper~', [(h+2.5, 1.7, 1.7), (h+3.4, 1.62, 1.62),
                                     (h+4.4, 1.05, 1.05), (h+4.9, .28, .28),
                                     (h+5.6, .25, .25), (h+5.9, .05, .05)],
                          8, tx, tz)
                self.roof('iron', [(h+5.8, .05, .05), (h+9.5, .035, .035)],
                          4, tx, tz)
                self.box('navy', tx + .45, h+8.9, tz, .85, .55, .02)
                self.box('gilt', tx + .45, h+8.9, tz, .85, .1, .03)
                self.box('gilt', tx + .25, h+8.9, tz, .1, .55, .03)
            for x in (-2, 2):
                self.box('brick', x, h+4.4, -1.5, .9, 1.8, .9)
            if not self.far:
                for k in range(-5, 6):
                    self.box('iron', k*.8, h+.65, 5.32, .05, .5, .05)
                self.box('iron', 0, h+.9, 5.32, 9, .05, .05)
        elif name == 'guild':
            self.roof(roof, [(h+.3, 6.3, 5), (h+6, .18, 5)])
            for i in range(6):
                self.box(wall, 0, h+.83+i, 5, 12-2*i, 1, .48)
                self.box('cream', 0, h+1.31+i, 5, 12.35-2*i, .17, .7)
            for x in (-2, 0, 2):
                self.pane('cream', x, h+1.9, 5.37, 1.23, 1.96)
                self.pane('navy', x, h+1.9, 5.39, 1.04, 1.75)
            self.box('gilt', 0, h+6.98, 5, .1, 1.45, .1)
            self.parts['gilt'].append(blob(V((0, h+7.7, 5)), (.24,)*3, 8, 4))
        else:
            ridge = name in ('cream', 'sea')
            profile = [(h+.3, 6.32, 5.32)]
            if not ridge:
                profile.append((h+2.8, 5.23, 4.2))
            profile.append((h+4, 6.3 if ridge else 4, .12))
            self.roof(roof, profile)
            self.box('brick', 3, h+3.2, -.8, 1, 3.6, 1.21)
            self.box('iron', 3, h+5, -.8, 1.25, .23, 1.45)
            for x in ((0, 3.6) if name == 'rose' else (-3.6, 0, 3.6)):
                self.box(wall, x, h+1.36, 3.87, 1.64, 2.22, 2.2)
                self.pane('navy', x, h+1.59, 5, 1.19, 1.47)
                self.roof(roof, [(h+2.4, .99, 1.23), (h+3.13, .06, .98)],
                          x=x, z=3.9)
            if name == 'rose':
                self.roof(wall, [(h+.1, 1.7, 1.7), (h+3, 1.7, 1.7)],
                          8, -4.52, 3.54)
                self.roof('copper', [(h+2.95, 2, 2), (h+4, 1.65, 1.65),
                                     (h+7.85, .06, .06)], 8, -4.52, 3.54)
        if not self.far:
            for x in (-5.84, 5.84):
                for z in (-4.85, 4.85):
                    # Alternating long and short quoins, bed joints aligned
                    # across the return. A dark core shows in the gaps.
                    self.box('stone', x, h/2+2, z, .42, h-4, .4)
                    for course in range(floors*4):
                        w, d = (.54, .46) if course % 2 else (.46, .54)
                        self.box('cream', x, 4.375+course*.75, z, w, .72, d)
            for x in (-5.42, 5.42):
                self.box('iron', x, h/2, -5.14, .13, h+.24, .14)

    def lamp(self):
        self.roof('iron', [(-.65, .19, .19), (.48, .19, .19),
                           (.75, .09, .09), (3.57, .055, .055)], 8)
        self.roof('gilt', [(3.32, .12, .12), (3.52, .27, .27)], 8)
        self.roof('amber', [(3.51, .21, .21), (4.12, .32, .32)], 8)
        self.roof('pine', [(4.11, .43, .43), (4.39, .09, .09)], 8)
        for x in (-1, 1):
            for z in (-1, 1):
                self.box('iron', x*.18, 3.8, z*.18, .045, .68, .045)

    def tree(self, autumn, far=False):
        """A street linden or maple: a flared trunk forking into limbs,
        each carrying a lumpy smooth-shaded crown cluster."""
        self.roof('iron', [(-.38, .48, .48), (.12, .48, .48)], 10)
        self.roof('bark~', [(-.7, .26, .26), (.15, .2, .2), (.5, .16, .16),
                            (2.4, .14, .14), (3.4, .1, .1)], 7)
        colours = (('ember', 'russet', 'flame', 'gold') if autumn else
                   ('canopy', 'leaf', 'crown', 'lime'))
        clusters = [(0, 6.1, 0, 1.55), (1.25, 4.9, .35, 1.3),
                    (-1.1, 5.05, .7, 1.25), (.3, 4.75, -1.25, 1.3),
                    (-.55, 4.5, -.85, 1.1), (.9, 5.9, -.6, 1.15),
                    (-.8, 6.25, .55, 1.05), (.5, 7.2, .25, 1.0),
                    (-.25, 3.9, 1.15, .95)]
        if far:
            clusters = [(0, 5.7, 0, 2.05), (.95, 4.8, .3, 1.5),
                        (-.85, 4.9, -.5, 1.5)]
        for i, (x, y, z, r) in enumerate(clusters):
            top = V((x, y, z))
            if i and not far:
                fork = UP*(2.3 + .25*(i % 3))
                self.parts['bark~'].append(loft(
                    [(fork, .1, .1), (fork.lerp(top, .55), .07, .07),
                     (top.lerp(fork, .3), .04, .04)], RIGHT, sides=5))
            k = 3.1 + i
            self.parts[colours[(i*3) % 4] + '~'].append(blob(
                top, (r, r*.86, r), 9 if far else 10, 5 if far else 6,
                lambda u, p, k=k: p*(1 + .13*math.sin(k*u.x + 5*u.z) +
                                     .09*math.sin(7*u.y + k*u.z))))

    def cafe(self):
        """Two tables and four chairs under a striped parasol."""
        for tx in (-.75, .75):
            self.roof('iron', [(0, .22, .22), (.04, .22, .22),
                               (.05, .03, .03), (.72, .03, .03)], 8, tx)
            self.roof('ivory', [(.72, .33, .33), (.76, .33, .33)], 12, tx)
            self.parts['amber'].append(blob(V((tx, .83, 0)), (.05, .07, .05),
                                            6, 3))
            for cz in (-.48, .48):
                for dx in (-.18, .18):
                    for dz in (-.18, .18):
                        self.box('iron', tx+dx, .22, cz+dz, .03, .45, .03)
                self.box('cane', tx, .46, cz, .42, .05, .42)
                bz = cz + (.2 if cz > 0 else -.2)
                self.box('cane', tx, .7, bz, .42, .45, .04)
        self.roof('oak', [(0, .05, .05), (2.6, .03, .03)], 6)
        for i in range(8):
            a0, a1 = i*math.pi/4, (i+1)*math.pi/4
            c = Cage()
            c.verts = [V((0, 2.7, 0)),
                       V((1.6*math.cos(a0), 2.15, 1.6*math.sin(a0))),
                       V((1.6*math.cos(a1), 2.15, 1.6*math.sin(a1)))]
            c.faces = [[0, 2, 1]]
            self.parts['wine' if i % 2 else 'ivory'].append(c)
            self.parts['wine' if i % 2 else 'ivory'].append(
                self._flip(c))

    def _flip(self, c):
        d = Cage()
        d.verts = [v.copy() for v in c.verts]
        d.faces = [list(reversed(f)) for f in c.faces]
        return d

    def planter(self):
        self.box('granite', 0, .25, 0, 1.6, .55, .7)
        self.box('stone', 0, .53, 0, 1.7, .08, .8)
        self.box('bark', 0, .55, 0, 1.4, .06, .5)
        for i in range(9):
            x = (i - 4)*.15
            self.parts['canopy~'].append(blob(
                V((x, .7 + .05*(i % 3), .03*(i % 2))), (.14, .16, .2), 6, 3))
            self.parts[('petal', 'gold', 'light')[i % 3] + '~'].append(
                blob(V((x + .05, .84 + .04*(i % 2), -.05)), (.07,)*3, 5, 3))

    def kiosk(self):
        """A round advertising pillar, a Litfaßsäule in Swedish colours."""
        self.roof('pine', [(-.3, .62, .62), (.3, .62, .62)], 12)
        self.roof('cream', [(.3, .55, .55), (2.4, .55, .55)], 12)
        for k, c in enumerate(('rose', 'sea', 'gold', 'navy', 'wine',
                               'sage')):
            a = k*math.pi/3
            self.parts[c].append(self._facet(0, 0, a, .565, 1.4, .5, 1.5))
        self.roof('pine', [(2.4, .64, .64), (2.55, .64, .64),
                           (2.9, .3, .3), (3.1, .05, .05)], 12)

    def person(self, coat, legs, hair, seated=False, skirt=False,
               hat=None, bag=None):
        """A figure 1.7 m tall, standing at ease or seated on a chair
        seat 0.46 m up, facing +Z."""
        hip = .5 if seated else .92
        if seated:
            for x in (-.1, .1):
                self.parts[legs + '~'].append(tube(
                    [V((x, hip, -.05)), V((x*1.2, hip + .02, .4)),
                     V((x*1.2, .08, .45))], .075, RIGHT, 6))
                self.box('shadow', x*1.2, .05, .52, .11, .08, .24)
        else:
            for x in (-.1, .1):
                self.parts[legs + '~'].append(tube(
                    [V((x, hip, 0)), V((x*1.1, .48, .02)),
                     V((x*1.2, .08, 0))], .075, RIGHT, 6))
                self.box('shadow', x*1.2, .05, .06, .11, .08, .26)
        base = hip - .05
        if skirt:
            self.parts[coat + '~'].append(loft(
                [(V((0, .45 if not seated else base, 0)), .3, .22),
                 (V((0, base + .15, 0)), .2, .14)], RIGHT, 10))
        torso = [(V((0, base, 0)), .19, .13), (V((0, base + .28, 0)), .18, .12),
                 (V((0, base + .52, 0)), .22, .13),
                 (V((0, base + .62, 0)), .13, .09)]
        if not seated and not skirt:
            torso.insert(0, (V((0, base - .25, 0)), .21, .14))
        self.parts[coat + '~'].append(loft(torso, RIGHT, 10))
        neck = base + .62
        self.parts['skin~'].append(blob(V((0, neck + .16, .01)),
                                        (.095, .12, .105), 10, 6))
        self.parts[hair + '~'].append(blob(V((0, neck + .21, -.02)),
                                           (.1, .085, .1), 10, 5))
        if hat:
            self.roof(hat + '~', [(neck + .26, .17, .17), (neck + .28, .17, .17),
                                  (neck + .29, .1, .1), (neck + .38, .09, .09)],
                      10)
        for x in (-1, 1):
            hand = (V((x*.25, hip + .22, .36)) if seated else
                    V((x*.27, hip - .05, .03)))
            self.parts[coat + '~'].append(tube(
                [V((x*.2, neck - .05, 0)), V((x*.25, neck - .3, 0)),
                 hand], .055, UP, 6))
            self.parts['skin~'].append(blob(hand, (.04, .05, .04), 6, 3))
        if bag:
            self.box(bag, .32, hip - .05, 0, .08, .32, .36)

    def bicycle(self):
        """A city bicycle in its stand, upright, along +X."""
        for x in (-.55, .55):
            self.parts['iron'].append(torus(V((x, .34, 0)), FORWARD, UP,
                                            .32, (.025, .02), 20, 4))
        frame = [V((-.55, .34, 0)), V((-.1, .34, 0)), V((-.18, .86, 0)),
                 V((.38, .82, 0)), V((.55, .34, 0))]
        for a, b in ((0, 1), (1, 2), (2, 0), (1, 3), (2, 3), (3, 4)):
            self.parts['pine'].append(tube([frame[a], frame[b]], .02,
                                           FORWARD, 5))
        self.parts['iron'].append(tube([V((.38, .82, 0)), V((.36, 1.0, 0))],
                                       .015, FORWARD, 4))
        self.box('iron', .33, 1.0, 0, .05, .03, .52)
        self.box('shadow', -.2, .92, 0, .25, .05, .12)
        self.box('cane', .62, .85, 0, .3, .2, .3)

    def bench(self):
        for x in (-.73, .73):
            for z in (-.22, .22):
                self.box('iron', x, .08, z, .08, .87, .08)
            self.box('iron', x, .48, 0, .1, .08, .62)
            self.box('iron', x, .77, -.23, .08, .6, .08)
        for i in range(4):
            self.box('oak', 0, .54, (i-1.5)*.15, 1.88, .07, .125)
        for i in range(3):
            self.box('oak', 0, .72+.14*i, -.17, 1.88, .11, .07)

    def fountain(self):
        self.roof('stone', [(-1, 1.74, 1.74), (.29, 1.74, 1.74)], 16)
        rim = Cage()
        prev = None
        for h, r in [(.27, 1.74), (.49, 1.74), (.52, 1.84), (.64, 1.84),
                     (.67, 1.81), (.67, 1.62), (.64, 1.59), (.27, 1.59)]:
            ring = rim.ring(UP*h, UP, RIGHT, r, r, 16, math.pi/16)
            if prev:
                for i in range(16):
                    rim.faces.append([prev[i-1], prev[i], ring[i], ring[i-1]])
            prev = ring
        self.parts['granite'].append(rim)
        self.roof('copper', [(.28, .53, .53), (.9, .31, .31),
                             (1.44, .18, .18), (1.76, .97, .97),
                             (1.9, 1, 1), (1.92, .17, .17),
                             (2.57, .1, .1), (2.78, .55, .55)], 16)
        self.parts['gilt'].append(blob(UP*3.07, (.31,)*3))
        for i in range(8):
            a = math.pi*i/4
            out = V((math.cos(a), 0, math.sin(a)))
            self.parts['copper'].append(loft([
                (UP*1.84 + out*.76, .11, .11),
                (UP*1.91 + out*.9, .072, .072),
                (UP*1.91 + out*.98, .065, .065)], UP, sides=10))
            self.parts['gilt'].append(tube(
                [UP*1.91 + out*.97, UP*1.89 + out*1.005], .078, UP, 10))

    def finish(self):
        # A key ending in ~ is shaded smooth: domes, crowns and figures.
        for name, pieces in self.parts.items():
            part(self.target, name, merge(*pieces),
                 self.paints[name.rstrip('~')], levels=0,
                 smooth=name.endswith('~'))


bpy.ops.wm.read_factory_settings(use_empty=True)
collection = bpy.data.collections.new('Station quarters')
bpy.context.scene.collection.children.link(collection)
paints = palette()
for i, spec in enumerate(HOUSES):
    for tier in ('', '_far'):
        name = spec[0] + tier
        origin = V((i*16, 0, -17 if tier else 0))
        block = Block(assembly(name, collection, origin, mesh=name),
                      paints, bool(tier))
        if not tier:
            # Sample broad walls under cornices and awnings. Keep the grid
            # wider than a sash so small fittings stay at authored density.
            block.target['moppe_ao_spacing'] = 2.1
        block.house(*spec)
        block.finish()
# Coat, legs, hair, then seated, skirt, hat and bag.
FOLK = {
    'folk_coat': ('navy', 'denim', 'hair', False, False, 'umber', None),
    'folk_dress': ('rose', 'shadow', 'flax', False, True, None, 'oak'),
    'folk_jacket': ('pine', 'umber', 'shadow', False, False, None, None),
    'folk_mac': ('wine', 'iron', 'hair', False, False, 'iron', 'shadow'),
    'folk_seated': ('ochre', 'navy', 'shadow', True, False, None, None),
    'folk_reader': ('sea', 'shadow', 'russet', True, True, 'cream', None),
}
ITEMS = ['lamp', 'linden', 'maple', 'linden_far', 'maple_far', 'bench',
         'fountain', 'cafe', 'planter', 'kiosk', 'bicycle', *FOLK]
for i, name in enumerate(ITEMS):
    item = Block(assembly(name, collection, V((i*6, 0, 12)), mesh=name),
                 paints, False)
    if name.startswith(('linden', 'maple')):
        item.tree(name.startswith('maple'), name.endswith('_far'))
    elif name in FOLK:
        coat, legs, hair, seated, skirt, hat, bag = FOLK[name]
        item.person(coat, legs, hair, seated, skirt, hat, bag)
    else:
        getattr(item, name)()
    item.finish()
bpy.context.preferences.filepaths.save_version = 0
bpy.ops.wm.save_as_mainfile(filepath=os.path.abspath(OUT), compress=True)
