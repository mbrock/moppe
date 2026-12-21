"""Write an unfolded village as the plan moppe/game/village_plan.cc reads.

The reasons stay behind in the sketch. The game needs only what stands
where, in metres on the world's map.
"""
import math

import numpy as np
from scipy import ndimage as ndi

from .village import CELL, HALF, inside
from .whole import box


def disks(mask, least=4.):
  """The largest circles that fit, then the largest in what they leave."""
  left, out = mask.copy(), []
  z, x = np.indices(mask.shape)
  while True:
    d = inside(left)
    at = np.unravel_index(d.argmax(), d.shape)
    if d[at] < least:
      return out
    # Reach a little past the deepest circle, so neighbours overlap.
    r = d[at] + CELL
    out.append((at, r))
    left &= np.hypot(z - at[0], x - at[1]) * CELL > r


def smooth(path, step=4.):
  """A walked line instead of a staircase of cells, ends kept."""
  p = np.asarray(path, float)
  if len(p) > 4:
    q = ndi.gaussian_filter1d(p, 2.2, axis=0, mode="nearest")
    q[0], q[-1] = p[0], p[-1]
    p = q
  run = np.r_[0, np.cumsum(np.hypot(*np.diff(p, axis=0).T))] * CELL
  n = max(2, int(math.ceil(run[-1] / step)) + 1)
  s = np.linspace(0, run[-1], n)
  return np.stack([np.interp(s, run, p[:, i]) for i in (0, 1)], 1)


def front(turn, toward):
  """Square to the long axis, on the side that looks at `toward`."""
  z, x = math.cos(turn), -math.sin(turn)
  return (z, x) if z * toward[0] + x * toward[1] >= 0 else (-z, -x)


class Writer:
  def __init__(self, at, period):
    self.at, self.period, self.lines = at, period, []

  def world(self, p):
    x = (self.at[0] + (p[1] - HALF) * CELL) % self.period
    z = (self.at[1] + (p[0] - HALF) * CELL) % self.period
    return "%.2f %.2f" % (x, z)

  def say(self, *words):
    self.lines.append(" ".join(map(str, words)))

  def way(self, word, path):
    p = smooth(path)
    if len(p) > 1 and np.hypot(*(p[-1] - p[0])) * CELL > 3:
      self.say(word, len(p), *[self.world(q) for q in p])


def write(land, village, at, seed, resolution, period):
  w = Writer(at, period)
  w.say("village-v1", seed, resolution, "%g" % period)
  w.say(repr(float(at[0])), repr(float(at[1])))
  items = village.items
  for f in (t for t in items if t.kind == "field"):
    d = disks(f.mask)
    w.say("field", len(d), *["%s %.1f" % (w.world(c), r) for c, r in d])
  # Everything on a farm turns its front to the yard.
  part = {k: {t.farm: t for t in items if t.kind == k}
          for k in ("barn", "yard", "garden")}
  for h in (t for t in items if t.kind == "house"):
    yard = part["yard"].get(h.farm)
    if yard:
      w.say("clearing", 1, w.world(yard.at), "%.1f" % (yard.room + 3))
    for t in (h, part["barn"].get(h.farm)):
      if t:
        z, x = front(t.turn, np.subtract(yard.at, t.at) if yard else (1, 0))
        w.say(t.kind, w.world(t.at), "%.4f %.4f" % (x, z))
    if g := part["garden"].get(h.farm):
      z, x = np.subtract(h.at, g.at) / math.dist(h.at, g.at)
      w.say("garden", w.world(g.at), "%.4f %.4f" % (x, z))
  # Start past the door step, and stop where an earlier way takes over.
  clear = np.ones(land.h.shape, bool)
  for b in village.edges.boxes:
    clear &= box(village.grid, *b) > 1.2
  laid = np.zeros_like(clear)
  for t in items:
    if t.kind not in ("lane", "water path", "walk"):
      continue
    path = [p for p in t.path if clear[p]]
    for i, p in enumerate(path):
      if i and laid[p]:
        path = path[:i + 1]
        break
    for p in path:
      laid[p] = True
    if len(path) > 1:
      w.way("lane" if t.kind == "lane" else "path", path)
  for t in items:
    if t.kind == "green":
      w.say("green", w.world(t.at), "%.1f" % (t.room + 2))
    elif t.kind == "tree":
      # Planted in different years, so of different heights.
      k = int(t.at[0] * 7 + t.at[1] * 13) % 5
      w.say("tree", w.world(t.at), 9 + k)
    elif t.kind == "bench":
      w.say("bench", w.world(t.at),
            "%.4f %.4f" % (math.cos(t.turn), math.sin(t.turn)))
    elif t.kind == "boat place":
      # The chosen bank first, then its neighbours along the shore. Which of
      # them takes a pier depends on relief too fine for this survey.
      far, i = ndi.distance_transform_edt(land.depth <= .6, return_indices=True)
      bank = (land.to_water <= 2 * CELL) & ~land.water & (far * CELL < 16)
      z, x = np.nonzero(bank)
      run = np.hypot(z - t.at[0], x - t.at[1]) * CELL
      for k in np.argsort(run, kind="stable")[:24]:
        if run[k] < 40:
          p = z[k], x[k]
          w.say("berth", w.world(p), w.world(np.array(i)[(slice(None),) + p]))
  return "\n".join(w.lines) + "\n"
