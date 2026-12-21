"""How well a space is held, read from the signed distance to what bounds it.

A center here is a place to stand with room around it (the distance to the
nearest edge) and something to stand among (the share of the horizon that
meets an edge a short way off). The first comes straight from the distance
field. The second marches rays through the same field.
Points are (z, x) in metres on the sketch's own grid.
"""
import math

import numpy as np
from scipy import ndimage as ndi

HOUSE, BARN, TREE = (3.7, 2.7), (6.1, 4.1), 2.6   # half sizes, crown
RAYS = 48
BEARINGS = np.arange(RAYS) * 2 * math.pi / RAYS
OUT = np.stack([np.sin(BEARINGS), np.cos(BEARINGS)], 1)


def box(p, at, turn, half):
  """Signed distance to a building whose long axis lies along `turn`."""
  d = p - np.asarray(at)
  c, s = np.cos(turn), np.sin(turn)
  along = np.abs(d[..., 1] * c + d[..., 0] * s) - half[0]
  across = np.abs(d[..., 0] * c - d[..., 1] * s) - half[1]
  return (np.hypot(np.maximum(along, 0), np.maximum(across, 0)) +
          np.minimum(np.maximum(along, across), 0))


class Edges:
  """The land's own edges (wood, water, steep banks) and what is built."""

  def __init__(self, land, cell):
    self.land, self.cell = land, cell
    self.boxes, self.trees = [], []

  def __call__(self, p):
    p = np.asarray(p, float)
    if p.ndim == 1:
      return self(p[None])[0]
    d = ndi.map_coordinates(self.land, np.moveaxis(p, -1, 0) / self.cell,
                            order=1, mode="nearest")
    for b in self.boxes:
      d = np.minimum(d, box(p, *b))
    for t in self.trees:
      d = np.minimum(d, np.hypot(*np.moveaxis(p - np.asarray(t), -1, 0)) - TREE)
    return d

  def held(self, at, room, extra=None, reach=20.):
    """Which bearings from each point meet an edge within room + reach."""
    at = np.atleast_2d(np.asarray(at, float))
    limit = np.broadcast_to(np.asarray(room, float) + reach, len(at))[:, None]
    run = np.zeros((len(at), RAYS))
    hit = np.zeros_like(run, bool)
    for _ in range(24):
      p = at[:, None] + run[..., None] * OUT
      d = self(p)
      if extra is not None:
        d = np.minimum(d, extra(p))
      hit |= (d < .4) & (run <= limit)
      if (hit | (run > limit)).all():
        break
      run = np.where(hit, run, run + np.maximum(d, .4))
    return hit


def gaps(hit):
  """Runs of open bearings, as (first, length), longest first."""
  if hit.all():
    return []
  if not hit.any():
    return [(0, len(hit))]
  start = int(np.argmax(hit))
  out, n = [], 0
  for i in range(1, len(hit) + 1):
    if not hit[(start + i) % len(hit)]:
      n += 1
    elif n:
      out.append(((start + i - n) % len(hit), n))
      n = 0
  return sorted(out, key=lambda g: -g[1])
