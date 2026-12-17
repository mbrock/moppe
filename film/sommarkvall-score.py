#!/usr/bin/env -S uv run --script
# /// script
# requires-python = ">=3.11"
# dependencies = ["numpy>=2", "scipy>=1.13"]
# ///
"""Sommarkväll. Original music for one uninterrupted visit to the sauna."""

import argparse
import os
from pathlib import Path
import subprocess

import numpy as np
from scipy import signal

from road_audio import RATE, Studio, clock, curve, gate, hz, loudness, sine


BEAT = 2 / 3
BAR = 4 * BEAT
LENGTH = 54 * BAR

# The descending bass under the first five notes comes back on the porch.
# Keep the common strings ringing when the bass changes.
HARMONY = {
  'D': (38, 50, 57, 64, 66),       # Dadd9
  'C': (37, 52, 57, 59, 64),       # Aadd9/C#
  'B': (35, 50, 57, 61, 66),       # Bm9
  'G': (31, 50, 55, 59, 64),       # G6
  'F': (30, 50, 54, 57, 64),       # D/F#
  'E': (40, 52, 55, 59, 66),       # Emadd9
  'A': (33, 52, 57, 59, 62),       # A9sus
  'X': (33, 52, 57, 61, 64),       # A
  'W': (35, 54, 57, 62, 64),       # Bm11
  'L': (31, 50, 57, 59, 66),       # Gmaj9
}
# Strings, bass, picking and drum dynamics, one row per phrase.
PHRASES = [
  ('DCBGLA', '346665', '046654', '486663', '036640'),  # meadow
  ('GFBGEA', '443345', '432334', '533424', '020000'),  # split wood
  ('WEGLBA', '543445', '422334', '220034', '000011'),  # match
  ('BCLFEA', '454432', '344322', '343220', '110000'),  # bench
  ('EGDW',   '0244',   '0033',   '0003',   '0000'),    # steam
  ('GDBCLA', '455544', '344443', '445563', '022210'),  # ladder
  ('DLWGEA', '433334', '211122', '120012', '000000'),  # quilt
  ('BCLFEA', '344566', '234555', '236656', '002344'),  # back down
  ('DCBGLX', '666778', '555566', '657654', '544320'),  # out to the light
  ('DD',     '50',     '40',     '00',     '00'),       # lake
]


class Evening(Studio):
  def string(self, at, note, hold, gain, pan):
    """Two wire courses, slightly apart. Strike a node of the fifth partial."""
    t = clock(hold + .55, precise=True)
    f = hz(note)
    p = f * (t - .00015 * np.exp(-50 * t))
    detune = self.rng.uniform(.25, .65)
    a = self.rng.uniform(.17, .23)
    tone = np.zeros_like(p)
    for k in range(1, 11):
      phase = p * k * (1 + k * k * .000032)
      pair = sine(phase) + .64 * sine(phase + k * detune * t + .025)
      decay = .83 + .49 * k + .028 * k * k
      tone += pair * np.exp(-decay * t) * np.sin(k * a * np.pi) / k
    touch = self.noise(t, 860, 6700) * np.exp(-191 * t)
    self.put(at, (tone + .17 * touch) * gate(t, .003, .42),
             gain, pan, .67, .28)

  def accompany(self):
    bar = 0
    for changes, strings, bass, plucks, drums in PHRASES:
      for chord, s, b, p, d in zip(changes, strings, bass, plucks, drums,
                                   strict=True):
        at = BAR * bar
        root, *notes = HARMONY[chord]
        if int(s):
          for j, pan in enumerate((-.54, .38, .68, -.76)):
            self.pad(at + self.rng.uniform(-.11, .13), notes[j], BAR,
                     int(s) * (.0037 if j < 3 else .0025), pan,
                     open_up=45 <= bar <= 50)
        if int(b):
          self.bass(at + .04, root, BAR * .92, .012 * int(b))
        if int(p):
          order = (0, 1, 3, 2, 1) if bar % 2 else (0, 2, 1, 3, 2)
          for j, (beat, part) in enumerate(zip((0, .76, 1.5, 2.45, 3.52),
                                                order)):
            if int(p) < 4 and j not in (0, 3):
              continue
            t = at + beat * BEAT + self.rng.uniform(.008, .035)
            if j in (0, 2):
              self.nylon(t, notes[part], 1.52, .006 * int(p), -.37)
            else:
              self.string(t, notes[part], 1.23, .005 * int(p), .42)
        if int(d):
          self.kick(at, .013 * int(d))
          self.kick(at + 2.49 * BEAT, .007 * int(d))
          for beat in (.5, 1.51, 2.51, 3.53):
            self.brush(at + beat * BEAT, .0011 * int(d), -.28)
          for beat in (1.03, 3.03):
            self.rim(at + beat * BEAT, .0028 * int(d))
        bar += 1
    assert BAR * bar == LENGTH

  def song(self):
    # A short call out over the field. The small rising answer comes
    # back more slowly on the bench, then once on a reed above the water.
    def phrase(bar, line, gain=.057, reed=False):
      for beat, note, length, touch in line:
        at = (4 * bar + beat) * BEAT
        if reed:
          self.reed(at, note, length * BEAT, gain * touch, .15)
        else:
          self.key(at, note, length * BEAT, gain * touch, -.08)
    field = [(.40, 66, 2.5, .82), (1.54, 69, 3, 1), (3.45, 76, 2.3, .72),
             (5.02, 73, 1.8, .79), (6.49, 71, 3.5, .93)]
    phrase(0, field)
    phrase(2, [(2, 69, 2, .75), (3.5, 66, 2, .6), (4.01, 67, 3, .93),
               (7, 62, 2, .56), (8.5, 66, 2, .85), (11.52, 64, 3.6, .84)])
    phrase(6, [(0, 59, 3, .85), (1.48, 62, 2, .64), (3.54, 69, 2, .8),
               (6, 66, 3, .63), (9.5, 61, 3, .8), (12, 59, 4, .58)], .043)
    phrase(10, [(2, 64, 2, .73), (3.5, 66, 2.5, .64),
                (5, 62, 3, .88), (7.5, 57, 4, .7)], .052)
    phrase(12, [(1.5, 59, 4, .72), (6, 54, 3, .8), (9, 55, 4, .64)], .047)
    phrase(16, field, .041)
    phrase(18, [(2, 66, 4, .74), (5, 69, 4, .78), (8.5, 71, 4, .72),
                (13.5, 69, 4, .55), (16, 64, 3, .66)], .046)
    # No melody over the dip, throw and first hiss.
    phrase(26, [(1, 57, 4, .64), (3.5, 62, 2, .86), (5, 66, 4, .68)], .043)
    phrase(28, [(0, 67, 2, .92), (2.5, 71, 2, .69), (3.5, 74, 3, .83),
                (6.5, 69, 2.8, .81), (9, 66, 2.8, .65), (12, 64, 3, .77)])
    phrase(32, [(0, 62, 4, .78), (3, 66, 3.7, .52), (6, 64, 4, .67)], .048)
    phrase(34, [(1, 57, 4, .68), (4, 59, 5, .63), (9, 54, 4, .62),
                (14.5, 55, 3, .51), (20, 52, 4, .7)], .046)
    phrase(40, [(1, 54, 2.7, .65), (2.53, 57, 3, .78), (5.5, 64, 2.6, .62),
                (7, 61, 3.5, .78), (8.5, 59, 3.2, .74)], .05)
    phrase(43, [(0, 62, 3, .81), (1.53, 66, 3, .67), (3.5, 69, 2.5, .82),
                (6, 67, 2, .76), (8.5, 64, 2.3, .65)], .056)
    phrase(46, field, .031, reed=True)
    phrase(48, [(1.5, 69, 1.3, .7), (3, 66, 1.1, .61),
                (4.5, 67, 2.5, .88), (7.48, 62, 1.5, .63),
                (9, 66, 2.6, .98), (12, 64, 3.9, .92)], .035, reed=True)
    phrase(50, [(0, 66, 3, .84), (1.52, 69, 4, .8),
                (4.02, 71, 4, .66), (8, 62, 6, .72)], .064)
    for n, note in enumerate((38, 50, 57, 62, 66, 76)):
      self.nylon(52 * BAR + n * .108, note, 3.6, .046 - n * .004, .22)

  def lakeside(self):
    # The low thump of the actual exhaust disappears on small speakers.
    # Reinforce its upper orders through the start, roll and coast down.
    t = clock(7.97)
    rpm = curve(t, (0, 800), (.24, 2670), (.67, 2060), (1.72, 3830),
                (2.31, 4310), (2.52, 3090), (3.15, 4310), (4.72, 4090),
                (5.21, 3360), (6.14, 1760), (6.81, 1360), (7.97, 1120))
    exhaust, valves = self.engine(t, rpm, bike=True)
    roll = curve(t, (0, .45), (.44, .68), (2.3, .92), (2.62, .68),
                 (3.21, .94), (4.8, .87), (6.5, .47), (7.97, .35))
    motor = (.7 * exhaust + .47 * valves) * gate(t, .096, .34)
    self.put(2.67, motor * roll, .038, .06, .08)
    for at, side, pitch in [(.55, -.45, .92), (12.24, .38, 1.06),
                            (22.5, -.28, 1), (125.67, -.41, 1.07),
                            (138.45, .55, .9)]:
      self.birds(at, side, pitch)
    self.shore(10.3, 15.1, .53)
    self.shore(122.3, 21.7, .66)
    for at in (1.28, 2.57, 5.17, 10.72, 13, 17.18, 18.5, 23.27,
               38.75, 45.15, 63.6, 77.99, 88.52, 115.68, 124.96):
      self.thunk(at, 684, .016, -.08)

def performance(mix, source):
  # Keep the actual engine, feet, match, water and fire. The stereo
  # capture is locked to the same 800 samples per tick as the image.
  pcm = subprocess.check_output([
    os.getenv("MOPPE_FFMPEG", "ffmpeg"), "-v", "error", "-i", str(source),
    "-map", "0:a:0", "-ac", "2", "-ar", str(RATE), "-f", "f32le", "-"
  ])
  take = np.frombuffer(pcm, "<f4").reshape(-1, 2)[:len(mix.bus)]
  if len(take) < len(mix.bus):
    raise ValueError("the visit ended before the score")
  # Raise the quiet sounds of the ladder and the latch. A soft knee
  # keeps the impact at the block from pulling down the whole score.
  t = clock(LENGTH)
  level = curve(t, (0, .52), (9.1, .63), (9.6, .34), (11.4, .45),
                (12, .64), (20, .87),
                (25, 1.2), (30, 2.1), (40, 1.64), (44, 1.04),
                (62, 1.04), (66, .72), (71, 1.03), (77, 1.6),
                (93, 1.96), (104, 2.6), (118, 2), (122, .65),
                (129, .59), (136, .72), (143, .66))
  rumble = signal.butter(2, 39, btype="highpass", fs=RATE, output="sos")
  live = signal.sosfilt(rumble, take, axis=0).astype(np.float32)
  live = .12 * np.tanh(live * level[:, None] / .12)
  print("Game", loudness(live), flush=True)
  mix.bus += live


def main():
  parser = argparse.ArgumentParser(description=__doc__)
  parser.add_argument("out", type=Path)
  parser.add_argument("--take", type=Path)
  args = parser.parse_args()
  mix = Evening(LENGTH, 316)
  mix.accompany()
  mix.song()
  if args.take:
    mix.lakeside()
    performance(mix, args.take)
  mix.finish(args.out, BEAT)


if __name__ == "__main__":
  main()
