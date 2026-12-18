"""Tints multiply these wear maps. Everything here is synthetic.

Boards run in the u direction. Each tile has a replicated gutter so that
minification cannot immediately bleed colour between unrelated finishes.
"""
import numpy as np
from scipy import ndimage as ndi

NAMES = ('plain', 'pine', 'greywood', 'paint',
         'iron', 'rust', 'stone', 'brick',
         'canvas', 'mesh', 'rubber', 'zinc',
         'bark', 'earth', 'leaf', 'grain')
TILE = 512
PAD = 16


def swatch(name, coords):
    tile = NAMES.index(name)
    xy = np.array([tile % 4, tile // 4])
    uv = (xy*TILE + PAD + .5 + coords*(TILE-2*PAD-1))/(4*TILE)
    return uv


def atlas():
    size = TILE-2*PAD
    y, x = np.mgrid[:size, :size]/size
    rng = np.random.default_rng(411)
    rgb = np.zeros((4*TILE, 4*TILE, 3), 'u1')

    def field(w, h=None):
        h = h or w
        return ndi.map_coordinates(rng.normal(size=(h, w)),
                                   [y*h, x*w], mode='grid-wrap')

    def put(name, value, tint=0):
        i = NAMES.index(name)
        col, row = i % 4*TILE, i//4*TILE
        v = np.broadcast_to(value, x.shape)
        tile = np.clip(v[..., None]+tint, 0, 255).astype('u1')
        rgb[row:row+TILE, col:col+TILE] = np.pad(
            tile, ((PAD, PAD), (PAD, PAD), (0, 0)), mode='edge')

    def color(mask, values):
        return mask[..., None]*np.array(values)

    grain = rng.normal(size=x.shape)
    bloom = field(6)+.5*field(22)+.35*field(73)
    scratches = field(9, 335)
    warp = .014*field(3, 5)+.004*field(6, 19)
    knot = np.zeros_like(y)
    for u, v, r in ((.22, .58, .08), (.8, .26, .12), (.59, .87, .05)):
        r2 = ((x-u)*2.1)**2+(y-v)**2
        warp -= (y-v)*np.exp(-.6*r2/r**2)
        knot -= np.exp(-14*r2/r**2)
    bands = (.5+.5*np.cos((y+warp)*78*np.pi))**5
    lines = field(5, 87)
    timber = (11*lines+12*scratches+6*grain-31*bands+79*knot
              - 36*(scratches < -1.85))
    put('plain', 255)
    put('pine', 231+.81*timber, color(bands, [4, -2, -15]))
    put('greywood', 205+1.24*timber+14*bloom,
        color(bloom, [-3, -.2, 4]))
    peel = (lines*.6+scratches*.55+bloom*.6 > 1.65)
    put('paint', 231+timber*.42-66*peel, color(peel, [1, -6, -10]))
    metal = 9*grain+12*bloom+6*scratches
    decay = np.clip(.53*bloom+.18*grain+.21*field(111), 0, 1)
    put('iron', 212+metal, color(decay, [20, 0, -18]))
    put('rust', 175+metal+16*field(59)+36*field(14),
        color(decay, [46, -3, -23]))
    grit = field(173)
    pore = np.clip(grit+grain*.42-1.1, 0, 1)
    stone = 12*grain+18*bloom+10*field(91)-61*pore
    put('stone', 215+stone, color(bloom, [-3, 0, 1]))
    put('brick', 212+stone-12*field(37), color(decay, [9, 0, -15]))
    weave = np.cos(250*np.pi*x)+np.cos(270*np.pi*y)
    put('canvas', 225+14*weave+8*grain+6*bloom)
    grid = ((np.cos(174*np.pi*x) > .58) | (np.cos(90*np.pi*y) > .58))
    creases = 9*field(4, 28)+6*field(34, 3)
    put('mesh', 203+46*grid+creases+5*grain)
    put('rubber', 224+.45*metal)
    put('zinc', 216+6*grain+14*bloom+9*field(39, 78))
    put('bark', 180+18*grain+34*lines+18*scratches+21*field(33, 176))
    put('earth', 191+17*grain+24*field(50)+18*bloom-50*pore)
    veins = np.cos((x-abs(y-.5)*.24)*54*np.pi)
    put('leaf', 217+10*veins+32*(abs(y-.5) < .032)+9*bloom)
    put('grain', 224+14*grain+8*field(35))
    return rgb
