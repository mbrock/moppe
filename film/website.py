#!/usr/bin/env -S uv run --script
# /// script
# requires-python = ">=3.11"
# dependencies = ["numpy>=2", "scipy>=1.13"]
# ///
"""Cut the website film from Chapel's 1080p camera rolls."""

import argparse
from pathlib import Path
import runpy

import numpy as np

ROOT = Path(__file__).resolve().parents[1]
reel = runpy.run_path(str(ROOT / 'tools/reel'))
score = runpy.run_path(str(ROOT / 'film/adventure-score.py'))

# Roll, in point in seconds, beats at 100 bpm, game sound gain in dB.
# The day score has 26 bars. Leave the three quiet bars for the water.
CUT = [
    # Morning. Keep the whole point, click and mount in one shot.
    ('strand', 0.6, 2, 10),
    ('strand', 13.1, 2, 10),
    ('strand', 26.3, 2, 10),
    ('strand', 29.7, 2, 10),
    ('road', 0.9, 8, 12),
    # Drop the needle on the gate. Match the two angles at takeoff.
    ('road', 6.1, 4, 0),
    ('inland', 24.45, 4, 8),
    ('road', 10.95, 2, 0),
    ('inland', 29.15, 3, 9),
    ('strand', 58.2, 4, 0),
    ('strand', 45, 3, 10),
    ('road', 15.1, 5, -2),
    ('inland', 14, 3, 10),
    ('inland', 38.6, 3, 2),
    ('inland', 42.4, 5, 12),
    ('road', 25.8, 4, 10),
    # Across the water to the sauna.
    ('strand', 53.5, 4, 6),
    ('strand', 48.5, 4, 5),
    ('inland', 6, 4, 10),
    ('inland', 32.6, 4, 12),
    ('lake', 2.9, 4, 11),
    ('lake', 6.9, 3, 11),
    ('lake', 11.6, 7, 12),
    ('lake', 17.9, 6, 7),
    # Headlights to firelight.
    ('road', 19.4, 6, 10),
    ('lake', 24.5, 6, 12),
]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('work', type=Path)
    parser.add_argument('--draft', action='store_true')
    args = parser.parse_args()
    work = args.work.resolve()
    # A roll can recur with a different mix when we cut to a close-up.
    videos, gains, shots = {}, {}, []
    for n, (roll, start, beats, gain) in enumerate(CUT):
        name = f'{roll}-{n}'
        videos[name] = work / f'{roll}.mp4'
        gains[name] = gain
        shots.append((name, reel['frames'](start),
                      reel['frames'](beats * score['BEAT']), 1))
    length = sum(s[2] for s in shots) / reel['FPS']
    mix = score['Mix'](length)
    mix.play('day')
    pcm = work / 'game.pcm'
    reel['cut_sound'](pcm, videos, shots, gains)
    mix.bus += np.fromfile(pcm, '<i2').reshape(-1, 2) / 32768
    args.audio = work / 'mix.wav'
    mix.write(args.audio)
    args.cut = 'moppe'
    args.titles = None
    reel['assemble'](work, videos, 'wide', shots, args, brand=True)
    reel['check_edit'](work / 'moppe-wide.mp4', 'wide', shots)


if __name__ == '__main__':
    main()
