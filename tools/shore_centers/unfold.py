"""Re-read both sides of a shoreline after each independent proposal."""
from dataclasses import dataclass

import numpy as np
from skimage.graph import route_through_array

from .fields import Center, Shore, branches, reach


def full_field(shape, center):
  result = np.zeros(shape)
  result[center.box] = center.field
  return result


def distance(a, b):
  return np.linalg.norm(np.subtract(a, b), axis=-1)


def neck(shore, cove, cape):
  """The bottleneck closest to the headland on a shortest widest path
  to the largest accessible parent. The opposite bank can be an island.
  """
  source = np.zeros_like(shore.water)
  source[cove.peak] = True
  through = reach(shore.wet, source)
  parent = np.where(through >= cove.escape, shore.wet, 0)
  goal = np.unravel_index(parent.argmax(), parent.shape)
  cost = np.where(shore.wet >= cove.escape, 1., np.inf)
  path, _ = route_through_array(cost, cove.peak, goal, fully_connected=False)
  gates = [p for p in path if shore.wet[p] == cove.escape]
  return min(gates, key=lambda p: distance(p, cape.peak))


def track(previous, candidates):
  """Match by overlap of the two fields, not by the new rank of the peak."""
  best, mass = None, 0
  original = previous.sum()
  for candidate in candidates:
    overlap = np.minimum(previous[candidate.box], candidate.field).sum()
    score = overlap / (original + candidate.field.sum() - overlap)
    if score > mass:
      best, mass = candidate, score
  return best


@dataclass
class Trial:
  extension: float
  shore: Shore
  cove: Center | None
  cape: Center | None
  passage: float
  support: np.ndarray
  reason: str

  @property
  def landing(self):
    return self.shore.points[self.support.argmax()] if not self.reason else None


def trials(original, cove, cape, sigma, floor, steps):
  """Grow the inscribed disk towards the throat. Keep the original lake,
  inspect a family of candidate land masks and never change the cache.
  """
  axis = np.subtract(neck(original, cove, cape), cape.peak)
  axis = axis / np.linalg.norm(axis)
  lattice = np.moveaxis(np.indices(original.water.shape), 0, -1)
  blue = full_field(original.water.shape, cove)
  green = full_field(original.water.shape, cape)
  for extension in steps:
    # Move the disk by two thirds, widen it by one third. The new
    # foreground is a union with land, including the unmodified neck.
    center = cape.peak + axis * (2 * extension / (3 * original.cell_m))
    radius = cape.radius + extension / 3
    mask = original.water & (distance(lattice, center) * original.cell_m >= radius)
    shore = Shore(mask, original.cell_m) if extension else original
    a = track(blue, branches(shore.wet))
    b = track(green, branches(shore.dry, shore.land_base))
    # Continue identity through small steps as a peak moves beyond
    # its original footprint. Never reassign it after annihilation.
    blue.fill(0)
    green.fill(0)
    if a:
      blue[a.box] = a.field
    if b:
      green[b.box] = b.field
    yield evaluate(original, cove, cape, sigma, floor, shore, a, b, extension)


def evaluate(original, cove, cape, sigma, floor, shore, a, b, extension=0):
  """Inspect a matched pair against the original lake's open water."""
  main = np.zeros_like(shore.water)
  main[original.open] = True
  passage = reach(shore.wet, main)[a.peak] if a else 0
  shared = np.zeros(len(shore.points))
  if a and b:
    shared = np.sqrt(shore.support(a, sigma) * shore.support(b, sigma))
  reason = ""
  if not a:
    reason = "Lost cove"
  elif passage == 0:
    reason = "Cut off"
  elif passage < floor:
    reason = "Too narrow"
  elif not b or not a.escape or not b.escape:
    reason = "Lost branch"
  elif not shore.land_base[b.peak]:
    reason = "Island"
  elif shared.max() < 0.1:
    reason = "Lost shared shore"
  elif a.radius < 0.85 * cove.radius:
    reason = "Cove too small"
  elif a.strength < cove.strength or b.strength < cape.strength:
    reason = "Weakened center"
  return Trial(extension, shore, a, b, passage, shared, reason)
