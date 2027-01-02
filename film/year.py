#!/usr/bin/env -S uv run --script
# /// script
# requires-python = ">=3.11"
# dependencies = ["numpy>=2", "scipy>=1.13"]
# ///
"""The long way home. One circuit of the lake in 24 bars.

Record year-lake and year-ridge at 1920x1080 with tools/record, naming
the two rolls lake.mp4 and ridge.mp4. Pass their directory to this script.
"""

import argparse
from pathlib import Path
import runpy

import numpy as np

road = runpy.run_path(str(Path(__file__).with_name('road-score.py')))
reel = road['REEL']
BEAT = road['BEAT']


def score(mix):
    # A call across the ice. The reply keeps changing instrument and time.
    call = [(0, 71, 1.25, 1), (1.5, 76, .48, .8), (2, 78, 2, .9),
            (4.5, 75, .5, .64), (5, 71, 2, .85)]
    mix.phrase(call, .078, 'glass')
    mix.wind(0, 9, .007)
    mix.landscape('ebc', [3, 5, 7], [1, 4, 6], [0, 0, 4], 'mist')
    # Let the skis leave the ground without a downbeat.
    mix.bar += 1
    mix.lift(2, 76, .057)
    mix.phrase([(0, 76, 1, 1), (1.5, 81, .5, .74), (2, 83, 2.5, .9),
                (5, 80, 1, .76), (6, 76, 2, .9)], .06)
    mix.shore(10, 10, .43)
    mix.landscape('aegb', [5, 6, 7, 5], [4, 6, 5, 3], [0, 3, 5, 2], 'sun')
    # The open fifth becomes a reel when the road opens out.
    mix.phrase(call, .044, 'reed', -12)
    mix.landscape('ce', [5, 7], [5, 7], [4, 6], 'sun')
    mix.lift(3.5, 83, .072)
    mix.phrase([(0, 76, 1.35, 1), (1.5, 81, .43, .82), (2, 83, 1.4, .9),
                (3.5, 81, .38, .7), (4, 80, 1, 1), (5, 76, .88, .76),
                (6, 71, 1.5, .97), (7.5, 73, .47, .76), (8, 76, 1.42, 1),
                (9.5, 80, .44, .73), (10, 83, 1.91, 1), (12, 78, 1.36, 1),
                (13.5, 75, .42, .78), (14, 71, 2, .85)], .066, 'glass')
    mix.landscape('aecb', [8, 9, 8, 9], [8, 8, 9, 9], [8, 9, 9, 10], 'race')
    mix.phrase([(0, 73, 3, .94), (3, 76, 2, .84), (5, 71, 3, .94)], .053, 'reed')
    mix.landscape('ab', [9, 7], [7, 6], [0, 3], 'sun')
    # On the way back, let the engine and then the stove carry the bass.
    mix.phrase(call, .052, 'felt', -12)
    mix.landscape('cagf', [7, 6, 5, 4], [6, 5, 4, 0], [6, 4, 0, 0], 'fire')
    mix.phrase([(0, 71, 1.3, .85), (1.5, 76, .46, .68), (2, 78, 2, 1),
                (4.5, 75, .5, .68), (5, 71, 2, .78), (8, 76, 5, .93)], .066)
    for i, note in enumerate((40, 47, 52, 56, 59, 66)):
        mix.nylon(mix.now(8) + i * .065, note, 3.5, .046, .14 * (i - 2))
    mix.landscape('abee', [4, 6, 7, 2], [1, 4, 5, 0], [0] * 4, 'mist')


# Roll, in point in seconds, beats at 90 bpm, location sound gain in dB.
CUT = [
    ('ridge', .28, 4, 10),
    ('lake', .3, 4, 10),
    ('ridge', 4.6, 4, 7),
    ('ridge', 10.4, 4, 8),
    ('lake', 61.5, 4, 6),
    ('lake', 35.4, 4, 6),
    ('lake', 24.25, 4, 10),
    ('lake', 29.5, 4, 8),
    ('lake', 7, 2, 10),
    ('lake', 14.33, 2, 10),
    ('ridge', 15.7, 8, 8),
    ('ridge', 24, 4, 6),
    ('ridge', 33.4, 3, 4),
    ('ridge', 39.6, 2, 4),
    ('lake', 46.5, 5, 7),
    ('ridge', 44.5, 8, 4),
    ('lake', 19, 4, 10),
    ('ridge', 52.4, 6, 9),
    ('ridge', 62.5, 4, 10),
    ('lake', 54.4, 4, 8),
    ('lake', 58, 4, 6),
    ('lake', 78.3, 8, 9),
]


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('work', type=Path)
    parser.add_argument('--draft', action='store_true')
    args = parser.parse_args()
    work = args.work.resolve()
    videos, gains, shots = {}, {}, []
    for i, (roll, start, beats, gain) in enumerate(CUT):
        name = f'{roll}-{i}'
        videos[name] = work / f'{roll}.mp4'
        gains[name] = gain
        shots.append((name, reel['frames'](start), reel['frames'](beats * BEAT), 1))
    length = sum(s[2] for s in shots) / reel['FPS']
    mix = road['Score'](length, False)
    score(mix)
    assert mix.now() == length
    pcm = work / 'year.pcm'
    reel['cut_sound'](pcm, videos, shots, gains)
    mix.bus += np.fromfile(pcm, '<i2').reshape(-1, 2) / 32768
    args.audio = work / 'year.wav'
    mix.finish(args.audio, BEAT)
    args.cut = 'year'
    args.titles = None
    reel['assemble'](work, videos, 'wide', shots, args, brand=True,
                     caption='The long way home')
    reel['check_edit'](work / 'year-wide.mp4', 'wide', shots)
