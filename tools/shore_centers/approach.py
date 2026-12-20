"""Find a walkable approach to a shared bank."""
from dataclasses import dataclass

import numpy as np
from scipy import ndimage as ndi
from skimage.graph import MCP_Geometric

from .fields import Center, branches, periodic_field, reach, rim
from .unfold import distance


def shared_bank(trial):
  """From the common maximum out to half height on this one arc.
  Never jump to an unrelated bank across the water.
  """
  votes = trial.support
  best = votes.argmax()
  loop = next(r for r in trial.shore.loops if r.start <= best < r.stop)
  n = loop.stop - loop.start
  eligible = {best}
  for step in (1, -1):
    for i in range(1, n):
      j = loop.start + (best - loop.start + i * step) % n
      if j in eligible or votes[j] < votes[best] / 2:
        break
      eligible.add(j)
  for j in sorted(eligible, key=lambda i: (-votes[i], i)):
    yield trial.shore.points[j]


@dataclass
class Approach:
  landing: np.ndarray
  bench: np.ndarray
  facing: np.ndarray
  path: np.ndarray
  level: float
  glade: Center | None
  # The forest was read in a separate window. Express both peaks
  # in lake coordinates before exporting the plan.
  glade_peak: np.ndarray | None
  cove_peak: tuple


class Bank:
  """Read the surrounding forest, trails, ground and water once per arc."""

  def __init__(self, survey, trial, bed=None):
    self.survey = survey
    cell = survey.cell
    self.level = survey.sample(survey.water, trial.cove.peak)
    trees, trail = survey.read("readings", "forest_cover", "trail_influence")
    # A trail can lie just outside the first window, or across the
    # water. Expand only if dry ground near the site reaches the rim
    # without meeting a trail. Never count the same ground twice.
    half = min(128, (min(survey.shape) - 1) // 2)
    limit = min(256, (min(survey.shape) - 1) // 2)
    while True:
      self.start = np.rint(trial.landing).astype(int) - half
      origin = self.start + survey.origin
      ix = np.ix_(*[(np.arange(2 * half + 1) + a) % n
                    for a, n in zip(origin, survey.shape)])
      self.h = survey.height[ix]
      self.water = survey.water[ix]
      self.grade = np.hypot(*np.gradient(self.h, cell))
      self.dry = self.water <= self.h
      walkable = self.dry & (self.grade <= 0.4)
      self.trail = (trail[ix] >= 0.35) & walkable
      self.lattice = np.moveaxis(np.indices(self.h.shape), 0, -1) + self.start
      if half == limit:
        break
      near = distance(self.lattice, trial.landing) * cell <= 80
      reached = ndi.binary_propagation(walkable & near, mask=walkable)
      if (self.trail & reached).any() or not reached[rim(reached.shape)].any():
        break
      half = limit
    self.trees = trees[ix]
    # A proposed bank can have features narrower than a map cell.
    # Apply its profile to the interpolated bed, as the game does.
    self.bed = bed if bed is not None else self.sample

    # A gap between stands can be open water. Intersect the open side
    # of the trees with dry land before looking for positive space.
    dry = survey.water <= survey.height
    self.forest, self.foot = periodic_field((trees >= 0.35) & dry, cell,
                                             origin, self.h.shape)
    land, _ = periodic_field(dry, cell, origin, self.h.shape)
    self.open = np.maximum(0, np.minimum(-self.forest, land))
    self.glades = list(self.centers(self.open))
    self.stands = list(self.centers(np.maximum(self.forest, 0)))
    # Penalize shortcuts through the middle of a glade. A path can
    # follow its edge and leave a continuous patch of open ground.
    self.cost = 1 + 16 * self.grade ** 2 + 1.5 * self.trees
    for glade in self.glades:
      self.cost[glade.box] += np.minimum(1, glade.field / cell)
    self.cost[~walkable] = np.inf

  def sample(self, points):
    return ndi.map_coordinates(self.h, (points - self.start).T, order=1)

  def wet_steps(self, path):
    # A segment crossing a wet corner can have two perfectly dry ends.
    if len(path) < 2:
      return np.empty(0, bool)
    points = np.linspace(path[:-1], path[1:], 12).reshape(-1, 2)
    sheet = ndi.map_coordinates(self.water, (points - self.start).T, order=1)
    wet = self.bed(points) - sheet < -0.001
    return wet.reshape(12, -1).any(axis=0)

  def round_path(self, path):
    """Keep dry corners when an attempted shortcut crosses water."""
    if len(path) < 3:
      return path
    for _ in range(2):
      smooth = path.copy()
      smooth[1:-1] = (path[:-2] + 2 * path[1:-1] + path[2:]) / 4
      # Restoring a corner can also affect the next segment. Fall
      # back to the last dry line if a repair would cascade too far.
      for _ in range(4):
        wet = self.wet_steps(smooth)
        if not wet.any():
          path = smooth
          break
        revert = np.r_[False, wet] | np.r_[wet, False]
        smooth[revert] = path[revert]
    return path

  def centers(self, d):
    # The rim is the continuation of the larger world. Do not invent
    # a glade or copse where this survey window happens to end.
    base = reach(d, rim(d.shape))
    for c in branches(d, base, 0.25 * self.survey.cell):
      if c.radius >= 1.5 * self.survey.cell:
        yield c

  def glade_by(self, landing):
    best, score = None, 0
    for c in self.glades:
      gap = distance(self.start + c.peak, landing) * self.survey.cell - c.radius
      if gap <= 80 and c.strength / (1 + (gap / c.radius)**2) > score:
        best, score = c, c.strength / (1 + (gap / c.radius)**2)
    return best

  def approach(self, trial):
    if trial.extension or trial.reason:
      raise ValueError("placement requires an accessible unedited bank")
    if not self.trail.any():
      raise ValueError("no dry trail in this survey")
    # Flood out from all existing trails. If the peak of shared
    # support is too steep, look along the same bank before giving up.
    solver = MCP_Geometric(self.cost, fully_connected=False)
    costs, _ = solver.find_costs(np.argwhere(self.trail))
    cell = self.survey.cell
    # Only the seat needs freeboard above this lake. An approach can
    # start on a perfectly dry lower slope below the outlet.
    ordinary = ((self.h > self.level + 0.35) & (self.grade <= 0.13)
                & np.isfinite(costs))
    reason = "no reachable gentle bank along the shared shore"
    for landing in shared_bank(trial):
      shore_m = distance(self.lattice, landing) * cell
      usable = ordinary & (shore_m <= 80) & (shore_m >= 3)
      if not usable.any():
        continue
      glade = self.glade_by(landing)
      # Prefer the fringe of open space, with a view over the landing.
      score = (shore_m + 0.45 * np.abs(self.forest + 10) +
               100 * self.grade + 10 * self.trees)
      if glade:
        d = distance(self.lattice, self.start + glade.peak) * cell
        score += 0.25 * np.abs(d - glade.radius)
      seat = np.unravel_index(np.where(usable, score, np.inf).argmin(),
                              self.h.shape)
      path = np.asarray(solver.traceback(seat)) + self.start
      try:
        return self.fit(trial.cove, landing, path, glade)
      except ValueError as error:
        reason = str(error)
    raise ValueError(reason)

  def outlook(self, cove, bench, pier):
    """Aim across the visible part of the cove. Keep the end of the
    walk in the foreground even if open water lies off to one side.
    """
    cell = self.survey.cell
    eye = self.bed(bench[None])[0] + 1.15
    angles = np.deg2rad(np.arange(-85, 86))
    right = np.array([pier[1], -pier[0]])
    rays = np.outer(np.cos(angles), pier) + np.outer(np.sin(angles), right)
    span = min(96, distance(cove.peak, bench) + 2 * cove.radius / cell)
    r = np.linspace(0.1, span, 256)
    grid = bench + rays[:, None, :] * r[None, :, None]
    h = self.bed(grid.reshape(-1, 2)).reshape(grid.shape[:2])
    horizon = np.maximum.accumulate((h - eye) / r, axis=1)
    visible = horizon < (self.level - eye) / r
    local = grid - [s.start for s in cove.box]
    strength = ndi.map_coordinates(cove.field, np.moveaxis(local, -1, 0), order=1)
    # Forest cover is a statistical screen. It cannot tell us the
    # exact location of an individual trunk.
    trees = ndi.map_coordinates(self.trees, np.moveaxis(grid - self.start, -1, 0),
                                order=1)
    cover = np.cumsum(trees, axis=1) * ((r[1] - r[0]) * cell / 20)
    support = (strength * visible * np.exp(-cover)).sum(axis=1)
    if support.sum() <= 0:
      raise ValueError("the seat cannot see the cove")
    toward = support @ rays
    angle = np.arctan2(toward @ right, toward @ pier)
    angle = np.clip(angle, -np.pi/6, np.pi/6)
    return pier * np.cos(angle) + right * np.sin(angle)

  def fit(self, cove, landing, path, glade):
    """Round the tread on dry ground, set the seat outside the turn
    and refine the shoreline against the interpolated elevation.
    """
    survey = self.survey
    level = self.level
    facing = landing - path[-1]
    span = np.linalg.norm(facing)
    if span * survey.cell < 0.01:
      raise ValueError("the approach needs a direction toward the shore")
    facing = facing / span
    beside = np.array([facing[1], -facing[0]])
    path = self.round_path(path.astype(float))
    if len(path) > 1 and np.dot(path[-2] - path[-1], beside) > 0:
      beside *= -1
    bench = path[-1] + beside * (2.6 / survey.cell)
    if self.bed(bench[None])[0] <= level + 0.2:
      raise ValueError("the bench would sit in the wash")
    view = landing + np.arange(0, 3.1, 0.05)[:, None] * facing
    wet = np.flatnonzero(self.bed(view) < level)
    if not len(wet):
      raise ValueError("no water ahead of the seat")
    line = np.linspace(path[-1], view[wet[0]], 256)
    profile = self.bed(line)
    dry_end = line[max(0, np.argmax(profile <= level + 0.18) - 1)]
    # Soften the last turn over a few metres. Keep it tangent to
    # both the approach and the view, and clear of the bench legs.
    if len(path) > 1:
      corner = path[-1]
      towards = path[-2] - corner
      step_m = survey.cell * np.linalg.norm(towards)
      incoming = corner + towards * min(0.45, 4 / step_m)
      outgoing = corner + 0.35 * (dry_end - corner)
      t = np.linspace(0, 1, 6)[:, None]
      bend = ((1 - t)**2 * incoming + 2*t*(1 - t) * corner + t*t * outgoing)
      path = np.vstack((path[:-1], bend))
    path = np.vstack((path, dry_end))
    run = np.linalg.norm(np.diff(path, axis=0), axis=1) * survey.cell
    if len(path) > 2048 or run.min() < 0.02 or run.max() > 99.99:
      raise ValueError("the approach does not fit the game path limits")
    if self.wet_steps(path).any():
      raise ValueError("the approach crosses water")
    gaze = self.outlook(cove, bench, facing)
    peak = self.start + glade.peak if glade else None
    return Approach(landing, bench, gaze, path, float(level), glade,
                    peak, cove.peak)
