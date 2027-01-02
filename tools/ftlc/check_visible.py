"""Time private present.cc saves to pixels on an isolated Xvfb display."""
import mmap
import os
from pathlib import Path
import random
import statistics
import struct
import subprocess as sp
import sys
import time


work = Path(os.environ['MOPPE_SHADER_SCRATCH'])
source = work / 'src/present.cc'
original = source.read_text()
manifest = work / 'shaders.bin'
target = 'return rgba (mapped, 1.0f);'
if original.count(target) != 1:
    raise RuntimeError('cannot locate final colour in present.cc')

# Read the virtual screen itself, without a GPU readback or any change to
# the game's frame scheduling. Never sample the developer's own desktop.
screen = work / 'Xvfb_screen0'
if len(sys.argv) == 2:
    os.execvp('xvfb-run', ['xvfb-run', '-a', '-s', f'-screen 0 320x180x24 -fbdir {work}',
                          sys.executable, *sys.argv, '--inside-xvfb'])
if len(sys.argv) != 3 or sys.argv[2] != '--inside-xvfb':
    sys.exit('usage: check_visible.py PATH_TO_MOPPE')
with screen.open('rb') as file:
    pixels = mmap.mmap(file.fileno(), 0, access=mmap.ACCESS_READ)
# XWD header, colour table, then little-endian BGRX scanlines.
header = struct.unpack_from('>25I', pixels)
if header[1:8] != (7, 2, 24, 320, 180, 0, 0) or header[11] != 32:
    raise RuntimeError('unexpected Xvfb screen format')
offset = header[0] + 12 * header[19] + 23 * header[12] + 32 * 4


def sample(i):
    # Alternate red and green, varying blue to compile a new shader per save.
    red, green, blue = i % 2, 1 - i % 2, 32 + 8 * i
    colour = f'float3 {{ {red}.0f, {green}.0f, {blue}.0f / 255.0f }}'
    marker = f'if (uv.x < 0.2f && uv.y < 0.25f) mapped = {colour};'
    tmp = source.with_suffix('.tmp')
    tmp.write_text(original.replace(target, marker + '\n  ' + target))
    expected = bytes((blue, green * 255, red * 255))
    previous = manifest.read_bytes()
    if pixels[offset:offset+3] == expected:
        raise RuntimeError('marker already on screen before save')
    start = time.monotonic()
    tmp.replace(source)
    while manifest.read_bytes() == previous:
        if (work / 'rejected').exists() or time.monotonic() - start > 10:
            raise RuntimeError('no shader publication')
        time.sleep(0.0002)
    published = time.monotonic()
    while pixels[offset:offset+3] != expected:
        if game.poll() is not None or time.monotonic() - start > 120:
            raise RuntimeError('edited colour never appeared')
        time.sleep(0.001)
    return (published - start) * 1000, (time.monotonic() - start) * 1000


env = dict(os.environ, SDL_VIDEO_DRIVER='x11', SDL_AUDIO_DRIVER='dummy',
           MOPPE_STUDIO='off', MOPPE_OPENING='none', MOPPE_WALK='indoors',
           MOPPE_HUD='none', MOPPE_WEATHER='clear', MOPPE_CLOCK='14', MOPPE_DAY='0')
game = sp.Popen([sys.argv[1], '--windowed', '--window-size', '320x180',
                 '--graphics-quality', 'low', '--world-size', '2.5',
                 '--terrain-resolution', '128', '--seed', '123'], env=env)
try:
    # Warm the world and both marker transitions before measuring.
    sample(0)
    sample(1)
    delay = random.Random(73)
    samples = []
    for i in range(2, 23):
        time.sleep(delay.uniform(0, 0.9))
        samples.append(sample(i))
        print('save to publication %.1f ms, visible %.1f ms' % samples[-1], flush=True)
    for label, values in zip(('publication', 'visible'), zip(*samples)):
        p95 = statistics.quantiles(values, n=100, method='inclusive')[94]
        print(f'{len(values)} saves to {label}: median {statistics.median(values):.1f} ms, '
              f'p95 {p95:.1f} ms')
finally:
    game.terminate()
    try:
        game.wait(timeout=10)
    except sp.TimeoutExpired:
        game.kill()
        game.wait()
