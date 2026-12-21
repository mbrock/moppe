"""Unfold one village from the ground around a stop on the road.

Every step reads the fields left by the steps before it, places one thing
and then asks why: drop each reason in turn and see how far it moves.
x runs east, z runs south, as on the game's map.
"""
from dataclasses import dataclass, field as dfield
import math
import numpy as np
from scipy import ndimage as ndi
from skimage.graph import MCP_Geometric
from shore_centers.fields import branches

CELL, HALF = 2.5, 120          # 600 m of ground
WIND = np.array([-1., .41]); WIND /= np.linalg.norm(WIND)  # toward WSW

def inside(mask):
  """Distance into a mask, metres."""
  return ndi.distance_transform_edt(np.pad(mask, 1))[1:-1, 1:-1] * CELL

def away(mask):
  if not mask.any():
    return np.full(mask.shape, 1e4)
  return ndi.distance_transform_edt(~mask) * CELL

def near(d, reach):
  return 1 / (1 + (d / reach) ** 2)

@dataclass
class Item:
  kind: str
  at: tuple = None              # row, column
  turn: float = 0.              # long axis, radians from east to south
  path: list = None
  why: list = dfield(default_factory=list)
  note: str = ""
  farm: int = -1
  mask: np.ndarray = None

class Land:
  def __init__(self, survey, ways, at, wood=1., rise=0., wind=WIND):
    self.wind = np.asarray(wind)
    self.cell, n = CELL, 2 * HALF + 1
    axis = (np.arange(n) - HALF) * CELL
    X, Z = np.meshgrid(at[0] + axis, at[1] + axis)
    def q(g):
      return ndi.map_coordinates(g, [Z / survey.cell, X / survey.cell],
                                 order=1, mode="grid-wrap")
    forest, wet = survey.read("readings", "forest_cover", "soil_wetness")
    soil, = survey.read("surface", "sediment_thickness")
    self.h, sheet = q(survey.height), q(survey.water)
    self.forest, self.wetness = q(forest) * wood, q(wet)
    self.soil = q(soil)
    self.water = sheet > self.h + .02
    if rise and self.water.any():
      # On dry ground the cache stores the ground's own height, so spread
      # the raised level from the nearest real water, and only where it
      # connects.
      i = ndi.distance_transform_edt(~self.water, return_distances=False,
                                     return_indices=True)
      level = sheet[tuple(i)] + rise
      self.water = ndi.binary_propagation(self.water, mask=level > self.h + .02)
      sheet = np.where(self.water, level, self.h)
    self.depth = np.maximum(0, sheet - self.h)
    # Height above the closest water, from the closest point on it.
    if self.water.any():
      i = ndi.distance_transform_edt(~self.water, return_distances=False,
                                     return_indices=True)
      self.free = self.h - sheet[tuple(i)]
    else:
      self.free = np.full_like(self.h, 9.)
    self.to_water = away(self.water)
    gz, gx = np.gradient(ndi.gaussian_filter(self.h, 2), CELL)
    self.gx, self.gz, self.slope = gx, gz, np.hypot(gx, gz)
    self.road = np.zeros((n, n), bool)
    self.track = np.zeros((n, n), bool)
    self.lines = []
    period = survey.cell * survey.shape[0]
    for w in ways:
      p = w["pts"] - np.asarray(at)
      p = p - np.round(p[0] / period) * period
      if (np.abs(p).max(1) < HALF * CELL * 1.2).any():
        self.lines.append((w["tier"], p))
        into = self.road if w["tier"] in ("Highway", "CountryRoad") else self.track
        for a, b in zip(p[:-1], p[1:]):
          m = max(2, int(np.hypot(*(b - a)) / CELL * 2))
          s = np.rint(np.linspace(a, b, m) / CELL).astype(int) + HALF
          ok = ((s >= 0) & (s < n)).all(1)
          into[s[ok, 1], s[ok, 0]] = True
    self.to_road = away(self.road if self.road.any() else self.track)
    # The best hill or wood within 120 m upwind, as an angle.
    lift = np.zeros_like(self.h)
    for d in range(10, 121, 10):
      s = ndi.shift(self.h + 11 * self.forest,
                    -wind[::-1] * d / CELL, order=1, mode="nearest")
      lift = np.maximum(lift, (s - self.h) / d)
    self.shelter = np.clip(lift / .25, 0, 1)
    shade = np.zeros_like(self.h)
    for d in range(10, 81, 10):
      s = ndi.shift(self.h + 11 * self.forest, [-d / CELL, 0], order=1,
                    mode="nearest")
      shade = np.maximum(shade, (s - self.h) / d)
    self.sun = np.clip(.75 - 3 * self.gz - 1.2 * shade, .05, 1)
    z, x = np.indices((n, n)) - HALF
    self.stop = np.hypot(z, x) * CELL

class Village:
  def __init__(self, land):
    self.l, self.items = land, []
    n = land.h.shape
    self.field = np.zeros(n, bool)
    self.keep = np.zeros(n, bool)   # ground already spoken for
    self.wear = np.zeros(n)
    self.ways = np.zeros(n, bool)
    self.homes = []
    self.refused = ""

  def settle(self, kind, where, reasons, farm=-1, floor=0.):
    """The best remaining ground, and which reasons decide it."""
    if not where.any():
      return None
    names = list(reasons)
    logs = np.array([np.log(np.maximum(reasons[k], 1e-4)) for k in names])
    def pick(use):
      s = np.where(where, logs[use].sum(0), -np.inf)
      return np.unravel_index(s.argmax(), s.shape)
    at = pick(np.arange(len(names)))
    self.score = math.exp(logs[(slice(None),) + at].mean())
    if self.score < floor:
      return None
    why = []
    for i, k in enumerate(names):
      other = pick(np.arange(len(names)) != i)
      why.append((k, math.dist(at, other) * CELL))
    why.sort(key=lambda w: -w[1])
    item = Item(kind, tuple(map(int, at)), why=why, farm=farm)
    self.items.append(item)
    return item

  def claim(self, at, radius):
    z, x = np.indices(self.keep.shape)
    self.keep |= np.hypot(z - at[0], x - at[1]) * CELL < radius

  def route(self, start, goals):
    """Walk where others have walked, round the crop, over dry ground."""
    l, cost = self.l, self.cost()
    if not np.isfinite(cost[start]) or not (goals & ~l.water).any():
      return None
    m = MCP_Geometric(cost)
    total, _ = m.find_costs([start])
    g = np.where(goals & ~l.water, total, np.inf)
    end = np.unravel_index(g.argmin(), g.shape)
    if not np.isfinite(g[end]):
      return None
    return m.traceback(end)

  def cost(self):
    l = self.l
    cost = 1 + 30 * l.slope ** 2 + 1.2 * l.forest + 2 * (l.wetness > .75)
    cost = cost + 7 * (inside(self.field) > 4)
    cost = np.where(self.ways | l.track | l.road, .45, cost)
    # The world's own roads carry their bridges with them.
    cost = np.where(l.water & ~l.road & ~l.track, np.inf, cost)
    return cost

  def tread(self, kind, start, goals, farm=-1, note=""):
    path = self.route(start, goals)
    if not path or len(path) < 2:
      return None
    fresh = [p for p in path if not self.ways[p]]
    for p in path:
      self.ways[p] = True
      self.wear[p] += 1
    item = Item(kind, path=path, farm=farm, note=note)
    item.fresh = len(fresh) / len(path)
    self.items.append(item)
    return item

  def clear_fields(self):
    """Every pocket of deep, dry, level soil within a short walk."""
    l = self.l
    good = (~l.water & (l.free > .5) & (l.slope < .12) & (l.wetness < .66) &
            (l.soil > .22) & (l.to_road > 9) & (l.stop < 240))
    d = inside(good)
    taken, self.pockets = np.zeros_like(good), []
    for c in sorted(branches(d, minimum=CELL), key=lambda c: -c.radius):
      if c.radius < 15 or taken[c.peak]:
        continue
      # The ground a disk can reach from the deepest point without
      # squeezing through a gap: no corner too tight to turn a plough.
      r = max(10, .55 * c.radius)
      lab, _ = ndi.label((d >= r) & ~taken)
      if not lab[c.peak]:
        continue
      f = (away(lab == lab[c.peak]) < r) & good & (away(taken) > 7)
      ha = f.sum() * CELL ** 2 / 1e4
      if ha < .3:
        continue
      taken |= f
      room = max(1, int(round(ha / 1.2)))
      self.pockets.append([f, room, ha])
      self.items.append(Item("field", tuple(map(int, c.peak)), mask=f,
        note="%.1f ha, room for a circle %.0f m across" % (ha, 2 * c.radius)))
    self.field = taken
    self.ha = sum(p[2] for p in self.pockets)
    self.want = min(7, sum(p[1] for p in self.pockets))
    if not self.pockets:
      self.refused = "no pocket of dry, level soil big enough to plough"
    return bool(self.pockets)

  def farm(self, i):
    l = self.l
    out = away(self.field)
    open_ = np.zeros_like(self.field)
    for f, room, _ in self.pockets:
      if room > 0:
        open_ |= f
    mine = away(open_)
    dry = (~l.water & (l.free > 1.0) & (l.slope < .17) & (l.to_water > 12) &
           (l.to_road > 14) & ~self.keep & (out > 9) & (inside(~self.ways) > 6))
    dry &= ndi.binary_erosion(np.ones_like(dry), iterations=8)
    # A farm that cannot be reached from the road is no farm.
    road = l.road if l.road.any() else l.track
    walk, _ = MCP_Geometric(self.cost()).find_costs(
      list(zip(*np.nonzero(road & (l.stop < 280)))))
    dry &= np.isfinite(walk) & (walk * CELL < 700)
    reasons = {
      "a field nobody works yet": near(np.maximum(0, mine - 12), 25),
      "ground too thin to plough": near(np.maximum(0, l.soil - .2), .8),
      "water close by": near(l.to_water, 130),
      "shelter from the west": .3 + .7 * l.shelter,
      "sun": l.sun,
      "level footing": near(l.slope, .07),
      "dry feet": np.clip(l.free / 3, .1, 1) * np.clip(1.4 - l.wetness, .1, 1),
      "the road": near(l.to_road, 140)}
    if self.homes:
      others = np.min([np.hypot(*(np.indices(dry.shape) -
                 np.array(h)[:, None, None])) * CELL for h in self.homes], 0)
      reasons["the neighbours"] = near(np.maximum(0, others - 45), 45)
      dry &= others > 42
    first = not self.homes
    house = self.settle("house", dry, reasons, i, 0 if first else .42)
    if not house:
      self.refused = ("farm %d found no ground good enough" % (i + 1))
      return False
    gx, gz = l.gx[house.at], l.gz[house.at]
    if l.slope[house.at] > .035:
      house.turn = math.atan2(gx, -gz)   # along the contour
      house.note = "lies along the slope"
    else:
      _, ix = ndi.distance_transform_edt(~self.field, return_indices=True)
      to = np.array(ix)[(slice(None),) + house.at] - house.at
      house.turn = math.atan2(to[0], to[1]) + math.pi / 2
      house.note = "faces the field"
    self.homes.append(house.at)
    works = min((p for p in self.pockets if p[1] > 0),
                key=lambda p: away(p[0])[house.at])
    works[1] -= 1
    # The barn. House, barn and slope hold the yard between them.
    z, x = (np.indices(dry.shape) - np.array(house.at)[:, None, None]) * CELL
    r = np.hypot(z, x) + 1e-6
    ring = (r > 17) & (r < 31) & ~l.water & (l.free > .6) & (out > 5) & \
           (l.to_road > 12) & ~self.keep & (l.slope < .2)
    lee = -(x * l.wind[0] + z * l.wind[1]) / r
    fall = (l.h[house.at] - l.h) / r
    barn = self.settle("barn", ring, {
      "smell and sparks blow away from the house": .55 + .45 * lee,
      "muck runs downhill, away from the house": np.clip(.5 + 5 * fall, .05, 1),
      "hay comes straight off the field": near(np.maximum(0, out - 6), 14),
      "the yard keeps its sun": np.clip(.65 - .35 * z / r, .1, 1)}, i)
    if barn:
      barn.turn = math.atan2(barn.at[0] - house.at[0],
                             barn.at[1] - house.at[1]) + math.pi / 2
      self.claim(barn.at, 13)
    self.claim(house.at, 16)
    self.tread("lane", house.at, road | (self.ways if i else road), i,
               "out to the road")
    if l.water.any() and l.to_water[house.at] < 260:
      shore = (l.to_water <= 2 * CELL) & ~l.water
      self.tread("water path", house.at, shore, i, "down to the water")
    elif not any(t.kind == "well" for t in self.items):
      self.settle("well", (r > 12) & (r < 70) & ~self.keep & ~self.field, {
        "wet ground below": np.clip(l.wetness, .05, 1),
        "a low place": np.clip(.6 + 6 * fall, .05, 1),
        "a short carry": near(r, 30)}, i)
    return True

  def green(self):
    """Trips between neighbours wear the ways. The busiest fork is kept open."""
    if len(self.homes) < 2:
      return
    l, trips = self.l, 0
    for i, a in enumerate(self.homes):
      for b in self.homes[i + 1:]:
        goal = np.zeros_like(self.ways); goal[b] = True
        for p in self.route(a, goal) or []:
          self.wear[p] += 1; self.ways[p] = True
        trips += 1
    self.items.append(Item("wear", note="%d walks between neighbours" % trips))
    walk = ndi.gaussian_filter(self.wear, 2)
    built = np.zeros_like(self.ways)
    for t in self.items:
      if t.kind in ("house", "barn"):
        built[t.at] = True
    ok = (away(built) > 15) & ~l.water & ~self.field & (l.to_road > 9) & \
         (away(self.ways) < 9) & (l.free > .8)
    each = [near(np.hypot(*(np.indices(ok.shape) -
            np.array(h)[:, None, None])) * CELL, 90) for h in self.homes]
    g = self.settle("green", ok, {
      "the ground most feet cross": .05 + walk / walk.max(),
      "being fair to every door": np.exp(np.mean(np.log(each), 0)),
      "level ground": near(l.slope, .06),
      "sun": l.sun})
    if g:
      self.claim(g.at, 12)

  def shore(self):
    l = self.l
    ends = [t.path[-1] for t in self.items if t.kind == "water path"]
    if not ends:
      return
    down = np.zeros_like(self.ways)
    for e in ends:
      down[e] = True
    lab, _ = ndi.label(l.water)
    big = np.bincount(lab.ravel()) * CELL ** 2 > 6000
    big[0] = False
    deep = away((l.depth > .6) & big[lab])
    bank = (l.to_water <= 2 * CELL) & ~l.water & (away(down) < 60)
    if (deep[bank] < 14).any():
      b = self.settle("boat place", bank & (deep < 14), {
        "the path that already comes here": near(away(down), 25),
        "deep enough for a boat": near(deep, 7),
        "shelter from the west wind": .3 + .7 * l.shelter})
      if b and not self.ways[b.at]:
        self.tread("water path", b.at, self.ways.copy(), -1, "to the boats")
    built = np.zeros_like(self.ways)
    for t in self.items:
      if t.kind in ("house", "barn"):
        built[t.at] = True
    spot = (l.to_water > 5) & (l.to_water < 18) & (l.free > .5) & ~self.keep & \
           ~self.field & (away(built) > 32) & (l.to_road > 14) & \
           (away(down) < 90) & (inside(~self.ways) > 5)
    s = self.settle("sauna", spot, {
      "a short run to the water": near(l.to_water, 9),
      "a path close by": near(away(self.ways), 16),
      "cover behind trees or a rise": .3 + .7 * l.shelter,
      "level footing": near(l.slope, .1)})
    if s:
      s.turn = math.atan2(l.gx[s.at], -l.gz[s.at])
      self.tread("water path", s.at, self.ways.copy(), -1, "to the sauna")
      self.claim(s.at, 8)

def unfold(land):
  v = Village(land)
  if v.clear_fields():
    for i in range(v.want):
      if not v.farm(i):
        break
    v.green()
    v.shore()
  return v
