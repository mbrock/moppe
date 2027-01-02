"""Pack two-column PBR sheets for core/scene.lisp (Pillow, numpy)."""
from pathlib import Path
import numpy as np
from PIL import Image

root = Path(__file__).resolve().parents[2]


def read(path):
    im = Image.open(root / 'models' / path)
    return np.asarray(im.resize((480, 480), Image.Resampling.LANCZOS)) / 255


def tile(name, depth):
    # The mesh paint supplies the average colour and finish. Store their
    # variation above the slopes, height (mm) and cavity visibility.
    if name in ('wet', 'dry'):
        def channel(kind):
            return read(f'k5_sand/{name}_{kind}.png')
        repeat = 188
        rgb = ((channel('albedo') + .055) / 1.055) ** 2.4
        rough = channel('roughness')
        h = (channel('height') - .5) * 3.6
        ao = channel('ao')
    else:
        repeat = 160
        gain, rough, height = read(f'k5_digger/{name}.png').transpose(2, 0, 1)
        rgb = np.dstack((gain, gain, gain))
        h = (height - .5) * .45
        ao = np.ones_like(h)

    def slope(axis):
        delta = np.roll(h, -1, axis) - np.roll(h, 1, axis)
        return 128/255 + .25 * delta * 480 / repeat

    paint = np.dstack((rgb / rgb.mean(axis=(0, 1)) / 1.5,
                       .5 + 1.25 * (rough - rough.mean())))
    field = np.dstack((slope(1), slope(0), .5 + h/depth, ao))
    return np.vstack([np.pad(t, ((16, 16), (16, 16), (0, 0)), mode='wrap')
                      for t in (paint, field)])


for kit, left, right in [('sand', 'wet', 'dry'), ('digger', 'ash', 'enamel')]:
    atlas = np.hstack((tile(left, 6), tile(right, 5/6)))
    Image.fromarray(np.rint(atlas.clip(0, 1)*255).astype('uint8')).save(
        root / f'textures/k5-{kit}.tga')
