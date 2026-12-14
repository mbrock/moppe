"""The station quarters. Rebuild with Blender -b -t 4 --factory-startup
--python tools/figure/city.py, then export_model.py -- city_model.

Each block fills a 12 by 10 m plot, front door on +Z. The stone basement
and shop door extend below street grade so each plot can step independently.
The second row in Blender is the distant silhouette of the first.
"""

from collections import defaultdict
import math
import os
import sys

import bpy

sys.path.insert(0, os.path.dirname(__file__))
from shapes import (V, RIGHT, UP, FORWARD, Cage, assembly, blob, loft,
                    material, merge, part, slab)

OUT = os.path.join(os.path.dirname(__file__), '../../models/city.blend')

# Name, upper floors, plaster, roof, joinery, fascia lettering.
HOUSES = [
    ('saffron', 3, 'ochre', 'slate', 'pine', 'BAGERI'),
    ('rose', 4, 'rose', 'copper', 'wine', 'BOKHANDEL'),
    ('sea', 2, 'sea', 'tile', 'navy', 'FISK'),
    ('brick', 5, 'brick', 'slate', 'pine', 'APOTEK'),
    ('cream', 3, 'cream', 'tile', 'wine', 'KAFÉ'),
    ('guild', 3, 'umber', 'tile', 'navy', 'KONDITORI'),
    ('flora', 2, 'sage', 'slate', 'pine', 'BLOMMOR'),
    ('cinema', 4, 'honey', 'copper', 'wine', 'BIO RÖDA KVARN'),
    ('hotel', 9, 'ivory', 'copper', 'navy', 'HOTELL'),
    ('hall', 3, 'brick', 'copper', 'pine', 'RÅDHUS'),
]


def palette():
    paints = {
        'ochre': 'eab257', 'rose': 'd98969', 'sea': '8baead',
        'brick': 'a14e38', 'cream': 'f3dcab', 'ivory': 'fff1d4',
        'stone': '756964', 'granite': 'afa29a', 'tile': 'b55336',
        'pine': '19554c', 'wine': '852e37', 'navy': '21435c',
        'iron': '212a30', 'slate': '374259', 'copper': '48948b',
        'gilt': 'ffc468', 'glass': '355366', 'sky': '658598',
        'amber': 'ffbf6b', 'oak': 'a56439', 'shadow': '212836',
        'umber': '994534', 'sage': 'b8c196', 'honey': 'f0c58d',
        'bark': '594438', 'leaf': '72843b', 'lime': 'a6b941',
        'gold': 'eba332', 'russet': 'c16026', 'petal': 'ef5455',
        'pool': '48898b', 'light': 'ffe7ac',
    }
    finish = {
        'gilt': dict(metallic=.75, roughness=.25),
        'copper': dict(metallic=.42, roughness=.46),
        'iron': dict(metallic=.65, roughness=.42),
        'glass': dict(roughness=.1, coat=.85),
        'sky': dict(roughness=.15, coat=.6),
        'amber': dict(emit=True, emission=1.6),
        'light': dict(emit=True, emission=1.2),
        'pool': dict(roughness=.08, coat=.85),
    }
    return {key: material(key, tuple(v / 255 for v in bytes.fromhex(rgb)),
                          **finish.get(key, {})) for key, rgb in paints.items()}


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

    def storefront(self, trim, title):
        marquee = title.startswith('BIO') or title == 'HOTELL'
        canvas = title in ('BAGERI', 'KAFÉ', 'BLOMMOR', 'FISK', 'KONDITORI')
        self.box(trim, 0, 3.5, 5.1, 11.9, .78, .24)
        self.box(trim, 0, .92, 5.08, 1.9, 4.4, .2)
        if marquee:
            self.box(trim, 0, 3.44, 5.77, 11.52, .83, 1.82)
            for y in (3.06, 3.83):
                self.box('amber', 0, y, 5.79, 11.62, .08, 1.88)
        if title == 'RÅDHUS':
            for x in (-5.5, -1.3, 1.3, 5.5):
                self.roof('ivory', [(-1.3, .33, .33), (.5, .33, .33),
                                    (.58, .24, .24), (3.6, .24, .24),
                                    (3.8, .4, .4)], 8, x, 5.65)
            self.box('cream', 0, 3.94, 5.4, 12.2, .32, 1.57)
        for x in (-3.3, 3.3):
            self.pane('glass', x, 1.8, 5.08, 3.95, 2.52)
        if self.far:
            return
        if marquee:
            self.title(title, 3.45, 6.71, .67)
            for i in range(-13, 14):
                self.box('light', i*.4, 3, 6.44, .11, .09, .11)
        else:
            self.title(title)
        self.pane('glass', 0, 1.86, 5.2, 1.44, 2.15)
        self.pane('amber', 0, 2.78, 5.22, 1.34, .26)
        self.pane('gilt', 0, .66, 5.22, 1.39, .08)
        self.pane('oak', 0, 1.73, 5.23, .09, 1.92)
        self.box('gilt', -.61, 1.13, 5.27, .05, .53, .1)
        self.box('gilt', 0, 3.16, 5.24, 11.9, .045, .05)
        for x in (-3.3, 3.3):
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
                self.box(trim, x+k, 1.82, 5.1, .105, 2.6, .16)
            self.box(trim, x, 2.52, 5.14, 4.1, .1, .16)
            for k in (-1.5, -.5, .5, 1.5):
                self.pane('amber', x+k, 2.78, 5.095, .82, .32)
            if not canvas:
                continue
            # Canvas and its hanging valance, alternately dyed and plain.
            slope = self.out - .32*UP
            for i in range(9):
                c = trim if i % 2 == 0 or title == 'KAFÉ' else 'ivory'
                a = x + (i-4)*.48
                self.parts[c].append(slab(
                    self.point(a, 2.89, 5.67), (.24, .04, .7),
                    (self.across, slope.cross(self.across).normalized(),
                     slope.normalized())))
                self.box(c, a, 2.58, 6.31, .48, .23, .08)
        for x in (-5.62, 5.62):
            self.box(trim, x, 1.12, 5, .44, 4.2, .41)
            self.box('gilt', x, 2.92, 5, .52, .17, .49)

    def windows(self, floors, trim, name):
        hotel = name == 'hotel'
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
                    seed = (i*13 + row*7 + side*3 + floors) % 17
                    pane = ('amber' if seed == 0 else
                            'sky' if seed < 5 else 'glass')
                    z = depth + .085
                    if self.far:
                        self.pane(pane, x, y, z, 1.39, 1.85)
                        continue
                    self.pane('shadow', x, y, z, 1.62, 2.1)
                    self.pane('ivory', x, y, z+.02, 1.52, 2.02)
                    self.pane(pane, x, y, z+.04, 1.32, 1.82)
                    if seed in (1, 4, 11):
                        self.pane('ivory', x, y+.67, z+.05, 1.32, .48)
                    self.pane('cream', x, y, z+.06, .064, 1.86)
                    self.pane('cream', x, y+.32, z+.08, 1.4, .065)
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
                        and name in ('cream', 'rose', 'hotel', 'saffron')):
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

    def house(self, name, floors, wall, roof, trim, title):
        h = 4 + 3*floors
        self.box('stone', 0, -1.52, 0, 12.08, 3.94, 10.08)
        self.box('granite', 0, 2.15, 0, 12, 3.8, 10)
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
                    self.box('cream', x, h/2+2, z, .52, h-4, .5)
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

    def tree(self, autumn):
        self.roof('bark', [(-.7, .24, .24), (.6, .17, .17),
                           (2.7, .14, .14), (5, .06, .06)], 7)
        self.roof('iron', [(-.38, .48, .48), (.12, .48, .48)], 10)
        colours = ('russet', 'gold') if autumn else ('leaf', 'lime')
        for i in range(7):
            a = 2.4*i
            reach = V((math.cos(a), 0, math.sin(a)))
            top = UP*(4.28+.38*i) + reach*(1.07-.09*i)
            if i < 4:
                self.parts['bark'].append(loft([
                    (UP*(2.2+i*.29), .09, .09), (top, .05, .05)],
                    RIGHT, sides=5))
            self.parts[colours[i >= 4]].append(blob(
                top, (1.25, 1.52, 1.21), 7, 4,
                lambda u, p: p*(1+.14*math.sin(9*u.x+5*u.z))))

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
        self.roof('stone', [(-1, 1.74, 1.74), (.53, 1.74, 1.74)], 16)
        self.roof('granite', [(.49, 1.84, 1.84), (.67, 1.84, 1.84)], 16)
        self.roof('pool', [(.66, 1.63, 1.63), (.68, 1.63, 1.63)], 16)
        self.roof('copper', [(.62, .53, .53), (.9, .31, .31),
                             (1.44, .18, .18), (1.76, .97, .97),
                             (1.9, 1, 1), (1.92, .17, .17),
                             (2.57, .1, .1), (2.78, .55, .55)], 16)
        self.parts['gilt'].append(blob(UP*3.07, (.31,)*3))
        for i in range(8):
            a = math.pi*i/4
            r = V((math.cos(a), 0, math.sin(a)))
            self.parts['pool'].append(loft([
                (UP*1.87+r*.91, .05, .05), (UP*1.74+r*1.14, .04, .04),
                (UP*.61+r*1.32, .025, .025)], UP.cross(r), sides=4))

    def finish(self):
        for name, pieces in self.parts.items():
            part(self.target, name, merge(*pieces), self.paints[name],
                 levels=0, smooth=False)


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
        block.house(*spec)
        block.finish()
for i, name in enumerate(('lamp', 'linden', 'maple', 'bench', 'fountain')):
    item = Block(assembly(name, collection, V((i*6, 0, 12)), mesh=name),
                 paints, False)
    if name in ('linden', 'maple'):
        item.tree(name == 'maple')
    else:
        getattr(item, name)()
    item.finish()
bpy.context.preferences.filepaths.save_version = 0
bpy.ops.wm.save_as_mainfile(filepath=os.path.abspath(OUT), compress=True)
