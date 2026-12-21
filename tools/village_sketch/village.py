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
from .whole import BARN, HOUSE, OUT, Edges, box, gaps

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
  room: float = 0.              # a center's radius, metres
  held: float = 0.              # share of its horizon that is closed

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
    self.homes, self.doors, self.yards = [], [], []
    self.refused = ""
    self.grid = np.stack(np.indices(n), -1) * CELL
    self.wood = land.forest > .45
    self.felled = []                # (middle, radius), metres
    self.edges = Edges(None, CELL)
    self.fell()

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
    for b in self.edges.boxes:      # nobody walks through a neighbour's wall
      cost = cost + 40 * (box(self.grid, *b) < 1.5)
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

  def fell(self, at=None, radius=0.):
    """Cut a place out of the wood, and find the land's edges again."""
    l = self.l
    if at is not None:
      self.felled.append((np.asarray(at, float), radius))
      self.wood &= np.hypot(*np.moveaxis(self.grid - at, -1, 0)) > radius
    # A road's verge bounds a yard as surely as a wall does, though it
    # holds nothing: `room` counts it, the marched horizon does not.
    self.edges.land = away(l.water | self.wood | (l.slope > .35))

  def room(self, p):
    """Clear ground around each point, on this side of road and crop."""
    q = np.moveaxis(np.asarray(p, float), -1, 0) / CELL
    read = lambda f: ndi.map_coordinates(f, q, order=1, mode="nearest")
    d = np.minimum.reduce([self.edges(p), read(self.l.to_road) - 5,
                           read(away(self.field)) + 3])
    for c in self.yards:
      d = np.minimum(d, np.hypot(*np.moveaxis(
        p - np.array(c.at) * CELL, -1, 0)) - c.room - 3)
    return d

  def heart(self):
    """The open space the farms already share, before anyone calls it a green.

    Found again after every farm, because every farm changes it.
    """
    l = self.l
    if len(self.homes) < 2:
      return None
    d = self.room(self.grid)
    each = [near(np.hypot(*(np.indices(d.shape) -
            np.array(h)[:, None, None])) * CELL, 60) for h in self.homes]
    s = np.minimum(d, 18) * np.exp(np.mean(np.log(each), 0)) * near(l.slope, .1)
    s = np.where((d > 10) & ~l.water & ~self.field & (l.free > .8), s, 0)
    at = np.unravel_index(s.argmax(), s.shape)
    return (at, min(float(d[at]), 18.)) if s[at] > 0 else None

  def yard(self, house, ring):
    """For each spot in the ring, the yard a barn there would make.

    Tries the barn along the house and square to it. The yard's middle is
    the roomiest point between them, and it counts by how much of its
    horizon the two buildings and the land close.
    """
    cells = np.argwhere(ring)
    best = np.zeros(ring.shape)
    turn = np.zeros(ring.shape)
    middle = np.zeros(ring.shape + (2,))
    if not len(cells):
      return best, turn, middle
    h = np.array(house.at) * CELL
    b = cells * CELL
    house_box = (h, house.turn, HOUSE)
    for t in (house.turn, house.turn + math.pi / 2):
      ways = np.linspace(.3, .7, 5)[:, None, None]
      across = (b - h)[:, ::-1] * [1, -1] / np.linalg.norm(b - h, axis=1)[:, None]
      side = np.array([-8, -4, 0, 4, 8.])[:, None, None, None]
      p = h + ways * (b - h) + side * across        # side, way, barn, 2
      barn = lambda q, at=b, t=t: box(q, at.reshape(at.shape[0], *[1] * (
        q.ndim - 2), 2), t, BARN)
      d = np.minimum(self.room(p), np.moveaxis(barn(np.moveaxis(p, 2, 0)), 0, 2))
      d = np.minimum(d, box(p, *house_box)).reshape(-1, len(b))
      k = d.argmax(0)
      mid = p.reshape(-1, len(b), 2)[k, np.arange(len(b))]
      room = d[k, np.arange(len(b))]
      hit = self.edges.held(mid, room, lambda q: np.minimum(
        barn(q), box(q, *house_box)))
      worth = hit.mean(1) * near(room - 8, 5)
      at = tuple(cells.T)
      better = worth > best[at]
      best[at] = np.where(better, worth, best[at])
      turn[at] = np.where(better, t, turn[at])
      middle[at] = np.where(better[:, None], mid, middle[at])
    return best, turn, middle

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
    dry &= l.stop < HALF * CELL - 50
    # A farm that cannot be reached from the road is no farm.
    road = l.road if l.road.any() else l.track
    walk, _ = MCP_Geometric(self.cost()).find_costs(
      list(zip(*np.nonzero(road & (l.stop < 280)))))
    dry &= np.isfinite(walk) & (walk * CELL < 700)
    reasons = {
      "a field nobody works yet": near(np.maximum(0, mine - 12), 60),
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
    shared = self.heart()
    if shared:
      at, room = shared
      z, x = (np.indices(dry.shape) - np.array(at)[:, None, None]) * CELL
      r = np.hypot(z, x)
      dry &= r > room + 6
      # The widest side nobody holds yet, seen from the middle.
      bearing = np.arctan2(z, x)
      taken = [math.atan2(b[0][0] - at[0] * CELL, b[0][1] - at[1] * CELL)
               for b in self.edges.boxes]
      apart = np.min([np.abs((bearing - t + math.pi) % (2 * math.pi) - math.pi)
                      for t in taken], 0)
      reasons["a side of the green nobody holds"] = \
        near(r - room - 12, 28) * (.25 + .75 * np.clip(apart / 1.4, 0, 1))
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
    if shared:
      ring &= np.hypot(*(np.indices(dry.shape) -
        np.array(shared[0])[:, None, None])) * CELL > shared[1] + 8
    # The wood round the house goes into its walls.
    self.fell(np.array(house.at) * CELL, 30)
    held, turns, middles = self.yard(house, ring)
    barn = self.settle("barn", ring, {
      "the yard it closes": np.clip(held, .02, 1) ** 1.5,
      "smell and sparks blow away from the house": .55 + .45 * lee,
      "muck runs downhill, away from the house": np.clip(.5 + 5 * fall, .05, 1),
      "hay comes straight off the field": near(np.maximum(0, out - 6), 14),
      "the yard keeps its sun": np.clip(.65 - .35 * z / r, .1, 1)}, i)
    self.edges.boxes.append((np.array(house.at) * CELL, house.turn, HOUSE))
    if barn:
      barn.turn = float(turns[barn.at])
      self.edges.boxes.append((np.array(barn.at) * CELL, barn.turn, BARN))
      self.claim(barn.at, 13)
      self.center("yard", middles[barn.at], i)
    # A cart turns in the yard, and every walk starts there too.
    door = tuple(map(int, np.rint(middles[barn.at] / CELL))) if barn \
      else house.at
    self.doors.append(door)
    # Join before the ramp of a bridge, where the road still lies level.
    level = road & (l.to_water > 32)
    self.tread("lane", door, (level if level.any() else road) |
               (self.ways if i else road & False), i, "out to the road")
    yard = np.hypot(*np.moveaxis(self.grid - middles[barn.at], -1, 0)) - \
      self.yards[-1].room if barn else np.full(dry.shape, 99.)
    plot = (r > 9) & (r < 24) & (yard > 4.5) & (self.edges(self.grid) > 5) & \
           ~self.field & ~self.keep & (away(self.ways) > 6) & \
           (l.to_road > 11) & (l.slope < .16) & (l.free > .8)
    if shared:
      plot &= np.hypot(*(np.indices(dry.shape) -
        np.array(shared[0])[:, None, None])) * CELL > shared[1] + 5
    garden = self.settle("garden", plot, {
      "sun": l.sun * np.clip(.65 + .35 * z / r, .1, 1),
      "a few steps from the door": near(r - 9, 9),
      "level ground": near(l.slope, .06),
      "deeper soil": np.clip(l.soil / .5, .1, 1)}, i)
    if garden:
      self.claim(garden.at, 6)
    self.claim(house.at, 16)
    if l.water.any() and l.to_water[house.at] < 260:
      shore = (l.to_water <= 2 * CELL) & ~l.water
      self.tread("water path", door, shore, i, "down to the water")
    elif not any(t.kind == "well" for t in self.items):
      self.settle("well", (r > 12) & (r < 70) & ~self.keep & ~self.field, {
        "wet ground below": np.clip(l.wetness, .05, 1),
        "a low place": np.clip(.6 + 6 * fall, .05, 1),
        "a short carry": near(r, 30)}, i)
    return True

  def center(self, kind, middle, farm=-1):
    """Name a space that is already there, and measure it."""
    room = float(np.clip(self.room(np.array([middle]))[0], 2, 18))
    c = Item(kind, tuple(np.asarray(middle) / CELL), farm=farm, room=room,
             held=float(self.edges.held(middle, room).mean()))
    self.items.append(c)
    self.yards.append(c)
    return c

  def view(self, at):
    """The bearing with the longest look over the land, water preferred."""
    l, best = self.l, (0., 0)
    eye = l.h[tuple(np.rint(np.divide(at, CELL)).astype(int))] + 1.6
    for k, o in enumerate(OUT):
      p = (np.asarray(at) + np.arange(12, 200, CELL)[:, None] * o) / CELL
      p = p[((p >= 0) & (p < l.h.shape[0] - 1)).all(1)]
      q = tuple(np.rint(p).astype(int).T)
      run = np.arange(12, 200, CELL)[:len(p)]
      rise = (l.h[q] + 9 * (l.forest[q] > .45) - eye) / run
      seen = (l.h[q] - eye) / run >= np.maximum.accumulate(rise) - 1e-6
      worth = (seen * (1 + 4 * l.water[q])).sum()
      best = max(best, (float(worth), k))
    return best[1]

  def mend(self):
    """Years later. Plant where a center is weakest, windward side first.

    Trees go only where the horizon is open, and never across a way in or
    across the best view, so that the space is closed but not shut.
    """
    l = self.l
    windward = -l.wind[::-1]            # (z, x), toward where it comes from
    free = (~l.water & ~self.field & (away(self.ways) > 4) &
            (away(l.road | l.track) > 9) & (l.free > .4))
    for t in self.items:
      if t.kind in ("garden", "sauna"):
        free &= np.hypot(*np.moveaxis(
          self.grid - np.array(t.at) * CELL, -1, 0)) > 7.5
    for c in self.yards:
      at = np.array(c.at) * CELL
      before, planted = self.edges.held(at, c.room)[0], 0
      window = self.view(at)
      while planted < (9 if c.kind == "green" else 5):
        hit = self.edges.held(at, c.room)[0]
        best = None
        for first, n in gaps(hit):
          for k in range(first, first + n):
            k %= len(hit)
            if min((k - window) % 48, (window - k) % 48) < 4:
              continue
            for r in (c.room + 2.5, c.room + 5, c.room + 8):
              p = at + OUT[k] * r
              q = tuple(np.rint(p / CELL).astype(int))
              if not (0 <= min(q) and max(q) < len(free)):
                continue
              if not free[q] or self.edges(p) < 3.2 or any(
                  np.hypot(*(p - np.array(o.at) * CELL)) < o.room + 1.5
                  for o in self.yards):
                continue
              s = (1.6 + OUT[k] @ windward) * min(n, 6)
              if best is None or s > best[0]:
                best = (s, p)
              break
        if best is None:
          break
        self.edges.trees.append(best[1])
        self.items.append(Item("tree", tuple(best[1] / CELL), farm=c.farm))
        planted += 1
      if c.kind == "green":
        # Sit at the back, under the first tree, and look out through the gap.
        self.items.append(Item("bench", tuple(
          (at - OUT[window] * (c.room - 3)) / CELL),
          turn=math.atan2(*OUT[window]), note="looks out through the gap"))
      c.held = float(self.edges.held(at, c.room).mean())
      c.note = "%.0f m across, held on %d%% of its horizon" % (
        2 * c.room, round(100 * c.held))
      if planted:
        c.note += ", %d%% before %d trees" % (round(100 * before.mean()), planted)

  def green(self):
    """Trips between neighbours wear the ways. The busiest fork is kept open."""
    if len(self.homes) < 2:
      return
    l, trips = self.l, 0
    for i, a in enumerate(self.doors):
      for b in self.doors[i + 1:]:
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
    room = self.room(self.grid)
    ok &= room > 8
    g = self.settle("green", ok, {
      "the ground most feet cross": .05 + walk / walk.max(),
      "room to gather": np.clip(room / 14, .05, 1),
      "being fair to every door": np.exp(np.mean(np.log(each), 0)),
      "level ground": near(l.slope, .06),
      "sun": l.sun})
    if g:
      g.room = float(min(room[g.at], 14))
      g.held = float(self.edges.held(np.array(g.at) * CELL, g.room).mean())
      self.yards.append(g)
      here = np.zeros_like(self.ways); here[g.at] = True
      for i, d in enumerate(self.doors):
        self.tread("walk", d, here, i, "to the green")
      self.claim(g.at, g.room)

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
    v.mend()
  return v
