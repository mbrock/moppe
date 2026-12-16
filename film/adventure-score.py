#!/usr/bin/env -S uv run --script
# /// script
# requires-python = ">=3.11"
# dependencies = ["numpy>=2", "scipy>=1.13"]
# ///
"""Original music and effects for the edits in adventure.toml.

Run with uv run film/adventure-score.py. No sound banks or recordings.
The score is in beats. Effects follow events inside each source take.
"""
import argparse
from pathlib import Path
import tomllib

import numpy as np
from scipy import signal
from scipy.io import wavfile

RATE = 48000
BEAT = .6
TAU = np.pi * 2
BOOK = Path(__file__).with_name("adventure.toml")

# Bass and four open strings. Keep the high E and F# ringing across
# changes. The tune comes back an octave down at the hammock.
CHORDS = {
  "D": (38, 50, 57, 64, 66), "A": (33, 52, 57, 61, 64),
  "B": (35, 54, 59, 62, 69), "G": (31, 50, 55, 59, 66),
  "E": (40, 52, 55, 59, 62), "F": (42, 50, 57, 62, 64),
}
# (beat, pitch, length in beats)
TUNE = [
  [(0, 69, 1.4), (1.5, 76, .42), (2, 78, 1.4), (3.5, 76, .43)],
  [(0, 74, 2.4), (2.5, 71, .47), (3, 69, .93)],
  [(.5, 66, .7), (1.5, 69, .45), (2, 71, .85), (3, 74, .94)],
  [(0, 76, 2.6)],
]

# The response as the bike leaves the road. Hold the high A over the
# changing bass, then leave a bar clear for the brake and the engine.
ANSWER = [
  [(0, 78, .7), (1, 76, .46), (1.5, 74, .91), (3, 69, .79)],
  [(0, 71, .8), (1.5, 74, .45), (2, 78, .8), (3, 81, 2.4)],
  [(1.5, 78, .45), (2, 76, .81), (3, 74, .45), (3.5, 71, .45)],
  [(0, 73, .94), (1, 69, 1.6)],
]


def timebase(seconds):
  return np.arange(round(seconds * RATE)) / RATE


def gate(t, attack=.005, release=.05):
  return np.clip(np.minimum(t / attack, (t[-1] - t) / release), 0, 1)


def hz(note):
  return 440 * 2 ** ((note - 69) / 12)


class Mix:
  def __init__(self, length):
    self.rng = np.random.default_rng(129)
    self.bus = np.zeros((round(length * RATE), 2))

  def put(self, at, sound, level, pan=0):
    start = round(at * RATE)
    dest = self.bus[max(0, start):max(0, start + len(sound))]
    gains = level * np.sqrt([1 - pan, 1 + pan])
    src = sound[max(-start, 0):][:len(dest)]
    dest += src[:, None] * gains

  def air(self, t, low, high):
    filt = signal.butter(2, (low, high), 'bandpass', fs=RATE, output='sos')
    noise = signal.sosfilt(filt, self.rng.normal(size=len(t)))
    return noise / np.std(noise)

  def string(self, at, note, length, level, pan=0, lead=False):
    t = timebase(length + .24)
    f = hz(note) * self.rng.uniform(.9991, 1.0009)
    # A sharp string settles into pitch. Let each upper partial decay
    # faster. A second string beats against the lead.
    phase = TAU * f * (t + .00023 * (1 - np.exp(-50 * t)))
    voice = np.zeros_like(t)
    for n, weight in enumerate([1, .52, .26, .07, .13, .065, .028], 1):
      part = n * (1 + n * n * .000032) * phase
      partial = np.sin(part)
      if lead:
        partial += .56 * np.sin(part * 1.0038)
      voice += weight * partial * np.exp(-t * (.98 + .59 * n))
    voice += .028 * self.air(t, 900, 5200) * np.exp(-t * 72)
    self.put(at, voice * gate(t, .003, .24), level, pan)

  def bar(self, i, chord, energy, melody):
    at = BEAT * 4 * i
    bass, *notes = CHORDS[chord]
    # Bowed bed, with slow, independent vibrato on opposite sides.
    t = timebase(3.38)
    for j, note in enumerate(notes[:3]):
      vib = .34 * np.sin(TAU * (4.1 + .26 * j) * t + i)
      p = TAU * hz(note) * t + vib
      wave = np.sin(p) + .42 * np.sin(p * 1.996) + .2 * np.sin(3 * p)
      self.put(at, wave * gate(t, .72, 1.03), .024, (j - 1) * .63)
    # Leave space for the tune. Lighter upbeats sit just behind the beat.
    pattern = ((0, 2, 1, 3, 1, 2, 0, 2) if i % 2 == 0
               else (0, 1, 3, 2, 0, 3, 1, 2))
    for k, n in enumerate(pattern):
      if energy < .2 and k not in (0, 3, 5):
        continue
      off = k * .5 * BEAT + (k % 2) * .016 + self.rng.uniform(0, .009)
      self.string(at + off, notes[n], 1.38, .086 if k % 3 == 0 else .058,
                  -.36 if n % 2 == 0 else .34)
    for offset, note, length in melody:
      self.string(at + offset * BEAT, note, length * BEAT,
                  .093, .09, lead=True)
    for k in ([0, 2.5] if energy > .4 else [0]):
      t = timebase(1.42 if k == 0 else .78)
      p = TAU * hz(bass) * t
      tone = np.sin(p) + .35 * np.sin(2 * p) + .19 * np.sin(3 * p)
      self.put(at + k * BEAT, tone * gate(t, .026, .32) * np.exp(-t * 1.2),
               .122 + energy * .061)
    if energy > 0:
      for k in range(8):
        start = at + k * BEAT / 2 + (k % 2) * .018
        if k in (0, 3, 5):
          t = timebase(.33)
          kick = np.sin(TAU * (53 * t + 2.25 * (1 - np.exp(-40 * t))))
          self.put(start, kick * gate(t, .002) * np.exp(-t * 14),
                   energy * (.24 if k == 0 else .145))
        if k in (2, 6):
          t = timebase(.19)
          rim = np.sin(TAU * t * 318) + .68 * self.air(t, 550, 3300)
          self.put(start + .01, rim * np.exp(-t * 34) * gate(t, .001),
                   energy * .087, -.2)
        t = timebase(.118)
        brush = self.air(t, 5300, 11400) * gate(t, .018, .096)
        self.put(start - .014, brush, energy * (.011 + .012 * (k % 2)), .42)

  def play(self, cut):
    if cut == 'day':
      sections = [
        ('DGBA', .18, 0), ('DGBADGBAGA', .93, 0),
        ('BEA', 0, None), ('GDFGDA', .45, 2), ('GBD', 0, 0),
      ]
    elif cut == 'postcard':
      sections = [('DGBA', .94, 0), ('BGDA', .43, 2), ('GD', 0, 0)]
    else:
      sections = [('BEGA', .24, 2), ('BDGABG', .87, 0), ('EFGD', 0, 2)]
    last = sum(len(chords) for chords, _, _ in sections) - 1
    index = 0
    for chords, energy, motif in sections:
      for bar, chord in enumerate(chords):
        melody = TUNE[(motif + bar) % 4] if motif is not None else []
        if energy == 0:
          melody = [(k, note - 12, length) for k, note, length in melody]
        if index == last:
          melody = [(0, 74, 4)]
        if cut == 'day' and index in (4, 5, 13):
          melody = []
        if cut == 'day' and 8 <= index < 12:
          melody = ANSWER[index - 8]
        if cut == 'dusk' and 4 <= index < 8:
          melody = ANSWER[index - 4]
        self.bar(index, chord, energy, melody)
        index += 1

    # Short dotted echo and a different small wooden room in each ear.
    for ch in range(2):
      dry = self.bus[:, ch].copy()
      delay = round((.444 + ch * .012) * RATE)
      self.bus[delay:, ch] += .102 * dry[:-delay]
      t = timebase(1.6)
      impulse = self.air(t, 160, 5300) * np.exp(-4.4 * t) * gate(t, .04)
      impulse *= .26 / np.linalg.norm(impulse)
      self.bus[:, ch] += signal.oaconvolve(dry, impulse)[:len(dry)]

  def ride(self, at, duration, speeds):
    t = timebase(duration)
    rpm = np.interp(t / duration, *zip(*speeds))
    rpm += 27 * np.sin(6 * t) + 32 * self.air(t, 1, 12)
    p = TAU * np.cumsum(rpm / (60 * RATE))
    engine = sum(np.sin(n * p) / n ** .7 for n in range(1, 10))
    exhaust = ((engine + self.air(t, 110, 1500) * .23) *
               (1 + .21 * np.sin(p / 2)))
    self.put(at, np.tanh(exhaust) * gate(t, .32, .36), .088, -.06)
    self.put(at, self.air(t, 200, 3200) * gate(t, .55, .74), .011, .23)

  def birds(self, at):
    for k, f in enumerate((2100, 2650, 2270, 1900)):
      t = timebase(.124)
      wave = np.sin(TAU * (f * t + 38 * np.sin(7 * t) - 1900 * t ** 2))
      self.put(at + k * .16, wave * gate(t, .041, .082), .018, -.62)

  def crickets(self, at):
    for k in range(7):
      f = self.rng.uniform(3650, 3980)
      t = timebase(.27)
      trills = (.5 + .5 * np.sin(TAU * t * 26)) ** 3
      chirp = np.sin(TAU * f * t) * gate(t, .062, .09) * trills
      self.put(at + .76 * k, chirp, .009, .56 if k % 2 else -.43)

  def water(self, at):
    t = timebase(.64)
    self.put(at, self.air(t, 450, 4900) * gate(t, .048) *
             np.exp(-6 * t), .068, .14)
    for k in range(16):
      t = timebase(.102)
      f = self.rng.uniform(480, 2150)
      wave = np.sin(TAU * f * t * (1 + t * 1.4)) * np.exp(-53 * t)
      self.put(at + .024 * k, wave * gate(t, .002), .043,
               self.rng.uniform(-.45, .45))

  def camp(self, at, length):
    t = timebase(length)
    self.put(at, self.air(t, 1300, 8800) * gate(t, .28, .52), .012, .12)
    for k in range(round(32 * length)):
      t = timebase(.048)
      spark = self.air(t, 390, 6100) * gate(t, .0005) * np.exp(-125 * t)
      self.put(at + self.rng.uniform(0, length), spark,
               self.rng.uniform(.012, .075), self.rng.uniform(-.42, .42))

  def effects(self, cut, shots):
    t = np.arange(len(self.bus)) / RATE
    for pan in (-.87, .87):
      wind = self.air(t, 105, 740) * (.79 + .18 * np.sin(1.8 * t + pan))
      self.put(0, wind * gate(t, .25, 1.1), .009, pan)
    if cut == 'day':
      self.ride(-.65, 3.2, [(0, 4100), (.7, 5400), (1, 4600)])
      self.ride(8.67, 1.88, [(0, 1600), (.3, 2200), (1, 4900)])
      self.ride(15.2, 17.8, [(0, 1530), (.18, 4500), (.26, 5500),
                (.29, 3700), (.36, 5100), (.43, 5800), (.58, 5600),
                (.68, 3400), (.79, 4700), (.92, 2500), (1, 1150)])
      self.birds(3.8)
      self.birds(33.32)
      self.birds(41.55)
    elif cut == 'dusk':
      self.ride(-.65, 3.2, [(0, 3700), (.7, 5100), (1, 4300)])
      self.ride(2.24, 5.9, [(0, 1450), (1, 1460)])
      self.ride(7.85, 16.65, [(0, 1500), (.19, 3850), (.27, 5100),
                (.32, 4650), (.36, 5450), (.41, 6300), (.58, 5100),
                (.64, 3400), (.75, 4900), (.89, 1900), (1, 1200)])
      self.camp(25.73, 4.24)
    else:
      self.birds(.38)
      self.ride(3.48, 5.86, [(0, 1700), (.5, 5300), (.56, 4100), (1, 4750)])
      self.birds(9.12)
    road = [1.32, 3.82, 5.84, 15.18, 18.39]
    if cut in ('day', 'dusk'):
      self.crickets(len(self.bus) / RATE - 6.2)
    at = 0
    for name, first, duration, *speed in shots:
      stride = speed[0] if speed else 1
      if name == 'cork' and first <= 15.88 < first + duration * stride:
        self.water(at + (15.88 - first) / stride)
      if name == 'pan' and first > 5:
        self.camp(at, duration)
      if name == 'light' and 4 <= first < 8:
        self.birds(at + .43)
      for event in {'point': [2.78, 4.93, 8.86], 'cast': [.81],
                    'verge': road, 'turn': road,
                    'hang': [3.44, 5.39, 6.51], 'pan': [12.9]}.get(name, []):
        if first <= event < first + duration * stride:
          self.string(at + (event - first) / stride, 86, .095, .061, .07)
      at += duration

  def write(self, path):
    t = np.arange(len(self.bus)) / RATE
    audio = self.bus * gate(t, .023, .88)[:, None]
    audio = .84 * np.tanh(audio * 1.55)
    wavfile.write(path, RATE, np.round(32767 * audio).astype('<i2'))
    print(path, len(audio) / RATE, 'seconds')


if __name__ == '__main__':
  parser = argparse.ArgumentParser(description=__doc__)
  parser.add_argument('--work', type=Path,
                      default=BOOK.parents[1] / 'build' / 'adventure')
  parser.add_argument('--cut', choices=['day', 'postcard', 'dusk'])
  args = parser.parse_args()
  args.work.mkdir(exist_ok=True, parents=True)
  for cut, settings in tomllib.loads(BOOK.read_text())['cut'].items():
    if args.cut and cut != args.cut:
      continue
    shots = settings['shots']
    mix = Mix(sum(s[2] for s in shots))
    mix.play(cut)
    mix.effects(cut, shots)
    mix.write(args.work / f'{cut}.wav')
