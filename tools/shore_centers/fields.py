"""Clearance, bottleneck components and their support along one shoreline.

Coordinates are (row, column) in lattice steps. Distances are in metres.
The water mask must have a dry margin. Adjacency is by shared edge.
"""
from dataclasses import dataclass

import numpy as np
from scipy import ndimage as ndi
from scipy.spatial import cKDTree
from skimage.measure import find_contours
from skimage.morphology import reconstruction


CROSS = ndi.generate_binary_structure(2, 1)


def reach(clearance, seeds):
  """Largest path minimum from any seed, zero on unreachable samples."""
  return reconstruction(np.where(seeds, clearance, 0), clearance,
                        footprint=CROSS)


@dataclass
class Center:
  peak: tuple
  radius: float
  escape: float
  box: tuple
  field: np.ndarray

  @property
  def strength(self):
    return self.radius - self.escape


def branches(clearance, base=None, minimum=0.0):
  """Emit every branch above a base reconstruction, largest peak first
  within each subtree. With no pruning their fields sum to clearance.
  """
  if base is None:
    base = np.zeros_like(clearance)
  stack = [(clearance, base, np.zeros(2, dtype=int))]
  while stack:
    d, trunk, origin = stack.pop()
    labels, _ = ndi.label(d > trunk)
    for label, box in enumerate(ndi.find_objects(labels), 1):
      local = np.where(labels[box] == label, d[box], 0)
      seed = np.unravel_index(local.argmax(), local.shape)
      radius = local[seed]
      # The base is constant across this component. If two adjacent
      # samples had different reach, the lower one would be saturated.
      escape = trunk[box][seed]
      if radius - escape < minimum:
        continue
      marker = np.zeros_like(local, bool)
      marker[seed] = True
      filled = reach(local, marker)
      offset = origin + [s.start for s in box]
      region = tuple(slice(a, a + n) for a, n in zip(offset, local.shape))
      yield Center(tuple(offset + seed), radius, escape, region,
                   np.maximum(0, filled - escape))
      stack.append((local, filled, offset))


def rim(shape):
  mask = np.zeros(shape, bool)
  mask[[0, -1], :] = mask[:, [0, -1]] = True
  return mask


@dataclass
class Partition:
  """Store one label per sample, even for arbitrarily nested centers.

  A sample belongs to the branch at its label and all its parents.
  Its own branch contributes D minus its merge level. Each ancestor
  contributes the interval between its child's merge and its own.
  Row 0 ends a chain. Row 1 is the dry continuation from the rim.
  """
  label: np.ndarray
  parent: np.ndarray
  peak: np.ndarray
  merge: np.ndarray
  wet: np.ndarray

  def contributions(self, point, clearance):
    child = self.label[point]
    while child:
      yield child, clearance - self.merge[child]
      clearance = self.merge[child]
      child = self.parent[child]


def partition(shore):
  label = (shore.land_base > 0).astype(np.int32)
  parents, peaks, levels, signs = [0, 0], [(-1, -1)] * 2, [0., 0.], [False] * 2
  for wet, centers in ((True, branches(shore.wet)),
                       (False, branches(shore.dry, shore.land_base))):
    for c in centers:
      # Preorder guarantees that the deepest current owner of this
      # peak is its parent. Siblings have disjoint positive support.
      parents.append(label[c.peak])
      peaks.append(c.peak)
      levels.append(c.escape)
      signs.append(wet)
      label[c.box][c.field > 0] = len(parents) - 1
  return Partition(label, np.asarray(parents), np.asarray(peaks),
                   np.asarray(levels), np.asarray(signs))


def periodic_field(inside, cell_m, origin, shape):
  """Exact distance and one closest point on a toroidal pixel boundary.

  Grow a halo until no unseen edge could be closer. Sparse masks can
  have enormous gaps. In that case index the periodic edges directly
  instead of allocating more than one whole world.
  """
  if cell_m <= 0 or not np.isfinite(cell_m):
    raise ValueError("need a positive finite spacing")
  grid = np.moveaxis(np.indices(shape), 0, -1) + origin
  sign = inside[tuple((grid % inside.shape).transpose(2, 0, 1))]
  margin = 8
  while True:
    whole = any(n + 2 * margin >= m for n, m in zip(shape, inside.shape))
    if whole:
      region = inside
      start = np.zeros(2, dtype=int)
    else:
      start = np.asarray(origin) - margin
      ids = [(a + np.arange(n + 2 * margin)) % m
             for a, n, m in zip(start, shape, inside.shape)]
      region = inside[np.ix_(*ids)]
    # Edge midpoints and elbows suffice for every lattice query.
    down = region != np.roll(region, -1, axis=0)
    right = region != np.roll(region, -1, axis=1)
    if not whole:
      down[-1, :] = right[:, -1] = False
    corners = down | right | np.roll(down, -1, 1) | np.roll(right, -1, 0)
    if not whole:
      corners[-1, :] = corners[:, -1] = False
    points = np.vstack((np.argwhere(down) + [0.5, 0],
                        np.argwhere(right) + [0, 0.5],
                        np.argwhere(corners) + 0.5))
    if len(points):
      index = cKDTree(points, boxsize=inside.shape if whole else None)
      distances, nearest = index.query(grid - start)
      if whole or distances.max() <= margin:
        foot = (points[nearest] + start) % inside.shape
        return np.where(sign, distances, -distances) * cell_m, foot
    elif whole:
      raise ValueError("uniform mask has no boundary")
    margin *= 2


class Shore:
  """One common index for distances and projections from both sides."""

  def __init__(self, water, cell_m):
    if (not water.any() or water[rim(water.shape)].any() or
        not np.isfinite(cell_m) or cell_m <= 0):
      raise ValueError("need water surrounded by land and positive spacing")
    self.water = water
    self.cell_m = cell_m
    self.loops = []
    points = []
    for loop in find_contours(water, 0.5, fully_connected="low"):
      # Marching squares gives ordered edge midpoints. Insert intervening
      # corners too. The closest point from a grid centre to a union of
      # grid edges is always a midpoint or an endpoint.
      mid = loop[:-1]
      corner = (mid + np.roll(mid, -1, axis=0)) / 2
      corner = np.floor(corner) + 0.5
      first = len(points)
      points.extend(np.stack([mid, corner], axis=1).reshape(-1, 2))
      self.loops.append(slice(first, len(points)))
    self.points = np.asarray(points)
    # Half steps make all midpoints and elbows integer sites. A
    # separable Euclidean transform then returns the nearest site in
    # linear time, with the same tie order for every repeated query.
    sites = np.full(tuple(2 * n for n in water.shape), -1, dtype=np.int32)
    sites[tuple((2 * self.points).astype(int).T)] = np.arange(len(points))
    indices = ndi.distance_transform_edt(sites < 0, return_distances=False,
                                         return_indices=True)[:, ::2, ::2]
    self.nearest = sites[tuple(indices)]
    dz, dx = indices
    dz -= 2 * np.arange(water.shape[0])[:, None]
    dx -= 2 * np.arange(water.shape[1])
    dist = np.hypot(dz, dx) * (0.5 * cell_m)
    self.signed = np.where(water, dist, -dist)
    self.wet = np.maximum(0, self.signed)
    self.dry = np.maximum(0, -self.signed)
    self.open = np.unravel_index(self.wet.argmax(), water.shape)
    self.land_base = reach(self.dry, rim(water.shape))

  def support(self, center, sigma_m):
    # On medial axes a single arbitrary footpoint biases a whole
    # straight shore. Share each vote over all its nearest segments.
    local = np.nonzero(center.field)
    samples = np.stack(local, axis=1) + [s.start for s in center.box]
    radius = np.abs(self.signed[center.box][local]) / self.cell_m
    matches = cKDTree(self.points).query_ball_point(samples, radius + 1e-8)
    counts = np.fromiter(map(len, matches), int)
    weights = np.repeat(center.field[local] / counts, counts)
    votes = np.bincount(np.concatenate(matches), weights=weights,
                        minlength=len(self.points))
    for loop in self.loops:
      if votes[loop].any():
        votes[loop] = ndi.gaussian_filter1d(
          votes[loop], 2 * sigma_m / self.cell_m, mode="wrap")
    return votes / max(votes.max(), 1e-12)

  def pairs(self, minimum_m, sigma_m):
    """Match distinct water pockets to attached land bulges. Ignore
    closed ponds, islands and the lake's main basin.
    """
    water = [c for c in branches(self.wet, minimum=minimum_m)
             if c.escape > 0]
    # An island's subsidiary peaks can have a large local merge.
    # Only a positive path minimum to the rim proves attachment.
    land = [c for c in branches(self.dry, self.land_base, minimum_m)
            if self.land_base[c.peak] > 0]
    supports = [(c, self.support(c, sigma_m)) for c in land]
    for cove in water:
      blue = self.support(cove, sigma_m)
      for cape, green in supports:
        shared = np.sqrt(blue * green)
        at = shared.argmax()
        if shared[at] > 0.1:
          yield cove, cape, at, shared[at]
