"""Stand in for the game under --watch --only present --scratch."""
import os
from pathlib import Path
import random
import statistics
import time


work = Path(os.environ['MOPPE_SHADER_SCRATCH'])
source = work / 'src/present.cc'
original = source.read_text()
manifest = work / 'shaders.bin'
rejected = work / 'rejected'


def save(text, *, expect_rejection=False):
    previous = manifest.read_bytes()
    rejected.unlink(missing_ok=True)
    tmp = source.with_suffix('.tmp')
    tmp.write_text(text)
    start = time.monotonic()
    tmp.replace(source)
    while manifest.read_bytes() == previous and not rejected.exists():
        if time.monotonic() - start > 10:
            raise TimeoutError('no receipt for present.cc')
        time.sleep(0.0002)
    elapsed = 1000 * (time.monotonic() - start)
    if rejected.exists() != expect_rejection:
        raise RuntimeError('unexpected shader acceptance or rejection')
    if expect_rejection and manifest.read_bytes() != previous:
        raise RuntimeError('rejected edit changed the active shaders')
    return elapsed


def program():
    revision = int(manifest.read_text().split()[0])
    return (work / f'shaders.bin.0.{revision}').read_bytes()


# Vary the time of the save relative to any polling interval.
delay = random.Random(1337)
initial = last = program()
samples = []
for i in range(41):
    time.sleep(delay.uniform(0, 0.049))
    edit = original.replace('return rgba (mapped, 1.0f);',
                            f'return rgba (mapped * 0.{50+i}f, 1.0f);')
    samples.append(save(edit))
    current = program()
    if current == last:
        raise RuntimeError('colour edit did not change the published shader')
    last = current

# Reject the same incompatible module twice, then request the last good
# shader again. The game needs a receipt even for identical output bytes.
bad = original.replace('float4 grade, sun_glare', 'float4 sun_glare, grade')
for attempt in (1, 2):
    save(bad + f'\n// Attempt {attempt}\n', expect_rejection=True)
save(edit + '\n// Retry\n')
if program() != last:
    raise RuntimeError('retry did not restore the last accepted shader')
save(original)
if program() != initial:
    raise RuntimeError('undo did not restore the original shader')
print(f'{len(samples)} saves to publication: median {statistics.median(samples):.1f} ms, '
      f'p95 {statistics.quantiles(samples, n=100, method="inclusive")[94]:.1f} ms')
