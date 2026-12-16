"""Instruments and mixing for road-score.py. No samples or sound banks."""

from functools import lru_cache
from pathlib import Path
from tempfile import TemporaryDirectory

import numpy as np
from scipy import ndimage, signal
from scipy.io import wavfile

RATE = 48000
TAU = np.pi * 2


def samples(seconds):
  return round(seconds * RATE)


def clock(seconds, precise=False):
  # Keep oscillator phase accurate to well below the dither floor,
  # even thousands of cycles into a note. Long noise beds stay small.
  dtype = np.float64 if precise else np.float32
  return np.arange(samples(seconds), dtype=dtype) / RATE


def hz(note):
  return 440 * 2 ** ((note - 69) / 12)


def sine(cycles):
  return np.sin(TAU * cycles)


def gate(t, attack=.005, release=.05):
  a = np.minimum(t / attack, (t[-1] - t) / release).clip(0, 1)
  return a * a * (3 - 2 * a)


def band(x, lo, hi):
  sos = signal.butter(2, (lo, hi), 'bandpass', fs=RATE, output='sos')
  return signal.sosfilt(sos.astype(np.float32), x)


def curve(t, *knots):
  return np.interp(t, *zip(*knots)).astype(np.float32)


@lru_cache(maxsize=128)
def table(limit, width):
  # Sum only partials that fit below the guard band at the highest
  # pitch of this note. Width morphs a saw into a rounded pulse.
  spectrum = np.zeros(2049, np.complex64)
  n = np.arange(1, limit + 1)
  pulse = 1 - np.exp(-1j * TAU * width * n) if width else 1
  spectrum[n] = -1j * 2048 * pulse / (n * (1 + (n / 20) ** 2))
  wave = np.fft.irfft(spectrum)
  return np.append(wave, wave[0]).astype(np.float32)


def osc(phase, top_hz, width=0):
  a = table(min(512, int(19000 / top_hz)), width)
  x = (phase - np.floor(phase)) * (len(a) - 1)
  i = np.minimum(x.astype(np.int32), len(a) - 2)
  return a[i] + (a[i + 1] - a[i]) * (x - i).astype(np.float32)


def chunks(audio):
  # Keep the working set of the room and master bounded on long cuts.
  block = RATE * 8
  for i in range(0, len(audio), block):
    yield i, audio[i:i + block]


def loudness(audio):
  # Stereo BS.1770 at 48 kHz. Tally K-weighted energy in 100 ms
  # increments, then gate four overlapping blocks at a time.
  k = [[1.53512486, -2.69169619, 1.19839281, 1, -1.69065929, .73248077],
       [1, -2, 1, 1, -1.99004745, .99007225]]
  count = len(audio) // 4800
  energy = np.zeros(count)
  for ch in audio.T:
    state = np.zeros((2, 2))
    for i, block in chunks(ch[:count * 4800]):
      weighted, state = signal.sosfilt(k, block, zi=state)
      power = np.mean(weighted.reshape(-1, 4800) ** 2, axis=1)
      energy[i // 4800:i // 4800 + len(power)] += power
  blocks = np.convolve(energy, [.25] * 4, 'valid')
  blocks = blocks[blocks > 10 ** ((-70 + .691) / 10)]
  return 10 * np.log10(blocks[blocks > .1 * blocks.mean()].mean()) - .691


def master(audio):
  # Leave a little space around the body of the piano for the
  # overtones of strings, birds and fingers on wood.
  for f, q, amount in ((353, .78, -.17), (1950, .86, .13)):
    b, a = signal.iirpeak(f, q, fs=RATE)
    for channel in audio.T:
      state = np.zeros(2)
      for _, block in chunks(channel):
        filtered, state = signal.lfilter(b, a, block, zi=state)
        block += amount * filtered
  # Keep the stereo image intact on percussion hits. Work in 1 ms
  # windows, look ahead 7 ms, let go gently over the next 90 ms.
  n = len(audio)
  peak = np.empty((n + 47) // 48, np.float32)
  for i, block in chunks(audio):
    mono = np.maximum(abs(block[:, 0]), abs(block[:, 1]))
    levels = np.maximum.reduceat(mono, np.arange(0, len(block), 48))
    peak[i // 48:i // 48 + len(levels)] = levels
  peak = ndimage.maximum_filter1d(peak, 15)
  gain = min(18, 10 ** ((-15.1 - loudness(audio)) / 20))
  duck = 1 - .78 / np.maximum(.78, gain * peak)
  for i in range(1, len(duck)):
    duck[i] = max(duck[i], duck[i - 1] * .989)
  duck = ndimage.uniform_filter1d(duck, 7)
  curve = gain * (1 - duck)
  for i in range(0, n, RATE):
    j = min(n - i, RATE)
    piece = curve[i // 48:i // 48 + 1001]
    g = np.interp(np.arange(j) / 48, np.arange(len(piece)), piece)
    audio[i:i + j] *= g[:, None]


class Studio:
  def __init__(self, seconds, seed):
    self.rng = np.random.default_rng(seed)
    n = samples(seconds)
    self.bus = np.zeros((n, 2), np.float32)
    self.hall = np.zeros(n, np.float32)
    self.echo = np.zeros(n, np.float32)

  def noise(self, t, lo, hi):
    x = band(self.rng.standard_normal(len(t), dtype=np.float32), lo, hi)
    return x / max(.0001, x.std())

  def put(self, at, x, gain, pan=0, room=0, delay=0):
    pos = samples(at)
    a, b = max(0, -pos), min(len(x), len(self.bus) - pos)
    if a >= b:
      return
    region = slice(pos + a, pos + b)
    y = gain * x[a:b]
    if np.ndim(pan):
      pan = pan[a:b]
    self.bus[region, 0] += y * np.sqrt(1 - pan)
    self.bus[region, 1] += y * np.sqrt(1 + pan)
    if room:
      self.hall[region] += y * room
    if delay:
      self.echo[region] += y * delay

  def finish(self, path, beat):
    # Keep the room identical when changing the score or the effects.
    self.rng = np.random.default_rng(977)
    taps = band(self.echo, 510, 5600)
    for k in range(1, 5):
      for i, block in chunks(taps):
        self.put(k * beat * .75 + i / RATE, block, .46 ** k,
                 (-1) ** k * .65, .48)
    del self.echo, taps, block
    # A long dark tail and short high-frequency reflections. Different
    # directions in each ear, without delays on the dry centre.
    t = clock(3.4)
    for ch in range(2):
      ir = sum(g * self.noise(t, lo, hi) * np.exp(-t * 6.91 / rt)
               for g, lo, hi, rt in [(1, 205, 1320, 4.7),
                                     (.76, 1100, 3800, 3.2),
                                     (.37, 3200, 8500, 1.45)])
      ir *= gate(t, .11, .38)
      ir *= .37 / np.linalg.norm(ir)
      for ms in (32, 54, 91):
        ir[samples((ms + self.rng.uniform(-7, 7)) / 1000)] += .12
      for i, block in chunks(self.hall):
        wet = signal.fftconvolve(block, ir)
        dest = self.bus[i:i + len(wet), ch]
        dest += wet[:len(dest)]
    del self.hall, block
    for edge, seconds in ((self.bus, .04), (self.bus[::-1], 1.28)):
      fade = clock(seconds)[:len(edge)] / seconds
      edge[:len(fade)] *= (fade * fade * (3 - 2 * fade))[:, None]
    master(self.bus)
    pcm = np.empty_like(self.bus, dtype='<i2')
    for i, block in chunks(self.bus):
      dither = (self.rng.random(block.shape, dtype=np.float32)
                - self.rng.random(block.shape, dtype=np.float32))
      values = np.rint(32767 * block + dither)
      if np.max(abs(values)) > 32767 or not np.isfinite(values).all():
        raise ValueError('bad audio levels')
      pcm[i:i + len(block)] = values
    # A parallel reel export can keep using the previous full mix
    # until the replacement is complete.
    with TemporaryDirectory(dir=path.parent) as tmp:
      draft = Path(tmp) / path.name
      wavfile.write(draft, RATE, pcm)
      draft.replace(path)
    print(f'{path}  {len(self.bus) / RATE:.3f}s', flush=True)

  def pad(self, at, note, hold, gain, pan, open_up=False):
    # A pair of drifting string oscillators, each with a separate
    # mouth. A bright bow slowly emerges from the rasp of the string.
    t = clock(hold + 1.42, precise=True)
    f = hz(note)
    p = self.rng.uniform(0, 1)
    wobble = .058 * sine(.41 * t + p) + .008 * sine(4.87 * t + p)
    phase = f * t + wobble
    waves = osc(phase * 1.0027 + p, f * 1.01)
    waves += osc(phase * .9975 - p, f * 1.01, .37) * .47
    low = band(waves, 80, 910)
    edge = band(waves, 1250, 4300)
    bow = edge * (.11 + (.68 if open_up else .27) * gate(t, hold, 1.1))
    out = (low + bow) * gate(t, min(hold * .86, 1.75), 1.6)
    self.put(at - .38, out, gain, pan, .63)

  def key(self, at, note, hold, gain, pan=0, bright=False, reverse=False):
    # Piano-like strings. The felt attack, double course and increasing
    # stiffness of the upper partials keep repeated notes distinct.
    t = clock(hold + .64, precise=True)
    f = hz(note) * self.rng.uniform(.9991, 1.0009)
    phase = f * (t - .00012 * np.exp(-32 * t))
    tone = np.zeros_like(t)
    for i, mask in enumerate((1, .52, .26, .12, .19, .09, .04, .028), 1):
      pitch = i * (1 + i * i * .000068)
      if f * pitch * 1.01 > 18000:
        break
      p = phase * pitch
      partial = sine(p)
      if i <= 3:
        partial += .64 * sine(p * 1.0022 + .05)
      fall = .68 + i ** 1.45 * (.31 if bright else .66)
      tone += partial * mask * np.exp(-t * fall)
    felt = .16 * self.noise(t, 230, 1600) + .072 * self.noise(t, 1850, 7800)
    tone += felt * np.exp(-87 * t)
    tone *= gate(t, .004 if bright else .011, .64)
    self.put(at, tone[::-1] if reverse else tone, gain, pan, .50, .40)

  def nylon(self, at, note, hold, gain, pan):
    # A plucked string. The bridge returns each vibration a little
    # darker. Fractional delay keeps the round trip in tune.
    t = clock(hold + .28)
    f = hz(note) * self.rng.uniform(.9991, 1.0009)
    period = RATE / f
    n = int(period)
    frac = period - n
    loop = np.zeros(n + 3)
    loop[0] = 1
    reflection = np.convolve([1 - frac, frac], [.23, .54, .23])
    loop[n - 1:] = -np.exp(-1.73 / f) * reflection
    excitation = np.zeros(len(t))
    excitation[:n] = self.rng.standard_normal(n) * .32
    node = round(n * self.rng.uniform(.16, .29))
    excitation[:node] += .89
    excitation[:n] -= excitation[:n].mean()
    string = signal.lfilter([1], loop, band(excitation, 60, 2300))
    body = (.6 * string + .64 * band(string, 89, 321)
            + .48 * band(string, 298, 1360) + .32 * band(string, 966, 4500))
    x = body * gate(t, .003, .26) / body[:4800].std()
    self.put(at, x, gain * .58, pan, .53, .25)

  def reed(self, at, note, hold, gain, pan):
    # A narrow, singing top line. Approach each note from just below.
    t = clock(hold + .24, precise=True)
    f = hz(note)
    phase = f * (t + .0013 * np.exp(-19 * t))
    phase += .065 * sine(t * 4.81) * (1 - np.exp(-1.6 * t))
    breath = .067 * self.noise(t, f * 1.6, f * 4.8)
    reed = band(osc(phase, f * 1.04, .44), 150, 1760)
    wave = (.62 * reed + .55 * sine(phase * .997) + breath)
    self.put(at, wave * gate(t, min(.11, hold * .45), .28),
             gain, pan, .67, .28)

  def pulse(self, at, note, gain, pan):
    # Two band-limited ramps drifting apart. A little movement of
    # pulse width and filter brightness between attacks.
    t = clock(.86, precise=True)
    f = hz(note)
    p = f * t + .017 * sine(3.2 * t)
    width = .30 + .18 * sine(.83 * t + self.rng.uniform(0, 1))
    wave = osc(p, f * 1.03) - osc(p + width, f * 1.03)
    dark = band(wave, 120, 680)
    open_ = band(wave, 680, 3700) * np.exp(-10 * t)
    out = (dark + .85 * open_) * np.exp(-5 * t) * gate(t, .007, .18)
    self.put(at, out, gain, pan, .26, .64)

  def tine(self, at, note, gain, pan):
    # High, almost percussive arpeggios. The upper tine modes disappear
    # quickly, leaving the fundamental and its slowly beating second.
    t = clock(.51, precise=True)
    f = hz(note)
    p = f * (t - .0003 * np.exp(-100 * t))
    low = sine(p) + .38 * sine(p * 1.996)
    ping = sine(p * 4.07) + .56 * sine(p * 7.36)
    tap = .34 * self.noise(t, 2350, 7100)
    x = low * np.exp(-11 * t) + (.61 * ping + tap) * np.exp(-46 * t)
    self.put(at, x * gate(t, .002), gain, pan, .48, .82)

  def bass(self, at, note, hold, gain):
    t = clock(hold + .15, precise=True)
    p = hz(note) * (t - .0019 * np.exp(-46 * t))
    sub = sine(p) + .44 * sine(p * 2) + .19 * sine(p * 3)
    bass = sub + .14 * sine(p * 5) * np.exp(-6 * t)
    self.put(at, bass * gate(t, .026, .18) * np.exp(-.51 * t), gain)

  def kick(self, at, gain):
    t = clock(.49)
    phase = 52 * t + 2.25 * (1 - np.exp(-44 * t))
    skin = sine(phase) + .28 * sine(2 * phase) + .12 * sine(3 * phase)
    felt = .22 * self.noise(t, 530, 2400) * np.exp(-t * 106)
    self.put(at, (skin + felt) * gate(t, .002) * np.exp(-t * 9), gain)

  def brush(self, at, gain, pan):
    t = clock(.18)
    grain = self.noise(t, 4600, 10400)
    self.put(at - .02, grain * gate(t, .025, .16) ** 2, gain, pan, .15)

  def rim(self, at, gain):
    # A shallow field drum. Bending skin, stick, then a short burst
    # of wire buzz, with each hand in a slightly different position.
    t = clock(.43)
    f = self.rng.uniform(167, 193)
    p = f * (t - .0029 * np.exp(-54 * t))
    rim = sine(p) + .58 * sine(1.71 * p) + .3 * sine(3.83 * p)
    stick = self.noise(t, 1360, 3670) * np.exp(-168 * t)
    self.put(at, (rim * np.exp(-25 * t) + .42 * stick) * gate(t, .001),
             gain * 1.24, .12, .48)
    for d, g, side in [(0, .6, -.32), (.009, .55, .4), (.026, .41, .02)]:
      rasp = self.noise(t, 940, 4700) + .54 * self.noise(t, 5360, 10500)
      wire = .67 + .36 * self.drift(t, 280) + .13 * sine(p)
      self.put(at + d, rasp * wire * np.exp(-19 * t) * gate(t, .002),
               gain * g, side, .44)

  def drift(self, t, rate):
    points = 2 + int(t[-1] * rate)
    values = self.rng.uniform(-1, 1, points)
    return np.interp(t * rate, np.arange(points), values).astype(np.float32)

  def engine(self, t, rpm, bike=False):
    # Four cylinders vs a single. Drive the resonances of the pipe,
    # valves and engine block from the same uneven combustion clock.
    rpm = rpm * (1 + .014 * self.drift(t, 11) + .022 * self.drift(t, 2))
    rate = rpm / (120 if bike else 30)
    phase = np.cumsum(rate, dtype=float) / RATE
    shake = .006 if bike else .014
    phase += shake * self.drift(t, 96) + .009 * sine(phase * .25)
    firing = osc(phase, 1.14 * rate.max(), .116 if bike else .21)
    wobble = .16 if bike else .065
    firing *= 1 + wobble * sine(phase / 2) + .12 * self.drift(t, 51)
    pulse = np.maximum(0, firing)
    pipe = band(firing, 64 if bike else 45, 314 if bike else 192)
    block = band(firing, 320, 1170 if bike else 568)
    rattles = self.noise(t, 730, 2750) * (.28 + .36 * pulse)
    intake = self.noise(t, 118, 550) * (.62 + .64 * pulse)
    exhaust = pipe + intake * (.32 if bike else .23)
    if bike:
      # The intake comes out as the throttle opens. Several orders
      # beating together, and a brighter edge as the revs rise.
      buzz = band(firing, 1030, 2360)
      pipe_note = sine(4 * phase) + .76 * sine(6 * phase + .11)
      pipe_note += .54 * sine(9 * phase + .35) + .33 * sine(13 * phase)
      exhaust += .26 * sine(phase * 2) + .46 * buzz
      exhaust += .45 * pipe_note * np.minimum(1, rpm / 5950)
    valves = block + rattles * (.51 if bike else .42)
    return exhaust, valves

  def caddy(self, at, orbit, brake, stop, leave, angles=()):
    # The opening tracks at ~11 m/s. Pan the engine, exhaust and tyres
    # separately as we pass the left wheel and rise into the chase view.
    t = clock(stop + .63)
    turn = curve(t, *angles) if angles else t / orbit
    speed = curve(t, (brake, 1), (stop - .4, .21), (stop, 0))
    rpm = curve(t, (0, 1820), (.9, 2250), (orbit * .52, 2480),
                (orbit, 2360), (brake, 2270), (stop - .5, 930),
                (stop, 870), (stop + .28, 740), (stop + .56, 430))
    pipe, valves = self.engine(t, rpm)
    motor = curve(turn, (.02, -.09), (.29, -.34), (.55, -.74), (.9, .06))
    tail = curve(turn, (.1, 0), (.29, .10), (.57, .81), (1, .02))
    close = curve(turn, (0, .27), (.31, .75), (.52, 1), (.95, .51))
    load = curve(t, (brake, 1), (brake + .28, .78), (stop, .45))
    envelope = gate(t, .21, .47) * close * load
    self.put(at, pipe * envelope, .076, tail, .22)
    self.put(at, valves * envelope, .055, motor, .16)
    for side in (-1, 1):
      tread = self.noise(t, 390, 1750) + .38 * self.noise(t, 2100, 7160)
      tread *= .67 + .13 * self.drift(t, 17) + .14 * self.drift(t, 3)
      air = self.noise(t, 78, 340)
      air *= .59 + .25 * self.drift(t, 5)
      eddy = curve(turn, (0, .34), (.28, .83), (.53, 1), (.79, .32))
      self.put(at, (tread + air) * gate(t, .44) * speed * eddy,
               .019, side * .62 + .44 * motor, .12)
    # Gravel as the wheels finally bite, the brake and the door latch.
    self.grit(at + stop - 1.32, 1.38, 116, 540, 3230, .014, .18)
    t = clock(.93)
    drag = self.noise(t, 270, 1470) + .42 * self.noise(t, 2700, 6300)
    drag *= .75 + .23 * self.drift(t, 40)
    self.put(at + stop - .82, drag * gate(t, .72, .19), .022, .14, .21)
    self.thunk(at + stop, 72, .067, -.03)
    self.thunk(at + leave, 625, .049, -.36)
    self.thunk(at + leave + .078, 383, .048, -.36)
    self.thunk(at + leave + .67, 87, .139, -.35)
    self.thunk(at + leave + .685, 214, .059, -.35)
    self.thunk(at + leave + .703, 699, .043, -.35)
    self.fabric(at + leave + .12, .59, .018, -.39)

  def bridge(self, at, duration):
    # Each axle rolls over the same joins in the bridge deck. At
    # cruising speed the back wheel follows a quarter second behind.
    for k in range(5):
      pos = at + k * duration / 4
      impact = .079 if k in (0, 4) else .036
      for delay, gain in ((0, 1), (.24, .69)):
        self.thunk(pos + delay, 82, impact * gain, -.16)
        self.thunk(pos + delay + .019, 231, .37 * impact * gain, .24)
    t = clock(duration + .37)
    deck = self.noise(t, 69, 173) + .4 * self.noise(t, 230, 430)
    shake = .67 + .2 * self.drift(t, 28) + .17 * sine(14.24 * t)
    self.put(at, deck * shake * gate(t, .18, .41), .023, -.18, .44)

  def scan(self, at):
    # The circle of light moves out into the trees.
    for side in (-1, 1):
      t = clock(1.42)
      air = self.noise(t, 680, 1920) + .53 * self.noise(t, 2700, 5940)
      out = gate(t, .31, 1.18) * air
      pan = side * curve(t, (0, .04), (.76, .86))
      self.put(at, out, .0096, pan, .62)
    for i, note in enumerate((71, 76, 80, 83)):
      self.tine(at + .103 * i, note, .032, (-1) ** i * i * .24)

  def bike(self, at, duration, rolling, views, join, gain=.049, throttle=None):
    # Keep one firing clock across cuts. Bring the rider close on the
    # reverse angle and let the motor vanish in the final aerial.
    t = clock(duration)
    presence = curve(t, *((s, gain) for s, gain, _ in views))
    pan = curve(t, *((s, side) for s, _, side in views))
    motion = t + 6.38 if rolling else t - join
    if throttle:
      # Match the wide turn to the actual hold, release and new target.
      # The bike coasts down to a quarter of its speed in the grass.
      drag, lift, roll = throttle
      motion = curve(t, (join - 1, -1), (join, 0), (drag, 4.41),
                     (lift, 9.07), (roll, 10.1), (roll + 12, 22.1))
    # A short throttle lift in the bend, then back on as the player
    # drags away from the lane. Times relative to leaving the sign.
    rpm = curve(motion, (0, 2130), (.42, 3310), (1.38, 5560),
                (1.57, 3920), (2.78, 3120), (4.41, 4390), (5.54, 7360),
                (5.71, 4920), (6.68, 6450), (7.62, 7020), (9.07, 6190),
                (10.4, 5800), (12.36, 6990), (13.77, 5370), (15.8, 7050),
                (17.2, 4890), (19.16, 7530), (20.6, 6610))
    if not rolling:
      rpm += 891 * np.exp(-((t - .31) / .16) ** 2)
    if throttle:
      rpm *= curve(motion, (8.94, 1), (9.5, .82), (10.4, .49),
                   (10.93, .77), (12.27, 1))
    pipe, valves = self.engine(t, rpm, True)
    shake = gate(t, .35, .44) * (.79 + .15 * self.drift(t, 2))
    shake *= curve(motion, (-.26, .61), (.57, 1))
    if throttle:
      shake *= curve(motion, (9.07, 1), (9.36, .53), (10.25, .6), (10.68, 1))
      self.grit(at + drag + .51, .92, 83, 960, 5730, .011, -.34)
      self.grit(at + lift + .16, 1.26, 132, 570, 3760, .015, .27)
    for shift in (1.48, 5.61):
      shake *= 1 - .51 * np.exp(-((motion - shift) / .088) ** 2)
    engine = pipe + .87 * valves * np.minimum(1, presence * 1.15)
    self.put(at, engine * shake * presence, gain, pan, .28)
    for side in (-1, 1):
      air = self.noise(t, 86, 540) + .54 * self.noise(t, 460, 2430)
      air *= .65 + .22 * self.drift(t, 6) + .13 * self.drift(t, 1)
      attack = .22 if rolling else max(.4, join + 2.2)
      self.put(at, air * gate(t, attack, .51) * presence, .022, .76 * side)
    if not rolling:
      self.thunk(at, 178, .072, -.32)
      self.grit(at + max(0, join) + .21, .9, 88, 1220, 5500, .015, .19)

  def skis(self, at, length, source):
    t = clock(length)
    # Carve left, right, then lift. Cut the edges away in the air.
    edge = curve(t + source, (1.3, .04), (5, .47), (6.6, .9), (7.2, .4),
                 (8.3, 1), (8.88, .3), (9.5, .93), (10.4, .61),
                 (10.89, .04), (11.4, .04), (11.49, .96), (12.52, .48))
    for side in (-.68, .68):
      ice = self.noise(t, 560, 1790) + .48 * self.noise(t, 2910, 9350)
      ice *= .57 + .27 * self.drift(t, 38)
      powder = self.noise(t, 127, 417) * (.64 + .32 * self.drift(t, 7))
      self.put(at, (ice + powder) * gate(t, .21, .3) * edge, .029, side, .27)

  def thunk(self, at, f, gain, pan):
    t = clock(.32)
    impact = self.noise(t, f * 1.6, min(f * 9, 7400))
    click = .57 * self.noise(t, 1640, 6700)
    modes = sine(f * t) + .4 * sine(f * t * 1.86) + .26 * sine(f * t * 2.67)
    body = modes * np.exp(-t * (19 + f * .059))
    energy = body + (impact + click) * np.exp(-t * 74)
    self.put(at, energy * gate(t, .0013), gain, pan, .27)

  def grit(self, at, length, count, lo, hi, gain, pan):
    # Scattered impacts with a few bright peaks, feathered at the edges.
    for _ in range(count):
      pos = self.rng.random()
      t = clock(self.rng.uniform(.012, .067))
      chip = self.noise(t, lo, hi) * gate(t, .001, t[-1]) ** 2
      level = gain * (.12 + self.rng.random() ** 3) * np.sin(pos * np.pi)
      self.put(at + pos * length, chip, level,
               pan + self.rng.uniform(-.24, .24), .21)

  def fabric(self, at, length, gain, pan):
    t = clock(length)
    swish = self.noise(t, 290, 1390) + .43 * self.noise(t, 2070, 6800)
    swish *= .61 + .22 * self.drift(t, 33) + .18 * self.drift(t, 13)
    self.put(at, swish * gate(t, length * .56, length * .59),
             gain, pan, .23)

  def footsteps(self, at, length, gain=.027):
    for k in range(round(length / .413)):
      start = at + k * .413 + self.rng.uniform(-.031, .031)
      side = .25 * (-1) ** k
      force = gain * self.rng.uniform(.66, 1.04)
      t = clock(.22)
      heel = self.noise(t, 68, 274) * np.exp(-14 * t)
      self.put(start, heel * gate(t, .012), force, side, .27)
      self.fabric(start - .046, .25, force * .63, side)
      self.grit(start - .023, .28, 19, 840, 5810, force * .29, side)

  def tick(self, at, answer=False):
    # A quiet, woody pair of ticks under actual pointer events.
    pitch = 916 if answer else 662
    self.thunk(at, pitch, .034, -.11)
    self.thunk(at + .038, pitch * .642, .017, .21)
    if answer:
      self.tine(at + .023, 83, .029, .11)

  def camp(self, at, length, pan=None, serve=None):
    t = clock(length)
    flame = self.noise(t, 87, 425) * (.8 + .44 * self.drift(t, 7))
    air = self.noise(t, 840, 3920) * (.5 + .31 * self.drift(t, 27))
    sizzle = self.noise(t, 3160, 9840)
    close = np.zeros_like(t)
    if pan is not None:
      if serve is None:
        close = curve(t, (pan - .32, 0), (pan + .22, 1))
        close *= curve(t, (length - .9, 1), (length - .32, 0))
      else:
        # Follow the push down to the frying pan. Cut the sizzle away
        # as we come back up to face level, leaving the wood crackling.
        close = curve(t, (pan, 0), (pan + .26, .37), (pan + 1, 1))
        close *= curve(t, (serve - .28, 1), (serve + .17, 0))
    sizzle *= .19 + close * (.59 + .22 * self.drift(t, 14))
    fire = (flame + air + sizzle) * (.85 + .25 * self.drift(t, 2.8))
    self.put(at, fire * gate(t, .35, .47), .0098, .26, .21)
    # Dense small sputters with isolated louder, lower cracks.
    self.grit(at, length, round(length * 39), 1280, 8720, .016, .21)
    for _ in range(round(length * 3)):
      t = clock(.092)
      hiss = self.noise(t, 720, 5180)
      pop = sine(t * self.rng.uniform(297, 1490)) + .77 * hiss
      x = pop * np.exp(-t * self.rng.uniform(70, 260)) * gate(t, .0006)
      start = at + self.rng.uniform(.05, length)
      self.put(start, x, .024 + .053 * self.rng.random() ** 3,
               self.rng.uniform(-.29, .45), .2)

  def flip(self, at):
    self.fabric(at - .17, .27, .036, .17)
    self.thunk(at, 798, .054, .16)
    self.fabric(at + .4, .44, .047, .04)
    self.grit(at + .51, .42, 63, 1800, 8160, .029, .06)
    self.thunk(at + .54, 314, .046, .12)
    t = clock(.47)
    metal = sine(t * 913) + .58 * sine(t * 1540) + .21 * sine(t * 2710)
    self.put(at + .54, metal * np.exp(-15 * t) * gate(t, .001), .037, .2, .4)

  def water(self, at, gain=1):
    t = clock(.94)
    wash = self.noise(t, 193, 1280)
    hiss = self.noise(t, 1350, 4800) * (.65 + .31 * self.drift(t, 53))
    surge = wash * np.exp(-9 * t) + hiss * np.exp(-4.3 * t)
    self.put(at, surge * gate(t, .067), gain * .049, .12, .45)
    plip = sine(315 * t * (1 + t * 5.2)) * np.exp(-34 * t)
    self.put(at, plip * gate(t, .004), .077 * gain, .06, .35)
    # Rising bubble resonances: large and close first, dainty and apart
    # as droplets fall back. Keep the dispersion in both time and pitch.
    for _ in range(63):
      t = clock(.103)
      pos = self.rng.random()
      f = self.rng.uniform(280, 2060) * (.73 + .59 * pos)
      p = f * t * (1 + self.rng.uniform(1, 4) * t)
      ring = sine(p) * np.exp(-t * (45 + f * .024)) * gate(t, .002)
      level = .047 * gain * self.rng.uniform(.38, 1) * (1 - pos * .74)
      self.put(at + .86 * pos ** 1.35, ring, level,
               self.rng.uniform(-.48, .55), .35)

  def shore(self, at, length, gain=1):
    # Tiny lapping sounds in different places under the still float.
    for k in range(round(length * 1.8)):
      t = clock(self.rng.uniform(.39, 1.29))
      flow = self.noise(t, 470, 1690) + .47 * self.noise(t, 1720, 5460)
      wave = flow * (.57 + .44 * self.drift(t, 23))
      when = at + self.rng.uniform(0, max(0, length - 1.3))
      level = self.rng.uniform(.006, .014) * gain
      self.put(when, wave * gate(t, .21, .71), level,
               self.rng.uniform(-.72, .72), .21)
      if k % 3 == 0:
        self.water(when + .28, .126 * gain)

  def wind(self, at, length, gain):
    t = clock(length)
    for side in (-.87, .87):
      wind = self.noise(t, 87, 510) + .38 * self.noise(t, 480, 2200)
      leaves = self.noise(t, 2100, 5730) * (.41 + .33 * self.drift(t, 9))
      gust = .7 + .28 * self.drift(t, .58) + .13 * self.drift(t, 3)
      self.put(at, (wind + .38 * leaves) * gate(t, 1, 1.6) * gust, gain, side)

  def crickets(self, at, length):
    for side, pitch in ((-.68, 3910), (.77, 4460), (.18, 5350)):
      when = at + self.rng.uniform(0, .71)
      while when < at + length:
        t = clock(self.rng.uniform(.14, .31))
        f = pitch + self.rng.uniform(-65, 65)
        trill = (.5 + .5 * sine(t * self.rng.uniform(19, 32))) ** 2
        wing = sine(t * f + .64 * sine(16 * t)) * trill * gate(t, .053, .1)
        self.put(when, wing, self.rng.uniform(.004, .009), side, .39)
        when += self.rng.uniform(.44, 1.23)

  def birds(self, at, side, scale=1):
    # A rising two-note call, two liquid turns, then a short fall.
    song = [(0, .17, 1930, 2380, 2560), (.2, .22, 2670, 2690, 2490),
            (.54, .12, 2940, 3390, 2160), (.67, .11, 2190, 3370, 2420),
            (.91, .21, 2660, 2470, 1790)]
    if scale < 1:
      song = [(0, .24, 2660, 2190, 2700), (.32, .12, 3480, 3600, 2290),
              (.45, .11, 3600, 3470, 2630), (.64, .3, 2430, 1890, 2100)]
    elif scale > 1:
      song = [(0, .18, 2100, 2600, 2450), (.36, .15, 2140, 2550, 2110),
              (.69, .14, 2150, 2800, 1880)]
    for beat, length, first, middle, last in song:
      t = clock(length * self.rng.uniform(.91, 1.09))
      f = curve(t, (0, first), (length * .5, middle), (length, last))
      f += 49 * sine(24 * t) + 32 * self.drift(t, 27)
      p = np.cumsum(f * scale, dtype=float) / RATE
      call = sine(p) + .13 * sine(2 * p) + .06 * self.noise(t, 1850, 4450)
      self.put(at + beat, call * gate(t, .054, .095),
               self.rng.uniform(.007, .016), side, .73)
