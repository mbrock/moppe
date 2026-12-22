#!/usr/bin/env -S uv run --script
# /// script
# requires-python = ">=3.11"
# dependencies = ["numpy>=2", "scipy>=1.13"]
# ///
"""Cut the Hola Sauna trailer from Chapel's 1080p camera rolls."""

import argparse
from pathlib import Path
import runpy

import numpy as np
from scipy import signal

ROOT = Path(__file__).resolve().parents[1]
reel = runpy.run_path(str(ROOT / 'tools/reel'))
score = runpy.run_path(str(ROOT / 'film/adventure-score.py'))

# Roll, in point in seconds, beats at 100 bpm, game sound gain in dB.
# The close roll changes from garden cameras to six-second activities at 40s.
CUT = [
    ('trailer', 1.0, 7, -8),     # the lake under the snowfield
    ('trailer', 40.7, 5, 0),     # through reception
    ('close', 5.6, 6, -6),       # garden lights
    ('close', 58.2, 4, 0),       # light the lantern
    ('close', 31.5, 4, -6),      # look over the plunges
    ('close', 15.4, 4, -6),      # yurt door
    ('trailer', 54.8, 8, 0),     # steam off the stones
    ('close', 40.83, 4, 0),      # straight into the cold plunge
    ('close', 25.7, 4, -6),      # hammocks by the lake
    ('close', 77.5, 4, 0),       # a rest in the shade
    ('close', 35.6, 6, -6),      # rise above the pools
    ('trailer', 32.3, 8, -8),    # the snowfield at dusk
]

# Thin the arrangement for the stove, then bring it back with the splash.
BARS = [('DGB', 0, None), ('ADGB', 0, 0), ('AD', 0, None),
        ('BEGA', .25, 2), ('DGD', 0, None)]


def music(mix):
  index = 0
  last = sum(len(chords) for chords, _, _ in BARS) - 1
  for chords, energy, motif in BARS:
    for bar, chord in enumerate(chords):
      melody = (score['TUNE'][(motif + bar) % 4]
                if motif is not None else [])
      if index == last:
        melody = [(0, 74, 4)]
      mix.bar(index, chord, energy, melody)
      index += 1
  # The score's own echo and small wooden room, as in Mix.play.
  t = score['timebase'](1.6)
  for ch in range(2):
    dry = mix.bus[:, ch].copy()
    delay = round((.444 + ch * .012) * score['RATE'])
    mix.bus[delay:, ch] += .102 * dry[:-delay]
    impulse = (mix.air(t, 160, 5300) * np.exp(-4.4 * t) *
               score['gate'](t, .04))
    impulse *= .26 / np.linalg.norm(impulse)
    mix.bus[:, ch] += signal.oaconvolve(dry, impulse)[:len(dry)]


def main():
  parser = argparse.ArgumentParser(description=__doc__)
  parser.add_argument('work', type=Path)
  parser.add_argument('--draft', action='store_true')
  args = parser.parse_args()
  work = args.work.resolve()
  videos, gains, shots = {}, {}, []
  for n, (roll, start, beats, gain) in enumerate(CUT):
    name = f'{roll}-{n}'
    videos[name] = work / f'{roll}.mp4'
    gains[name] = gain
    shots.append((name, reel['frames'](start),
                  reel['frames'](beats * score['BEAT']), 1))
  length = sum(s[2] for s in shots) / reel['FPS']
  mix = score['Mix'](length)
  music(mix)
  mix.birds(1.3)
  mix.camp(11.1, 2.1)
  mix.camp(18, 4.8)
  t = score['timebase'](2.6)
  hiss = mix.air(t, 1700, 9100) * score['gate'](t, .11) * np.exp(-1.6 * t)
  mix.put(19.6, hiss, .046, -.38)
  mix.water(22.94)
  mix.crickets(32.7)
  pcm = work / 'game.pcm'
  reel['cut_sound'](pcm, videos, shots, gains)
  mix.bus += np.fromfile(pcm, '<i2').reshape(-1, 2) / 32768
  args.audio = work / 'mix.wav'
  mix.write(args.audio)
  args.cut = 'hola'
  args.titles = None
  # Open up the backlit timber without bleaching the sun on the lake.
  reel['assemble'](work, videos, 'wide', shots, args, brand=True,
                   headline='Hola Sauna', caption='A place in Moppe',
                   grade='eq=gamma=1.22:gamma_weight=0.88:saturation=0.95')
  reel['check_edit'](work / 'hola-wide.mp4', 'wide', shots)


if __name__ == '__main__':
  main()
