"""Bake the 2.4 metre repeating albedo and slope tiles used on built structures.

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


def noise(nx, ny, x=u, y=v):
    grid = rng.uniform(-1, 1, (ny, nx))
    ix, iy = np.floor(x * nx).astype(int), np.floor(y * ny).astype(int)
    fx, fy = (x * nx) % 1, (y * ny) % 1
    fx, fy = fx*fx*(3 - 2*fx), fy*fy*(3 - 2*fy)
    def row(j):
        return ((1 - fx) * grid[j % ny, ix % nx] +
                fx * grid[j % ny, (ix + 1) % nx])
    return row(iy) * (1 - fy) + row(iy + 1) * fy


def save(name, value, height):
    # Green and blue carry signed slopes. Encode them through sRGB so
    # decoding and ordinary linear-light mip filtering average the slopes.
    def slope(axis):
        delta = np.roll(height, -1, axis) - np.roll(height, 1, axis)
        linear = np.clip(0.5 + delta * SIZE / (2 * 2.4 * 3), 0, 1)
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
