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
# The trailer roll is the golden reel (0-26 s), the afterglow (26-38 s)
# and the walk from reception (38-60 s).
CUT = [
    ('trailer', 0.4, 12, -8),    # the lake under the snowfield
    ('trailer', 14.1, 8, -8),    # down onto the courtyard
    ('trailer', 40.8, 10, 0),    # past the HOLA sign and the lanterns
    ('trailer', 20.2, 8, -6),    # the plunge pools from the shore
    ('trailer', 47.4, 8, 0),     # along the plunges to Sauna 01
    ('trailer', 54.5, 9, 0),     # steam off the stones
    ('trailer', 26.2, 9, -8),    # afterglow
    ('trailer', 32.2, 8, -8),    # the snowfield at dusk, then the title
]

# Plucked strings over the bowed bed, without drums: four bars to
# open, the tune once the spa appears, and a long low close.
BARS = [('DGBA', 0, None), ('DGBA', 0, 0), ('BEGA', .1, 2), ('DGBA', 0, 0),
        ('GD', 0, None)]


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
  pcm = work / 'game.pcm'
  reel['cut_sound'](pcm, videos, shots, gains)
  mix.bus += np.fromfile(pcm, '<i2').reshape(-1, 2) / 32768
  args.audio = work / 'mix.wav'
  mix.write(args.audio)
  args.cut = 'hola'
  args.titles = None
  reel['assemble'](work, videos, 'wide', shots, args, brand=True,
                   caption='Hola Sauna')
  reel['check_edit'](work / 'hola-wide.mp4', 'wide', shots)


if __name__ == '__main__':
  main()
