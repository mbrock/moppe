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
CUT = [
    ('road', 31.87, 4, -3),     # headlights in the mist
    ('road', 22.1, 4, -3),      # behind the wheel
    ('road', 3.85, 8, -3),      # follow the bend
    ('arrival', .07, 4, 0),     # leave the Caddy
    ('arrival', 2.7, 5, 0),     # through reception
    ('light', 12.05, 4, -6),    # shafts in the mist beside the yurt
    ('day', 35.4, 4, -6),       # yurt door
    ('day', 24.8, 8, -3),       # steam off the stones
    ('sky', 1.7, 12, -8),       # sunrise across the water
    ('sky', 13.35, 4, -6),      # sun through the garden
    ('sky', 18.3, 11, -8),      # the shadows swing round
    ('day', .25, 12, 0),        # one continuous choice, walk and shower
    ('day', 45.83, 4, 0),       # cold plunge
    ('day', 50.0, 6, 0),        # hanging lounger
    ('sky', 27.45, 10, -8),     # night falls over the pools
]

# Thin the arrangement for the stove, then bring it back with the splash.
BARS = [('BEGA', .25, 0), ('D', 0, None), ('DGBA', 0, 0), ('A', 0, None),
        ('DGBA', 0, None), ('DGA', 0, 0),
        ('BEG', 0, 0), ('AD', .25, 2), ('DGD', 0, None)]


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
  mix.birds(28)
  # Leave the stove to the live sound. Answer the two clicks on strings.
  mix.string(41.77, 83, .23, .064, -.38)
  mix.string(43.57, 88, .38, .07, .26)
  mix.water(48.14)
  mix.crickets(54.5)
  pcm = work / 'game.pcm'
  reel['cut_sound'](pcm, videos, shots, gains)
  mix.bus += np.fromfile(pcm, '<i2').reshape(-1, 2) / 32768
  args.audio = work / 'mix.wav'
  mix.write(args.audio)
  args.cut = 'hola'
  args.titles = None
  # Follow the pointer into the dial, then pull back as the walk starts.
  # One output frame per input keeps the clicks and footsteps in sync.
  dial = ("zoompan=z='1+.4*(1-cos(PI*clip(min(in_time-41.8,44-in_time)"
          "/.42,0,1)))':x='(iw-iw/zoom)*.75':y='(ih-ih/zoom)*.38':"
          "d=1:s=1920x1080:fps=30")
  # Open up the backlit timber without bleaching the sun on the lake.
  reel['assemble'](work, videos, 'wide', shots, args, brand=True,
                   headline='Hola Sauna', caption='A place in Moppe',
                   grade=dial + ',eq=gamma=1.18:gamma_weight=.88:saturation=.95')
  reel['check_edit'](work / 'hola-wide.mp4', 'wide', shots)


if __name__ == '__main__':
  main()
