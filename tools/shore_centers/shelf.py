"""Small, reversible grade proposals, evaluated again at finer spacing."""
from copy import copy
from dataclasses import dataclass

import numpy as np
from scipy import ndimage as ndi

from .approach import Bank
from .fields import Shore, branches
from .unfold import Trial, distance, evaluate, full_field, neck, track


@dataclass
class Shelf:
  center: np.ndarray
  radius: float


def raise_bank(height, grid, cell, level, pads):
  """Mirror circular raise_bank pads in terrain/site_earthworks.cc.
  Freeboard and transition are part of the shore-v2 format.
  """
  result = height.copy()
  for pad in pads:
    d = distance(grid, pad.center) * cell - pad.radius
    w = np.clip(1 - d / 8, 0, 1)
    result += np.maximum(0, level + 0.36 - result) * w*w * (3 - 2*w)
  return result


def keeps_neighbors(original, revised, shape, tolerance):
  """Keep substantial branches other than the pair. Require a distinct
  counterpart retaining at least half the old mass and losing at most
  one fine sample of persistence. This is a local design constraint.
  """
  matches = set()
  for c in original:
    before = full_field(shape, c)
    other = track(before, revised)
    if not other or other.peak in matches:
      return False
    mass = np.minimum(before[other.box], other.field).sum()
    if (mass < 0.5 * c.field.sum() or
        other.strength + tolerance < c.strength):
      return False
    matches.add(other.peak)
  return True


def pad_family(first):
  """A thin crescent on the headland and a small lip at the neck.
  Use the tied footpoints on the near bank, never average across a bay.
  """
  shore, cove, cape = first.shore, first.cove, first.cape
  cell = shore.cell_m
  gate = neck(shore, cove, cape)
  axis = np.subtract(gate, cape.peak)
  axis = axis / np.linalg.norm(axis)
  points = shore.points
  feet = points[np.isclose(distance(points, gate) * cell,
                            shore.wet[gate], rtol=1e-8)]
  pivot = feet[distance(feet, cape.peak).argmin()]
  lip = feet[distance(feet, pivot) <= 1.5].mean(axis=0)
  for step in np.arange(0.5, 2.01, 0.125):
    first_pad = Shelf(cape.peak + axis * (step * 2/3),
                      cape.radius + cell * step / 3)
    for radius in (0, 0.6, 0.8, 1.0):
      pads = [first_pad]
      if radius:
        pads.append(Shelf(lip, radius * cell))
      yield pads


class Site:
  """One resolution of the same bounded lake. Interpolate the bed
  through its waterline, keeping other lakes and drainage out.
  """

  def __init__(self, survey, first, factor):
    self.scale = factor
    original = first.shore
    self.level = survey.sample(survey.water, first.cove.peak)
    self.cell = survey.cell
    self.pitch = self.cell / factor
    self.indices = np.ix_(*[(a + np.arange(n)) % m
                            for a, n, m in zip(survey.origin,
                                               original.water.shape,
                                               survey.shape)])
    shape = tuple(factor * (n - 1) + 1 for n in original.water.shape)
    coords = np.indices(shape, dtype=float) / factor
    self.grid = np.moveaxis(coords, 0, -1)

    def sample(field):
      return ndi.map_coordinates(field, coords, order=1)

    def template(center):
      return sample(full_field(original.water.shape, center))

    self.height = sample(survey.height[self.indices])
    self.blue, self.green = template(first.cove), template(first.cape)
    wet = sample(original.water.astype(float)) > 0
    wet &= self.height < self.level
    lake = ndi.label(wet)[0]
    anchor = lake[tuple(np.multiply(original.open, factor))]
    if not anchor:
      raise ValueError("the open lake has dried up")
    self.shore = Shore(lake == anchor, self.pitch)
    self.cove, self.cape = self.match(self.shore)
    if not self.cove or not self.cape:
      raise ValueError("the pair disappears at finer spacing")

  def match(self, shore):
    return (track(self.blue, branches(shore.wet)),
            track(self.green, branches(shore.dry, shore.land_base)))

  def grade(self, pads):
    return raise_bank(self.height, self.grid, self.cell, self.level, pads)

  def measure(self, height):
    lift = height - self.height
    return dict(fill_m3=float(lift.sum() * self.pitch**2),
                rise_m=float(lift.max()), samples=self.scale)

  def read(self, height, sigma, floor):
    shore = Shore(self.shore.water & (height < self.level), self.pitch)
    water, land = self.match(shore)
    return evaluate(self.shore, self.cove, self.cape, sigma, floor,
                    shore, water, land)

  def gains(self, t):
    return (t.cove.strength - self.cove.strength,
            t.cape.strength - self.cape.strength)

  def preserved(self, trial):
    a, b = self.shore, trial.shore
    for before, after, target, paired in (
        (branches(a.wet, minimum=self.cell),
         branches(b.wet), self.cove, trial.cove),
        (branches(a.dry, a.land_base, self.cell),
         branches(b.dry, b.land_base), self.cape, trial.cape)):
      former = (c for c in before if c.peak != target.peak)
      others = [c for c in after if c.peak != paired.peak]
      if not keeps_neighbors(former, others, a.water.shape, self.pitch):
        return False
    return True


@dataclass
class Check:
  site: Site
  trial: Trial
  cost: dict

  def measurements(self):
    water, land = self.site.gains(self.trial)
    return dict(self.cost, cove_gain_m=water, headland_gain_m=land,
                cove_m=self.site.cove.strength,
                headland_m=self.site.cape.strength,
                passage_m=self.trial.passage)


def differentiate(survey, first, sigma, floor):
  """Find the least coarse fill in this family that passes every guard.
  Re-discover the landing, access and outlook after the change.
  """
  if first.reason:
    raise ValueError(first.reason)
  if first.shore.water.size * 16 > 2_500_000:
    raise ValueError("lake too large for the fourfold shelf check")
  base = Site(survey, first, 1)
  candidates = []
  other = (survey.water[base.indices] > base.height) & ~base.shore.water
  for pads in pad_family(first):
    if any(p.radius > 1000 or
           p.radius + 8 >= base.cell * np.min(np.minimum(
             p.center, np.subtract(base.height.shape, p.center) - 1))
           for p in pads):
      continue
    height = base.grade(pads)
    if np.any(other & (height > base.height)):
      continue
    cost = base.measure(height)
    if cost["rise_m"] <= 2.5:
      candidates.append((cost["fill_m3"], pads))
  minimum = 0.2 * survey.cell
  factors = (1, 2, 4)
  if first.shore.water.size * 64 <= 2_500_000:
    factors += (8,)
  sites = [base]
  for _, pads in sorted(candidates, key=lambda p: p[0]):
    checks = []
    for i, factor in enumerate(factors):
      if len(sites) == i:
        sites.append(Site(survey, first, factor))
      site = sites[i]
      height = site.grade(pads)
      check = site.measure(height)
      if check["rise_m"] > 2.5:
        break
      trial = site.read(height, sigma, floor)
      if (trial.reason or min(site.gains(trial)) < minimum or
          trial.cove.radius < 0.95 * site.cove.radius or
          not site.preserved(trial)):
        break
      checks.append(Check(site, trial, check))
    else:
      coarse = checks[0].trial
      changed = copy(survey)
      changed.height = survey.height.copy()
      changed.height[base.indices] = base.grade(pads)

      def profile(points):
        # A long approach can leave the lake window, or cross a seam.
        height = ndi.map_coordinates(survey.height, (points + survey.origin).T,
                                     order=1, mode="grid-wrap")
        return raise_bank(height, points, survey.cell, base.level, pads)

      try:
        bank = Bank(changed, coarse, profile)
        access = bank.approach(coarse)
      except ValueError:
        continue
      return changed, pads, checks, access
  raise ValueError("no shallow joint gain with access at all tested spacings")
