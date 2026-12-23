#!/usr/bin/env -S uv run --script
# /// script
# requires-python = ">=3.11"
# dependencies = ["numpy>=2", "scipy>=1.13"]
# ///
"""The Common, a minute at Hola II. Run with the directory of Chapel rolls."""

import argparse
from pathlib import Path
import runpy

import numpy as np

from road_audio import Studio

ROOT = Path(__file__).resolve().parents[1]
reel = runpy.run_path(str(ROOT / 'tools/reel'))
BEAT = .75

# Bass, then the four open strings. The A keeps sounding under the road.
CHORDS = {
    'b': (35, 50, 57, 61, 66),
    'g': (31, 50, 57, 59, 66),
    'd': (38, 54, 57, 62, 64),
    'a': (33, 52, 57, 59, 62),
    'e': (40, 52, 55, 59, 66),
    'f': (30, 50, 54, 57, 64),
}


def score(mix):
  # Four phrases. Leave a whole bar to the sound of water on stone.
  for bar, chord in enumerate('bgda' 'e-' 'dgfa' 'beag' 'dfeg' 'dd'):
    if chord == '-':
      continue
    at = bar * 4 * BEAT
    root, *notes = CHORDS[chord]
    swell = bar in (6, 7, 8, 14, 15, 16, 17)
    level = 1 if swell else .52 if bar < 19 else .22
    for i, pan in enumerate((-.58, .41, .72, -.76)):
      mix.pad(at + i * .044, notes[i], 3, .018 * level, pan, swell)
    if bar < 19:
      mix.bass(at + .035, root, 2.76, .047 * level)
    if bar in (0, 1, 2, 3, 7, 8, 9, 12, 13, 14, 15, 16):
      for n, part in enumerate((0, 2, 1, 3, 2)):
        t = at + (0, .74, 1.5, 2.5, 3.52)[n] * BEAT
        mix.nylon(t, notes[part], 1.45, .032 - .003 * n, (-1)**n * .39)
      mix.kick(at, .043)
      mix.brush(at + 1.49, .004, -.33)
  # The same rising third at the windscreen, the sunrise and the pullback.
  for beat, notes in [(1, [66, 69, 73, 71]), (9, [66, 69, 64, 62]),
                      (24, [74, 78, 81, 78]), (32, [76, 78, 73, 71]),
                      (48, [64, 67, 71, 69]), (56, [74, 78, 81, 83]),
                      (64, [83, 81, 78, 76]), (72, [74])]:
    for offset, note in zip((0, 1.5, 3, 4.5), notes):
      t = (beat + offset) * BEAT
      mix.key(t, note, 2.3, .043, -.09)
      if beat in (24, 56, 64):
        mix.reed(t + .08, note - 12, 1.09, .021, .19)
  mix.wind(8, 6, .004)
  mix.shore(17.3, 13, .63)
  mix.birds(20.6, -.46, .93)
  mix.birds(24.7, .53, 1.06)
  mix.shore(42, 18, .52)
  mix.crickets(54, 6)


# Roll, in point, duration (seconds), production sound level in dB.
CUT = [
    ('road', 22.1, 2.5, 2),
    ('road', 31.87, 2.5, 2),
    ('road', 3.85, 4, 0),
    ('cove', 44.3, 4.5, -1),
    ('day', 24.8, 4.5, -2),
    ('cove', 33.9, 6, -6),
    ('cove', .6, 3, -6),
    ('cove', 6, 3, -6),
    ('cove', 50.3, 6.5, 0),
    ('cove', 58.23, 2.8, 0),
    ('cove', 62.6, 3.2, -1),
    ('cove', 10.16, 3.5, -6),
    ('cove', 16, 3, -6),
    ('cove', 21, 4.5, -6),
    ('cove', 66.25, 6.5, -6),
]


def main():
  parser = argparse.ArgumentParser(description=__doc__)
  parser.add_argument('work', type=Path)
  parser.add_argument('--draft', action='store_true')
  args = parser.parse_args()
  work = args.work.resolve()
  videos, gains, shots = {}, {}, []
  for i, (roll, start, length, gain) in enumerate(CUT):
    name = f'{roll}-{i}'
    videos[name] = work / f'{roll}.mp4'
    gains[name] = gain
    shots.append((name, reel['frames'](start), reel['frames'](length), 1))
  mix = Studio(sum(s[2] for s in shots) / reel['FPS'], 123)
  score(mix)
  mix.tick(31.02)
  mix.tick(32.82, answer=True)
  mix.water(37.25, .75)
  pcm = work / 'cove.pcm'
  reel['cut_sound'](pcm, videos, shots, gains)
  mix.bus += np.fromfile(pcm, '<i2').reshape(-1, 2) / 32768
  args.audio = work / 'cove.wav'
  mix.finish(args.audio, BEAT)
  args.cut = 'common'
  args.titles = None
  # Stay close after the click and follow the bather to the left.
  follow = 'cos(PI*clip((in_time-32.68)/1.55,0,1))'
  dial = ("zoompan=z='1+.44*(1-cos(PI*clip((in_time-30.92)/.5,0,1)))"
          "*lt(in_time,36.5)':"
          f"x='(iw-iw/zoom)*(.41+.35*{follow})':"
          f"y='(ih-ih/zoom)*(.47-.09*{follow})':"
          "d=1:s=1920x1080:fps=30")
  grade = dial + ',eq=gamma=1.14:gamma_weight=.85:saturation=.95,fade=in:d=0.52'
  reel['assemble'](work, videos, 'wide', shots, args, brand=True,
                   headline='Hola Sauna', caption='A place in Moppe', grade=grade)
  reel['check_edit'](work / 'common-wide.mp4', 'wide', shots)


if __name__ == '__main__':
  main()
