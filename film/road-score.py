#!/usr/bin/env -S uv run --script
# /// script
# requires-python = ">=3.11"
# dependencies = ["numpy>=2", "scipy>=1.13"]
# ///
"""Original score and foley. Run uv run film/road-score.py for road.toml
or uv run film/road-score.py --book film/homeward.toml for the second trip.

Each bar spans 80 frames at 30 fps. The shorter arrangement visits the
same places as the longer one. Both use cues inside the original takes
for sound effects, so trims and speed changes carry the sounds with them.
Keep score = "homeward" when copying that book to a new name. Re-render
after trimming with --book PATH --work DIR [--cut ride|journey|utflykt].
"""
import argparse
from dataclasses import dataclass
from itertools import groupby
from pathlib import Path
import runpy
from tempfile import TemporaryDirectory
import tomllib

import numpy as np

from road_audio import RATE, Studio, band

BOOK = Path(__file__).with_name("road.toml")
REEL = runpy.run_path(str(BOOK.parents[1] / "tools/reel"))
FPS = REEL["FPS"]
BEAT = 60 / 90
BAR = BEAT * 4

# Bass and four strings in an open voicing around E major. Start out in
# the relative minor. Keep B on top of the chords under the headlights.
CHORDS = {
  'c': (37, 47, 52, 59, 63),  # C#m9
  'a': (33, 52, 57, 61, 68),  # Amaj7
  'g': (32, 52, 59, 64, 66),  # E/G#
  'b': (35, 54, 59, 64, 66),  # Bsus
  'f': (42, 49, 57, 59, 64),  # F#m11
  'e': (28, 52, 56, 59, 66),  # Eadd9
}


class Score(Studio):
  def __init__(self, length, extended, homeward=False, outing=False):
    super().__init__(length, 129)
    self.extended = extended
    self.homeward = homeward
    self.outing = outing
    self.bar = 0

  def now(self, beats=0):
    return self.bar * BAR + beats * BEAT

  def phrase(self, notes, gain, colour='felt', octave=0):
    # Offset, pitch, length, touch. Keep a little space around the line
    # so we hear the road, the fire and especially the first birds.
    for beat, note, beats, touch in notes:
      at = self.now(beat) + self.rng.uniform(-.011, .016)
      level = gain * touch
      if colour == 'reed':
        self.reed(at, note + octave, beats * BEAT, level, .11)
      else:
        self.key(at, note + octave, beats * BEAT, level, -.14,
                 bright=colour == 'glass')

  def landscape(self, letters, strings, bass, rhythm, mode):
    # Each entry in the three envelopes is one bar. Let held voices
    # breathe across chord changes and stagger the fresh bow attacks.
    assert len(letters) == len(strings) == len(bass) == len(rhythm)
    for i, chord in enumerate(letters):
      at = self.now()
      root, *notes = CHORDS[chord]
      for j, pan in enumerate((-.52, .69, -.77, .44)):
        start = at + self.rng.uniform(-.21, .21)
        level = .00415 * strings[i] * (1 if j < 3 else .65)
        self.pad(start, notes[j], BAR, level, pan,
                 open_up=mode in ('sun', 'race'))
      strength = .018 * bass[i]
      if rhythm[i] >= 7:
        self.bass(at + .05, root, .82, strength)
        self.bass(at + 1.53 * BEAT, root + 12, .48, .55 * strength)
        self.bass(at + 2.55 * BEAT, root, .82, .79 * strength)
      elif strength:
        self.bass(at + .03, root, BAR * .94, strength)
      if rhythm[i]:
        self.motor(notes, rhythm[i] * .1, mode == 'race')
      if mode == 'fire':
        self.hearth(notes, i)
      self.bar += 1

  def motor(self, notes, strength, race):
    # Instrumental pulse in groups of three against a backbeat. Ghost
    # strokes sit behind the pulse and move between the two hands.
    sync = self.bar % 2
    taps = (0, 1.5, 2.75) if sync else (0, 1.75, 2.5)
    for beat, level in zip(taps, [1, .53, .78]):
      self.kick(self.now(beat), .29 * strength * level)
    for beat in (1, 3):
      touch = self.rng.uniform(.91, 1.04) * (.93 if beat == 1 else 1)
      self.rim(self.now(beat) + .018, .095 * strength * touch)
    if strength >= .7:
      self.brush(self.now(3.75), .012 * strength, -.52)
    edges = [0, 1, 2, 1, 3, 2, 1, 2] if sync else [0, 2, 1, 3, 2, 1, 2, 3]
    for j, which in enumerate(edges):
      late = .016 * (j % 2) + self.rng.uniform(.004, .011)
      at = self.now(j * .5) + late
      loud = j in (0, 3, 6)
      pan = (.34 if j % 2 else -.43) + .11 * np.sin(self.bar + j)
      self.brush(at, (.023 if j % 2 else .009) * strength, -pan)
      if strength >= .63 or loud:
        lev = (.064 if loud else .034) * (.36 + .64 * strength)
        self.pulse(at, notes[which], lev, pan)
    if race:
      # Interlock bright strokes with the duller eighths. The two
      # hands run in opposite directions and trade places each bar.
      run = [(0, 1), (3, 2), (5, 3), (6, 2), (8, 0), (11, 1), (14, 3)]
      if sync:
        run = [(1, 2), (3, 1), (5, 0), (8, 3), (10, 2), (13, 1), (15, 0)]
      for j, (step, which) in enumerate(run):
        pitch = notes[which] + 12
        when = self.now(step / 4) + self.rng.uniform(-.003, .009)
        level = [.061, .041, .03, .052, .039, .05, .041][j]
        pan = (-1) ** (sync + j) * .53
        self.tine(when, pitch, 1.32 * level * strength, pan)

  def hearth(self, notes, i):
    # Quiet answering bass strings, almost a second player by the fire.
    positions = [(0, 0), (1.51, 2), (2.02, 1), (3.3, 2)]
    if i % 2:
      positions = [(.0, 0), (.04, 1), (2.51, 2)]
    for beat, j in positions:
      at = self.now(beat) + self.rng.uniform(-.02, .015)
      play = self.nylon if j == 0 or i % 3 == 1 else self.key
      play(at, notes[j], 1.51, .049 if beat == 0 else .03, .41)

  def lift(self, beats, note, gain):
    # Backwards piano swells into either a headlight or first light.
    length = max(.13, beats * BEAT - .64)
    self.key(self.now() - length - .64, note, length, gain,
             .32, bright=True, reverse=True)

  def headlights(self):
    self.phrase([(1.5, 68, 2.8, .83), (3.0, 71, 2.4, .58),
                 (3.5, 66, 2.8, .72), (6.0, 64, 2.0, 1)], .095, 'glass')
    self.phrase([(.83, 49, 4, .56), (.92, 59, 4, .58)], .073)
    if self.extended or self.outing:
      self.phrase([(8, 61, 2.5, 1), (10.53, 64, 1, .61),
                   (11.52, 71, 1, .89), (12, 68, 3, 1),
                   (15.46, 66, 3, .67)], .071)
      self.landscape('ccagb', [4, 7, 8, 8, 7], [0, 2, 7, 7, 7],
                     [0, 0, 2, 3, 4], 'mist')
    else:
      self.landscape('cag', [4, 8, 8], [0, 7, 7], [0, 0, 3], 'mist')
    self.lift(3, 71, .06)
    self.phrase([(0, 68, 1.43, 1), (1.5, 71, .44, .82),
                 (2, 66, 2.31, .97), (4.52, 64, 1.21, .93),
                 (6, 61, 1.85, .79)], .07, 'reed')
    if self.extended or self.outing:
      self.phrase([(8, 64, 2, .8), (9.5, 68, 1.6, .9),
                   (11.5, 71, .54, .77), (12, 73, 2, 1),
                   (14.5, 71, .83, .78), (15, 66, 2, .85),
                   (16.5, 64, 2, .83)], .087, 'glass')
      self.landscape('caebab', [8, 7, 8, 8, 7, 5], [8, 7, 8, 8, 7, 4],
                     [7, 8, 8, 8, 6, 0], 'mist')
    else:
      self.landscape('cab', [8, 8, 5], [8, 7, 4], [7, 8, 3], 'mist')

  def clearing(self):
    if self.homeward:
      # The last footfalls in the grass, after the latch and scan.
      self.nylon(self.now(.5), 54, 2.2, .039, .36)
      self.nylon(self.now(2), 59, 1.6, .031, -.26)
      self.landscape('b', [3], [0], [0], 'mist')
    if self.extended:
      self.phrase([(1.5, 66, 1, .7), (2, 68, 1.71, 1), (4, 64, 3, .9),
                   (7.5, 61, 1.5, .76), (8, 64, 2, .8),
                   (10, 71, 1, .76), (11.5, 68, .47, .72),
                   (12, 66, 3, .81)], .067)
      self.landscape('fcab', [5, 4, 5, 4], [4, 4, 5, 4], [0, 0, 3, 2], 'fire')
    self.phrase([(0, 68, 2.4, 1), (2, 71, 1.4, .72),
                 (3.55, 66, 3.2, .87), (6.51, 64, 1.4, .74),
                 (8.53, 61, 2, .91), (10, 59, 1, .77),
                 (12, 64, 3, .83)], .075)
    if self.homeward:
      self.landscape('egca', [5, 4, 4, 5], [5, 4, 3, 4],
                     [2, 0, 0, 0], 'fire')
    elif self.extended:
      self.landscape('egcaf', [5, 4, 4, 5, 4], [5, 4, 4, 5, 3],
                     [2, 0, 0, 2, 0], 'fire')
    else:
      self.landscape('egca', [5, 4, 5, 4], [4, 3, 4, 3], [0, 0, 3, 0], 'fire')

  def night(self):
    if self.extended:
      # The line drops an octave as the second strap goes up.
      self.phrase([(0, 56, 2.8, .8), (3, 59, 1, .78), (4, 61, 3, .87),
                   (7.51, 64, 2, .61), (10, 61, 2, .67),
                   (12, 59, 3.36, .75), (16, 54, 3.48, .92)],
                  .065 if self.homeward else .067)
    if not self.homeward:
      if self.extended:
        self.landscape('cafeb', [4, 6, 5, 4, 3], [4, 3, 4, 3, 2],
                       [0] * 5, 'fire')
      self.phrase([(.12, 76, 2.3, .6)], .045, 'glass')
      self.landscape('ab', [.4, .9], [0, 0], [0, 0], 'stars')
    elif self.outing:
      # On the last note the hammock takes the weight. A quiet bar
      # under the treetops lets the morning come in from a distance.
      self.phrase([(0, 56, 2.8, .66), (3.5, 59, 2.8, .7),
                   (4, 61, 3.2, .87), (8, 64, 3.7, .66)], .065)
      self.landscape('caf', [4, 4, 3], [4, 3, 2], [0, 0, 0], 'fire')
      self.phrase([(1, 76, 3.7, .51)], .054, 'glass')
      self.landscape('a', [2.4], [1.4], [0], 'stars')
      self.bar += 1
      self.landscape('b', [2.7], [0], [0], 'stars')
    elif self.extended:
      # Leave two whole bars to the crickets before the first light.
      self.landscape('cafe', [4, 5, 4, 3], [4, 3, 3, 2], [0] * 4, 'fire')
      self.phrase([(1, 76, 3, .61), (3.53, 71, 3.8, .4)], .042, 'glass')
      self.landscape('fb', [2.4, .91], [1.4, 0], [0, 0], 'stars')
      self.bar += 2
      self.phrase([(2.5, 59, 5, .61), (4, 64, 3, .71),
                   (6, 66, 2, .45)], .051)
      self.landscape('ab', [.8, 3.7], [0, 2], [0, 0], 'stars')
    else:
      self.landscape('f', [3], [2], [0], 'fire')
      self.phrase([(.12, 76, 2.3, .56)], .045, 'glass')
      self.landscape('ab', [.6, .9], [0, 0], [0, 0], 'stars')

  def sunrise(self):
    self.lift(2.2, 76, .073)
    self.lift(1.38, 71, .052)
    self.phrase([(0, 64, 4, .9), (.13, 71, 3, .6),
                 (1.5, 76, 2, 1), (3.5, 78, 1, .58),
                 (4, 80, 2, .8), (5.5, 76, 2, .71),
                 (7.47, 73, 2, .58), (8, 71, 2.5, .73)], .086, 'glass')
    self.phrase([(0, 56, 3.6, .64), (4, 59, 3.92, .8),
                 (8, 61, 3.2, .76)], .049, 'reed')
    if self.extended:
      self.landscape('egaefb', [8, 7, 6, 6, 6, 7], [7, 6, 5, 5, 5, 6],
                     [0, 2, 3, 4, 3, 3], 'sun')
      if self.homeward:
        # Give the line and float the foreground at the lake.
        self.phrase([(1.52, 71, 2, .72), (3.5, 68, 3, .61),
                     (7, 66, 2, .67), (9.5, 64, 2, .76)], .062)
        self.landscape('eab', [5, 4, 4], [4, 2, 3], [0, 0, 0], 'sun')
      self.phrase([(0, 64, 2.3, 1), (2.03, 68, .73, .72),
                   (3.47, 71, 1.5, .9), (5, 68, .81, .78),
                   (6, 64, 2, .77), (8, 61, 3.2, .9),
                   (11.53, 59, 1.94, .72), (12, 57, 3, .96)], .071)
      self.landscape('cgafbb', [6, 4, 5, 5, 6, 8], [5, 4, 4, 6, 6, 7],
                     [0, 0, 2, 4, 5, 6], 'fire')
    else:
      self.landscape('egafb', [8, 6, 5, 5, 7], [7, 6, 4, 5, 6],
                     [0, 2, 3, 0, 5], 'sun')
      if self.outing:
        # A two-bar answer on the catch, into the motorbike.
        self.phrase([(.06, 71, 2, .8), (1.61, 76, 2, .93),
                     (4, 68, 2.4, .61), (6.35, 66, 1.7, .72)], .074, 'glass')
        self.landscape('eb', [6, 8], [5, 8], [3, 7], 'sun')

  def mounting(self):
    # Answer the first four notes from the Caddy on the bike. Hold
    # back at the sign, then let the kick come in with the throttle.
    self.lift(2.4, 71, .052)
    self.phrase([(0, 68, 2.4, .93), (3, 71, 1.1, .71),
                 (4, 66, 3.2, .82), (7.5, 64, 3.2, .78)], .072, 'glass')
    self.landscape('cga', [7, 7, 6], [7, 8, 6], [7, 8, 6], 'mist')
    self.phrase([(0, 61, 2.4, .81), (3.5, 64, .5, .66),
                 (4, 68, 2, .93), (6.52, 71, .72, .82),
                 (8, 66, 3.4, .86)], .072, 'reed')
    self.landscape('aeb', [5, 7, 8], [4, 7, 8], [0, 7, 8], 'race')

  def trails(self):
    self.lift(3, 68, .079)
    hook = [(0, 68, 1.42, 1), (1.5, 71, .46, .83),
            (2, 66, 2.2, .93), (4.52, 64, 1.37, .88),
            (6, 61, 1.38, .79), (7.5, 64, .48, .77),
            (8, 68, 1.41, 1), (9.5, 71, 1.2, .91),
            (11, 76, 2.52, 1), (13.5, 71, .44, .73),
            (14, 66, 1.72, .82)]
    self.phrase(hook, .081, 'reed')
    self.phrase(hook[::2], .064, 'glass', 12)
    short = self.homeward and not (self.extended or self.outing)
    self.landscape('caeb', [8, 8, 8, 8], [8, 9, 8, 9],
                   [9, 9, 9, 5 if short else 9], 'race')
    if self.extended:
      self.phrase([(0, 64, 2, .87), (1.51, 68, 1, .72),
                   (2.49, 71, 1.32, .94), (4, 76, 2.3, 1),
                   (6.5, 78, 1.5, .8), (8, 80, 3, 1),
                   (11, 78, .92, .73), (12, 76, 1, .96),
                   (13.5, 71, 1, .80), (15.5, 66, 1, .83),
                   (16, 68, 3.3, 1)], .081, 'glass')
      self.landscape('cgabe', [8, 8, 9, 8, 8], [9, 9, 8, 7, 8],
                     [9, 9, 10, 9, 7], 'race')
    last = [(0, 64, 1.39, .87), (1.5, 68, .46, .81),
            (2, 71, 2.5, 1), (4.62, 66, 2, .77),
            (7.51, 59, 2, .67), (8, 64, 4, .87)]
    self.phrase([(0, 64, 4, .87)] if short else last, .088, 'glass')
    # A quiet answer from the camp strings just as the title settles.
    resolve = self.now(0 if short else 8)
    for i, note in enumerate((47, 52, 59, 68, 71)):
      self.nylon(resolve + .039 * i, note, 2.4, .034, .21 * (i - 2))
    if short:
      self.landscape('e', [6], [6], [0], 'sun')
    else:
      self.landscape('abe', [8, 7, 6], [8, 6, 6], [7, 4, 0], 'sun')

  def nordan(self, shots, layer):
    # Nine bars. Let the intake, wind and rustling cloth take the first
    # half-beat, then bring the high line back down as the sun goes.
    if layer != 'effects':
      self.phrase([(.53, 59, 2.4, .72), (2, 64, 1.8, .88),
                   (3.53, 68, 3.36, 1), (6.54, 66, 1.43, .64)], .086)
      self.landscape('ca', [5, 7], [3, 5], [0, 3], 'mist')
      self.lift(2, 71, .047)
      self.phrase([(0, 71, 2.55, .91), (3, 68, 1.24, .65),
                   (4.6, 66, 2, .79), (6.55, 64, 1, .61)], .072, 'glass')
      self.landscape('gb', [8, 8], [7, 7], [5, 6], 'mist')
      self.lift(3, 64, .057)
      self.phrase([(0, 68, 2.3, .92), (2.65, 71, .94, .72),
                   (4, 73, 2.8, 1), (7.5, 71, 1.3, .66),
                   (9, 68, 2.23, .79)], .069, 'reed')
      self.landscape('caf', [9, 9, 8], [9, 9, 7], [8, 8, 6], 'race')
      self.phrase([(0, 66, 2.21, .86), (2.45, 59, 1.2, .52),
                   (4, 64, 3, 1)], .079, 'glass')
      for i, note in enumerate((47, 52, 59, 68, 71)):
        self.nylon(self.now(4) + .043 * i, note, 2.42, .036, .18 * (i - 2))
      self.landscape('be', [8, 5], [6, 3], [3, 0], 'mist')
    if layer == 'music':
      return
    self.rng = np.random.default_rng(720)
    self.wind(0, shots[-1].end, .011)
    # Continuous piston phase under all six cameras. Pull the exhaust
    # into the distance as the last shot rises above the road.
    views = []
    for shot in shots:
      detail = shot.take.get('env', {}).get('CRUISE_DETAIL')
      pan = .25 if detail == 'reverse' else -.25
      gain = .91 if detail else .46
      views.extend([(shot.start + .18, gain, pan),
                    (shot.end - .18, .07 if shot is shots[-1] else gain,
                     -.63 * pan)])
      if detail:
        for i in range(2, int(shot.length * 3), 2):
          self.fabric(shot.start + i / 3, .43, .008, -.72 * pan)
    self.bike(0, shots[-1].end, True, views, 0, gain=.045)

  def nysno(self):
    # Twelve bars. High felt notes fall one at a time onto the crystals.
    # The pulse arrives with the skis on bar five, runs under the Ripa
    # and is gone before the sun is. End on the open chord of the title.
    self.landscape('ea', [3, 4], [0, 2], [0, 0], 'mist')
    self.bar = 0
    self.phrase([(.5, 71, 2.6, .74), (3, 78, 1.8, .66), (4.52, 76, 2, .8),
                 (6.51, 83, 1.3, .7), (7.26, 80, 1.6, .58)], .066, 'glass')
    self.bar = 2
    self.phrase([(0, 85, 1.2, .54), (1.01, 78, 2.2, .62),
                 (2.5, 68, 3, .86), (5.5, 71, 1.9, .73)], .068)
    self.landscape('cb', [5, 6], [3, 5], [0, 0], 'mist')
    self.lift(2.6, 71, .062)
    self.phrase([(0, 68, 1.42, 1), (1.5, 71, .46, .83), (2, 76, 2.2, .95),
                 (4.52, 73, 1.37, .82), (6, 71, 1.9, .84),
                 (8, 76, 1.41, 1), (9.5, 78, 1.2, .91), (11, 80, 2.5, 1),
                 (13.5, 78, .44, .7), (14, 71, 1.8, .82)], .074, 'glass')
    self.landscape('eacb', [8, 8, 9, 9], [8, 8, 9, 8], [7, 8, 9, 8], 'race')
    self.phrase([(0, 73, 2.6, .9), (3, 71, 1.4, .68), (5, 68, 2.2, .76),
                 (7.5, 66, 1.4, .57)], .072, 'reed')
    self.landscape('ac', [7, 5], [5, 3], [2, 0], 'mist')
    self.phrase([(1, 64, 1.4, .72), (2.5, 71, 2, .7), (4, 76, 3.6, .9)],
                .073)
    for i, note in enumerate((40, 52, 59, 64, 71, 78)):
      self.nylon(self.now(4) + .047 * i, note, 3, .046, .18 * (i - 2))
    self.landscape('be', [5, 5], [2, 2], [0, 0], 'mist')

  def lastlight(self):
    # Eighteen bars. The three notes on the strap grow into the line
    # over the pass. Let the soles and the ladle keep time until then.
    for beat, note, touch in ((.42, 59, .78), (1.51, 66, 1), (3, 64, .81),
                              (6.52, 59, .63), (7.02, 61, .57)):
      self.nylon(self.now(beat), note, 2.45, .087 * touch, .29)
    self.landscape('ea', [3, 4], [2, 3], [0, 0], 'mist')
    self.phrase([(0, 59, 2, .71), (1.51, 66, 2, 1), (3.02, 64, 3, .92),
                 (6.47, 56, 1.5, .61)], .073)
    self.landscape('cg', [5, 5], [4, 4], [0, 0], 'mist')
    self.lift(1.7, 64, .027)
    self.phrase([(.51, 68, 3, .81), (3, 66, 1.5, .7),
                 (4.53, 61, 2, .71), (7.5, 59, 1.3, .58)], .056)
    self.landscape('af', [5, 4], [4, 3], [0, 0], 'fire')
    self.phrase([(.49, 71, 2.8, .70), (3, 68, 2.3, .61),
                 (5, 66, 2.7, .54)], .055, 'glass')
    self.landscape('eb', [4, 3], [3, 2], [0, 0], 'mist')
    self.landscape('ca', [2, 4], [2, 4], [0, 0], 'mist')
    self.lift(2.3, 68, .036)
    self.phrase([(0, 59, 1.7, .8), (1.49, 66, 1.4, 1),
                 (3, 64, 2.64, .79), (5.5, 68, 2, .69),
                 (6.92, 71, 1.57, .81)], .078)
    self.landscape('gb', [6, 7], [5, 6], [0, 2], 'mist')
    self.phrase([(0, 71, 2.5, .85), (2, 78, 3.2, .86), (5, 76, 2, .8),
                 (7.47, 73, 2, .73), (10, 71, 2, .91),
                 (12.52, 68, 2, .79), (14.47, 66, 2.0, .69)], .058, 'reed')
    self.landscape('cafb', [8, 8, 7, 6], [7, 8, 7, 6], [4, 6, 6, 4], 'sun')
    for i, note in enumerate((40, 52, 59, 64, 66, 71)):
      self.nylon(self.now() + .047 * i, note, 3.1, .049, .18 * (i - 2))
    self.phrase([(.49, 68, 1.7, .74), (2, 66, 1.6, .69),
                 (3.49, 64, 3.8, 1)], .069)
    self.landscape('ee', [6, 3], [4, 1], [0, 0], 'mist')

  def lastlight_sound(self, shots, book, cut, folder):
    # Take the actual breathing, steam, footsteps and piston phase
    # from the cut. Leave the top end clear for the picking hand.
    edit = REEL['timeline'](book, cut)
    videos = {s.name: folder / f'{s.name}.mp4' for s in shots}
    with TemporaryDirectory() as tmp:
      path = Path(tmp) / 'game.pcm'
      REEL['cut_sound'](path, videos, edit, book.get('gain_db'))
      raw = np.fromfile(path, dtype='<i2').reshape(-1, 2)
    self.rng = np.random.default_rng(954)
    for shot in shots:
      a, b = round(shot.start * RATE), round(shot.end * RATE)
      strength = .59 if shot.machine == 'bike' else .30
      for channel in range(2):
        x = raw[a:b, channel].astype(np.float32) / 32768
        clean = .24 * x + .76 * band(x, 32, 2350)
        self.bus[a:b, channel] += strength * clean
      if shot.name == 'gold':
        shot.cue(.65, self.birds, -.56, .78)
      elif shot.name == 'needle':
        shot.cue(5.47, self.fabric, .51, .025, .24)
        shot.cue(5.92, self.thunk, 337, .032, .25)
        shot.cue(6.39, self.fabric, .32, .018, .27)
      elif shot.name == 'cast':
        # The float lands on frame 102 of this walk, before trimming.
        shot.cue(2.71, self.fabric, .46, .018, -.21)
        shot.cue(3.4, self.water, .53)
        shot.cue(3.86, self.birds, .64, 1.19)
      elif shot.name == 'saddle':
        shot.cue(2.18, self.fabric, .47, .018, -.23)
        shot.cue(3.15, self.thunk, 163, .039, -.14)
        shot.cue(3.98, self.thunk, 89, .054, .09)

  def play(self):
    self.headlights()
    self.clearing()
    self.night()
    self.sunrise()
    if self.homeward and self.extended:
      self.mounting()
    self.trails()

  def crossing(self, run):
    # Keep one engine running even when we jump ahead within a drive.
    # Carry the camera through a short crossfade at each picture cut.
    shot = run[0]
    intro = float(shot.take['env']['CRUISE_INTRO'])
    start = shot.at(4)
    brake, leave, _ = shot.inputs('click')[-3:]
    angles = []
    if len(run) > 1:
      for clip in run:
        angle = (clip.first - 4) / intro
        edge = clip.end - start - min(.12, clip.length / 4)
        angles.extend([(clip.start - start, angle),
                       (edge, angle + clip.length * clip.stride / intro)])

    def offset(source):
      for clip in run:
        time = clip.at(source)
        if time <= clip.end:
          return max(time, clip.start) - start
      return run[-1].end - start

    self.caddy(start, offset(4 + intro), offset(brake),
               offset(brake + 2.78), offset(leave), angles)

  def motorbike(self, run):
    rolling = run[0].name != 'saddle'
    start = run[0].start if rolling else run[0].at(9.97)
    if start >= run[-1].end:
      return
    views = []
    for shot in run:
      a, b = max(0, shot.start - start), shot.end - start
      if b <= a:
        continue
      cut = min(.16, (b - a) * .32)
      if shot.name == 'saddle':
        focus = (.54, -.08), (.8, -.06)
      elif shot.scene == 'post':
        focus = (.76, -.11), (.79, .04)
      elif shot.scene == 'cruise':
        focus = (.92, -.31), (1.08, .11)
      elif shot.first >= 27:
        focus = (.46, .06), (.02, -.08)
      elif shot.first >= 19:
        focus = (1.21, .29), (.93, -.32)
      else:
        focus = (.86, -.24), (.72, .24)
      views.extend([(a + cut, *focus[0]), (b - cut, *focus[1])])
    # In the long edit the bike waits at the sign before joining the
    # road. In the short one the cut goes straight into the bend.
    join = start
    throttle = None
    for shot in run:
      if shot.name == 'verge':
        choose = shot.inputs('tap E') or shot.inputs('click')
        join = shot.at(choose[1] + .09)
        if self.homeward:
          throttle = shot.throttle(start)
        break
    self.bike(start, run[-1].end - start, rolling, views, join - start,
              gain=.057 if self.homeward else .049, throttle=throttle)

  def supper(self, run):
    # One uninterrupted fire. Let the pan come close as the shot
    # changes and recede again on the bite.
    end = run[-1].end
    start = pan = end
    serve = None
    for shot in run:
      lit, fry = shot.fire()
      if shot.at(lit) < shot.end:
        start = min(start, max(shot.start, shot.at(lit)))
      if shot.at(fry) < shot.end:
        pan = min(pan, max(shot.start, shot.at(fry)))
      if self.homeward and shot.scene == 'pan' and shot.at(19) < shot.end:
        serve = max(shot.start, shot.at(19))
    if start < end:
      self.camp(start, end - start, pan - start if pan < end else None,
                serve - start if serve is not None else None)

  def effects(self, shots):
    self.rng = np.random.default_rng(1282)
    sunrise = BAR * (27 if self.extended else 12)
    stopped = 21.15 if self.extended else 14.48
    night = 13 if self.extended else 7
    morning = 32 if self.extended else 14
    if self.homeward:
      lake = next(s for s in shots if s.name == 'firstlight')
      sunrise = lake.at(9.83)
      stopped = 21.15 if self.extended or self.outing else 14
      night = 21 if self.extended else 13 if self.outing else 8
      morning = next(s.start for s in shots if s.name == 'saddle') - sunrise
    self.wind(stopped - 2, sunrise - stopped + 4, .0057)
    self.crickets(sunrise - night, night - .75)
    self.wind(sunrise, morning, .0063)
    self.birds(sunrise + .18, -.67)
    self.birds(sunrise + 1.89, .78, .85)
    self.birds(sunrise + 4.73, -.52, 1.15)
    motors = {'saddle', 'verge', 'turn', 'postcard', 'mist'}
    motors.update(shot.name for shot in shots if shot.machine == 'bike')
    for run in sequences(shots, motors):
      self.motorbike(run)
    for run in sequences(shots, {'kindle', 'supper'}):
      self.supper(run)
    for run in sequences(shots, {'cast', 'cork'}):
      self.shore(run[0].start, run[-1].end - run[0].start)
    cars = {s.name for s in shots if s.machine == 'caddy'}
    for run in sequences(shots, cars):
      self.crossing(run)
    for shot in shots:
      scene = shot.scene
      if scene == 'cruise' and shot.machine == 'caddy':
        # Two starts on the same road. Axle crossings and stops are
        # at different source times in the two recordings.
        walk = shot.inputs('click')[-1]
        entry = 10.4 if shot.name == 'blue' else 16.22
        shot.bed(entry, entry + 5.29, self.bridge)
        shot.bed(walk + .12, walk + 2.82, self.footsteps)
        if self.homeward:
          # Keep walking after the scan until the camera settles on
          # the shoulder. The rustle recedes with the grass.
          shot.bed(walk + 3, walk + 7.03, self.footsteps, .018)
      decisions = []
      if self.homeward and scene != 'cruise':
        decisions = shot.inputs('click')[1:]
      for second, action in shot.controls:
        if action == 'tap Q':
          shot.cue(second, self.scan)
        elif action in ('click', 'tap E', 'tap Down', 'press'):
          answer = action == 'tap E' or second in decisions
          shot.cue(second, self.tick, answer)
      if scene == 'point':
        # point_staging.cc takes over until the backpack menu opens.
        cues = [1, 2.8, 3.8, 7.2, 7.38, 8.8, 9.9, 13, 15.5, 15.68]
        limit = int(shot.take.get('env', {}).get('REEL_CUES', len(cues)))
        for k, second in enumerate(cues[:limit]):
          shot.cue(second, self.tick, k in (2, 6))
        shot.bed(1.11, 2.13, self.footsteps)
        shot.bed(3.91, 4.85, self.footsteps)
        shot.cue(4.78, self.fabric, .39, .027, -.24)
        shot.cue(5.04, self.tine, 80, .037, .28)
        if shot.name == 'kindle':
          lit, fry = shot.fire()
          shot.cue(shot.inputs('click')[0], self.fabric, .23, .017, -.14)
          shot.cue(lit - .06, self.fabric, .62, .041, .04)
          shot.cue(fry, self.thunk, 390, .039, .1)
        elif limit > 6:
          shot.bed(7.37, 8.57, self.footsteps)
          shot.cue(9.91, self.fabric, .37, .019, -.14)
      elif scene == 'pan':
        shot.bed(0, 4.71, self.footsteps)
        shot.cue(12.37, self.flip)
        shot.cue(19.39, self.fabric, .34, .021, .1)
        shot.cue(19.74, self.grit, .22, 24, 1560, 5590, .021, -.19)
      elif scene == 'camp':
        # A fourth click may choose the finished bed.
        _, strap, tree = shot.inputs('click')[:3]
        shot.bed(.12, 1.94, self.footsteps)
        shot.bed(tree + .18, tree + 1.41, self.footsteps)
        shot.cue(strap + .03, self.fabric, .44, .016, .24)
        shot.cue(strap + 1.09, self.tine, 76, .024, -.29)
        shot.cue(tree + 1.46, self.fabric, .83, .029, .21)
        shot.cue(tree + 1.74, self.thunk, 313, .031, -.28)
      elif scene == 'dawn':
        shot.bed(10.1, 18.4, self.camp)
        shot.cue(19.33, self.thunk, 99, .049, -.21)
        shot.cue(20.24, self.fabric, 1.22, .023, -.13)
        shot.cue(20.96, self.fabric, .46, .017, .24)
        shot.cue(34.15, self.fabric, .83, .016, .21)
        shot.cue(34.78, self.footsteps, .34, .018)
      elif scene == 'post':
        shot.cue(1.32, self.tick)
        if shot.name == 'directions':
          shot.cue(5.84, self.fabric, .25, .026, .04)
      elif scene == 'fish':
        choose = shot.inputs('click')[1]
        if self.homeward:
          # Walk down to the bank before the rod swings forward.
          shot.bed(choose + .11, choose + 2.02, self.footsteps)
          shot.cue(choose + 2.02, self.fabric, .34, .031, -.21)
          shot.cue(choose + 2.65, self.water, .52)
        else:
          shot.cue(choose + .35, self.fabric, .34, .031, -.21)
          shot.cue(choose + 1.08, self.water, .42)
      elif scene == 'cork':
        shot.cue(15.96, self.water, .74)
        shot.cue(17.04, self.water, .45)
        shot.cue(18.06, self.water, .48)
        shot.cue(19.34, self.fabric, .28, .021, .24)
        shot.cue(19.47, self.water, .32)
        shot.cue(20.56, self.tine, 83, .029, .21)
      elif scene == 'ski':
        self.skis(shot.start, shot.length, shot.first)
        shot.cue(11.46, self.thunk, 111, .071, .12)
        shot.cue(11.42, self.fabric, .57, .034, .16)
      elif scene == 'opening':
        if shot.name == 'firstlight':
          self.shore(shot.start, shot.length, .31)
        else:
          self.wind(shot.start - .51, shot.length + 1.34, .012)


@dataclass
class Shot:
  name: str
  take: dict
  start: float
  first: float
  length: float
  stride: int
  controls: list

  @property
  def end(self):
    return self.start + self.length

  @property
  def scene(self):
    return self.take.get('scene', self.name)

  @property
  def machine(self):
    return self.take.get('env', {}).get('CRUISE_MACHINE')

  def inputs(self, action):
    return [s for s, cmd in self.controls if cmd == action]

  def throttle(self, origin):
    # Only use a complete gesture. Ride cuts away before the release.
    press = release = None
    for when, action in self.controls:
      if not self.start <= self.at(when) < self.end:
        continue
      if action == 'press':
        press = when
      elif action == 'release' and press is not None:
        release = when
      elif action == 'click' and release is not None:
        return tuple(self.at(t) - origin for t in (press, release, when))

  def fire(self):
    if self.name == 'kindle':
      # Use the actual confirm events for lighting and setting the pan.
      choices = self.inputs('tap E') or self.inputs('click')[1:]
      lit, pan = choices[1:3]
      return lit, pan + .07
    return 6.24, 8.12

  def at(self, source):
    return self.start + (source - self.first) / self.stride

  def cue(self, source, effect, *args):
    when = self.at(source)
    if self.start <= when < self.end:
      effect(when, *args)

  def bed(self, first, last, effect, *args):
    start = max(self.start, self.at(first))
    end = min(self.end, self.at(last))
    if end > start + .02:
      effect(start, end - start, *args)


def sequences(shots, names):
  for match, group in groupby(shots, lambda shot: shot.name in names):
    if match:
      yield list(group)


def controls(book, name):
  # Resolve inherited scripts and the exact frame count of each glide.
  # The two layouts use different coordinates at matching times.
  _, args = REEL['recipe'](book, name, 'wide')
  if '--control' not in args:
    return
  at = 0
  for cmd in args[args.index('--control') + 1:args.index('--')]:
    verb, *params = cmd.split()
    if verb == 'wait':
      at += float(params[0])
    elif verb == 'tap':
      yield at, cmd
    elif verb in ('press', 'release', 'click') and 'right' not in params:
      # Camera orbits do not trigger the action wheel or the throttle.
      yield at, verb


def render(book, cut, path, layer, game_layout='wide'):
  shots, frames = [], 0
  for name, first, count, stride in REEL['timeline'](book, cut):
    take = book['take'][name]
    source = take.get('start', 0) + first / FPS
    shots.append(Shot(name, take, frames / FPS, source, count / FPS,
                      stride, list(controls(book, name))))
    frames += count
  mix = Score(frames / FPS, cut == 'journey',
              book.get('score') == 'homeward', cut == 'utflykt')
  if book.get('score') in ('lastlight', 'nysno'):
    if layer != 'effects':
      getattr(mix, book['score'])()
    if layer != 'music':
      mix.lastlight_sound(shots, book, cut, path.parent / game_layout)
  elif book.get('score') == 'nordan':
    mix.nordan(shots, layer)
  else:
    if layer != 'effects':
      mix.play()
    if layer != 'music':
      mix.effects(shots)
  mix.finish(path, BEAT)


if __name__ == '__main__':
  parser = argparse.ArgumentParser(description=__doc__)
  parser.add_argument('--book', type=Path, default=BOOK,
                      help='shot list, defaults to film/road.toml')
  parser.add_argument('--work', type=Path,
                      help='output directory, defaults to build/<book name>')
  parser.add_argument('--cut')
  parser.add_argument('--game-layout', choices=['wide', 'tall'], default='wide',
                      help='take the stereo game mix from this camera')
  parser.add_argument('--layer', choices=['music', 'effects'],
                      help='audition one layer at full loudness')
  args = parser.parse_args()
  book = tomllib.loads(args.book.read_text())
  if args.cut and args.cut not in book['cut']:
    parser.error(f'unknown cut {args.cut!r} in {args.book}')
  args.work = args.work or BOOK.parents[1] / 'build' / args.book.stem
  args.work.mkdir(exist_ok=True, parents=True)
  for cut in book['cut']:
    if args.cut and cut != args.cut:
      continue
    suffix = f'-{args.layer}' if args.layer else ''
    render(book, cut, args.work / f'{cut}{suffix}.wav', args.layer,
           args.game_layout)
