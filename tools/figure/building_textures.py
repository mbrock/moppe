"""Bake repeating albedo and slope tiles for built structures.

Run with uv run --with numpy --with pillow tools/figure/building_textures.py.
The red channel tints the material paint. Green and blue hold slopes.
Linear-light mipmaps filter fine laps, seams and grain.
"""
from pathlib import Path

import numpy as np
from PIL import Image

OUT = Path(__file__).resolve().parents[2] / "textures"
SIZE = 256
v, u = (np.indices((SIZE, SIZE)) + 0.5) / SIZE
rng = np.random.default_rng(8145)


def noise(nx, ny, x=None, y=None):
    x = u if x is None else x
    y = v if y is None else y
    grid = rng.uniform(-1, 1, (ny, nx))
    ix, iy = np.floor(x * nx).astype(int), np.floor(y * ny).astype(int)
    fx, fy = (x * nx) % 1, (y * ny) % 1
    fx, fy = fx*fx*(3 - 2*fx), fy*fy*(3 - 2*fy)
    def row(j):
        return ((1 - fx) * grid[j % ny, ix % nx] +
                fx * grid[j % ny, (ix + 1) % nx])
    return row(iy) * (1 - fy) + row(iy + 1) * fy


def save(name, value, height, period=2.4):
    # Green and blue carry signed slopes. Encode them through sRGB so
    # decoding and ordinary linear-light mip filtering average the slopes.
    def slope(axis):
        delta = np.roll(height, -1, axis) - np.roll(height, 1, axis)
        linear = np.clip(0.5 + delta * SIZE / (2 * period * 3), 0, 1)
        return 255 * np.where(linear < 0.0031308, 12.92 * linear,
                              1.055 * linear**(1 / 2.4) - 0.055)
    rgb = np.stack((value, slope(1), slope(0)), axis=-1)
    image = Image.fromarray(np.uint8(np.clip(np.rint(rgb), 0, 255)))
    image.save(OUT / (name + ".tga"))


# Saw marks and fibres wander along the board. The edge of the lap stays
# straight, and the pigment varies separately on each board.
warp = u + 0.006 * noise(5, 3) + 0.003 * noise(13, 5)
grain = 8 * noise(89, 5, warp) + 5 * noise(123, 13, warp)
boards = rng.uniform(-9, 9, 8)[(u * 8).astype(int)]
edge = (u * 8) % 1
save("sawn-boards", 230 + boards + grain + 5 * noise(32, 3) -
     36 * np.exp(-edge * 16) + 9 * np.exp(-(1-edge) * 12),
     0.011 * edge - 0.005 * np.exp(-edge*18) + grain*0.00009)

for name, across, courses in (("roof-slate", 7, 8), ("roof-shingle", 12, 9)):
    # Break bond with a periodic row offset; stagger the irregular butt edges.
    row = (v * courses).astype(int)
    offsets = rng.uniform(-0.15, 0.15, courses) + (np.arange(courses) % 2)*0.5
    x = u * across + offsets[row]
    col = np.floor(x).astype(int) % across
    tile = rng.uniform(-13, 13, (courses, across))[row, col]
    edge = (v * courses) % 1
    joint = x % 1
    surface = grain if name == "roof-shingle" else 8*noise(35, 40)
    save(name, 225 + tile + surface + 5*noise(8, 11) -
         52*np.exp(-edge*11) - 25*np.exp(-joint*20) +
         10*np.exp(-(1-edge)*16),
         0.016*(1-edge) - 0.005*np.exp(-joint*20) + surface*0.00012)

# The folded edge of each pan is narrow and less weathered. Keep the
# deposit beside it broad enough to read when the seam itself disappears.
seam = (u*4) % 1
save("folded-sheet", 235 + 5*noise(8, 4) + 3*noise(38, 6) -
     42*np.exp(-seam*28) + 17*np.exp(-(1-seam)*55),
     0.030 * np.exp(-(np.minimum(seam, 1-seam)/0.042)**2))
save("aggregate", 232 + 9*noise(7, 8) + 9*noise(28, 27) +
     13*noise(114, 118) + rng.uniform(-7, 7, u.shape),
     0.003*noise(75, 96) + 0.002*noise(29, 24))

# A single exposed timber, without the board joints of the siding tile.
# Bend parallel growth rings around knots in the radial/tangential section.
bend = .012*noise(4, 3) + .004*noise(11, 5)
knots = np.zeros_like(u)
for x, y, width, length in ((.23,.27,.11,.14), (.74,.69,.15,.19)):
    dx = (u-x+.5) % 1-.5
    dy = (v-y+.5) % 1-.5
    rr = (dx/width)**2 + (dy/length)**2
    bend += .094*np.exp(-rr)*np.tanh(dx/.025)
    knots += np.exp(-rr*12)
rings = np.cos(2*np.pi*(37*(u+bend) + .31*noise(7, 3)))
latewood = np.maximum(0, rings)**3
fibre = noise(117, 11, u+bend, v)
checks = np.maximum(0, fibre-.63)*noise(9, 8)
save("weathered-timber", 232 - 29*latewood - 54*knots + 9*fibre -
     44*checks + 11*noise(6, 3), .0018*latewood + .0013*fibre - .005*checks)

# Glacial fieldstone. Pale feldspar grains follow the folded mineral bands,
# with smaller dark mica inclusions between them. The veins have little relief.
warp = .085*noise(4, 5) + .022*noise(13, 9)
vein = (.5 + .5*np.cos(2*np.pi*(3*u + 2*v + warp*5)))**9
crystal = noise(76, 80) + .45*noise(129, 123)
mica = np.clip((-crystal-.25)*2, 0, 1)
save("fieldstone", 202 + 20*noise(8, 11) + 24*vein + 27*crystal - 47*mica,
     .006*noise(24, 27) + .003*crystal - .003*mica + .002*vein)

# Bitumen with pale fractured chips. A raked surface catches grazing light
# while the broad binder patches survive filtering at the far threshold.
chips = noise(106, 113)
binder = np.clip(.85 - 1.4*chips, 0, 1)
save("airstrip", 218 + 13*noise(9, 8) + 23*chips - 23*binder + 7*noise(60, 7),
     .0038*chips - .003*binder + .0013*noise(60, 7))

# Cast panels with a cut expansion joint and a slightly spalled arris.
# The sealant sits below the trowelled face.
edge = np.minimum.reduce((u, 1-u, v, 1-v))
joint = np.exp(-(edge/.0055)**2)
spall = np.exp(-(edge/.014)**2) * np.maximum(0, noise(98, 97))
save("apron-concrete", 227 + 9*noise(7, 9) + 10*noise(88, 85) -
     75*joint - 48*spall, .002*noise(88, 85) - .010*joint - .006*spall)

# A planed spruce board. Viewed obliquely in grazing lamplight the
# broad grain should still describe the tree after the small fibres
# have dropped out of the mip chain. Local knots are closed eyes, with
# a tail in the grain above and a resin streak below.
rng = np.random.default_rng(92173)
bow = .017*noise(4, 3) + .008*noise(11, 5) + .0013*noise(32, 19)
core = np.zeros_like(u)
whorl = np.zeros_like(u)
resin = np.zeros_like(u)
for x, y, width, length in ((.09, .3, .058, .047), (.53, .42, .067, .055),
                            (.31, .75, .035, .039), (.84, .92, .048, .04),
                            (.68, .01, .029, .042)):
    dx = (u - x + .5) % 1 - .5
    dy = (v - y + .5) % 1 - .5
    r = np.hypot((dx - .18*dy)/width, dy/length)
    bow -= np.tanh((dx - .18*dy)/.022)*width*np.exp(-r*r*.30)
    core += np.exp(-r*r*5)
    whorl += np.exp(-r*r*.8)*(.5 + .5*np.cos(23*r))**3
    resin += np.exp(-((dx-.18*dy)*135)**2 - (dy/.127)**2)
w = u + bow
bands = np.cos(2*np.pi*(21*w + .23*noise(7, 3, w, v)))
growth = np.maximum(0, bands)**4
strand = noise(108, 8, w, v)
shake = np.maximum(0, strand-.49)*np.maximum(0, noise(6, 8))
patina = noise(16, 5, w, v)*12 + noise(4, 3)*10
height = .002*strand - .0028*growth - .0032*whorl - .018*shake
save("sauna-spruce", 222 + patina + 17*strand - 48*growth -
     94*core - 56*whorl + 26*resin - 140*shake, height)

# End grain is never wrapped around the four long faces. A fresh cut
# across a post shows annular rings, saw marks and radial drying checks.
x = u - .50 + .016*noise(4, 5)
y = v - .49 + .019*noise(5, 6)
radius = np.hypot(x, y)
late = np.maximum(0, np.cos(2*np.pi*(30*radius + .08*noise(22, 23))))**3
angle = np.arctan2(y, x)
fracture = np.zeros_like(u)
for a in (-2.3, -.75, .8, 1.84):
    gap = np.abs(np.sin((angle-a)*.5))*radius
    fracture += np.exp(-(gap/.0031)**2)*np.clip((.46-radius)*9, 0, 1)
marks = noise(2, 99) + noise(113, 109)
save("sauna-end", 222 - 51*late - 134*fracture + 12*marks -
     32*np.exp(-radius*7), .001*marks - .002*late - .008*fracture)

# Cast in place against shutter boards. A pair of dark tie holes marks
# each lift. Rain runs down from the joints and picks out the wood grain.
rng = np.random.default_rng(591)
lift = (2*v) % 1
joint = np.exp(-(np.minimum(lift, 1-lift)/.014)**2)
seam = np.exp(-(np.minimum(u, 1-u)/.006)**2)
tie = np.hypot((u*2) % 1 - .5, lift - .45)
hole = np.exp(-(tie/.024)**4)
lip = np.exp(-((tie-.035)/.012)**2)
board = rng.uniform(-5, 5, 16)[(v*16).astype(int)] + 5*noise(7, 113)
grain = noise(112, 106) + .4*noise(32, 30)
weeps = np.maximum(0, .7*noise(74, 3) + .6*noise(21, 4))
wash = weeps*(24 + 74*np.exp(-lift*5)) + 11*noise(5, 6)
save("shuttering", 223 + board + 17*grain - wash - 103*hole + 12*lip -
     44*joint - 54*seam, .002*grain + .00019*board - .01*hole +
     .002*lip - .004*joint - .006*seam)

# Six metres of blasted rock. Two sets of discontinuous joints break
# across the folded bands. The lip on one side catches the grazing light.
SIZE = 512
v, u = (np.indices((SIZE, SIZE)) + .5)/SIZE
rng = np.random.default_rng(671)
drift = .021*noise(4, 4) + .006*noise(12, 14) + .002*noise(64, 77)
band = v + drift + .024*noise(3, 5)
fold = noise(5, 46, u, band) + .5*noise(18, 88, u, band)
quartz = np.maximum(0, fold-.53)
grain = noise(170, 192) + .5*noise(257, 241)
fault = np.zeros_like(u)
height = np.zeros_like(u)
for x, y in ((-1, 3), (4, 1), (2, 7)):
    across = (x*u + y*v + drift*3 + .2*noise(4, 4) + .5) % 1 - .5
    strength = np.clip(.41 + 1.12*noise(6, 6) + .26*noise(32, 29), 0, 1)
    crack = np.exp(-(across/.027)**2)*strength
    chip = np.exp(-((across+.062)/.035)**2)*strength
    fault += 64*crack - 15*chip
    height += .015*chip - .018*crack
plates = noise(10, 14) + .44*noise(24, 21) + .24*noise(52, 48)
save("blasted-rock", 182 + 29*plates + 21*fold + 45*quartz - fault +
     29*grain, .053*plates + height + .012*fold + .006*grain, period=6)
