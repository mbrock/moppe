"""Read the same centers along a recorded journey. No change to game time."""
from dataclasses import dataclass
import json
from pathlib import Path
import re

import numpy as np
from scipy import ndimage as ndi

from .fields import branches


@dataclass
class Walk:
  time: np.ndarray
  feet: np.ndarray
  eye: np.ndarray
  look: np.ndarray
  sitting: np.ndarray
  pine: np.ndarray | None


def read_walk(log, seed):
  """Measurements are on the script clock, including the final rest."""
  world = re.search(r'moppe: world: seed=(\d+) ', log)
  if not world or int(world[1]) != seed:
    raise ValueError("the recording and survey must use the same seed")
  data = [row.split() for row in re.findall(
    r'^moppe: shore trace (.+)$', log, re.M)]
  if len(data) < 3 or any(len(row) != 11 for row in data):
    raise ValueError("missing or incomplete trace, use MOPPE_SHORE_TRACE=1")
  a = np.array(data, dtype=float)
  if (not np.isfinite(a).all() or a[0, 0] != 0 or
      not np.all((np.diff(a[:, 0]) > 0) & (np.diff(a[:, 0]) < 1))):
    raise ValueError("expected one continuous recording from the fork")
  if not a[-1, -1]:
    raise ValueError("record until the walker sits down")
  tree = re.search(r'moppe: tree bench ([^,]+), bark ', log)
  pine = np.array(tree[1].split(), dtype=float) if tree else None
  return Walk(a[:, 0], a[:, 1:4], a[:, 4:7], a[:, 7:10],
              a[:, 10].astype(bool), pine)


def offset(a, period):
  return a - np.round(a / period) * period


def lattice(points, period, origin, cell, shape):
  """The image near the centre of a local survey, in x,z cell coordinates."""
  center = (np.array(shape)[::-1] - 1) / 2
  return center + offset(points - (origin + center) * cell, period) / cell


def sightlines(height, forest, water, cell, eyes, look, targets, weights):
  """Proportion of view targets inside a 40° cone, clear of the hillside.

  A canopy is an estimated screen. Sample the segment at half-cell
  intervals or finer. Terrain, unlike trees, can block a ray outright.
  Keep space bounded independently of the length of the walk.
  """
  period = np.array(height.shape)[::-1] * cell
  answer = np.zeros(len(eyes))
  for start in range(0, len(eyes), 12):
    batch = slice(start, start + 12)
    eye = eyes[batch]
    xz = eye[:, None, [0, 2]]
    d = offset(targets[None, :, :] - xz, period)
    dy = water - eye[:, None, 1]
    distance = np.linalg.norm(d, axis=2)
    facing = look[batch]
    dot = (d * facing[:, None, [0, 2]]).sum(axis=2) + dy * facing[:, None, 1]
    near, sample = np.nonzero(
      (dot >= np.cos(np.deg2rad(40)) * np.hypot(distance, dy)) & (dy < 0))
    if not len(near):
      continue
    lengths = distance[near, sample]
    steps = max(1, int(np.ceil(2 * lengths.max() / cell)))
    t = (np.arange(steps) + .5) / steps
    xy = xz[near] + t[None, :, None] * d[near, sample, None]
    coords = np.moveaxis(xy[:, :, ::-1] / cell, -1, 0)
    bed = ndi.map_coordinates(height, coords, order=1, mode="grid-wrap")
    gap = eye[near, 1, None] + t * dy[near] - bed
    cover = ndi.map_coordinates(forest, coords, order=1, mode="grid-wrap")
    leaves = np.where((gap < 8) & (bed > water), np.clip(cover, 0, 1), 0)
    clear = np.all(gap > 0, axis=1)
    votes = weights[sample] * clear * np.exp(-lengths * leaves.mean(axis=1) / 20)
    answer[batch] = np.bincount(near, votes, minlength=len(eye))
  return answer


def water_in_view(survey, walk, cove, origin):
  """Stratify 128 lines of sight by the mass of the water center."""
  points = np.argwhere(cove > 0)
  if not len(points):
    raise ValueError("the water center has no support")
  p = cove[tuple(points.T)].astype(float).cumsum()
  indices = np.searchsorted(p, (np.arange(128) + .5) * p[-1] / 128)
  chosen, count = np.unique(indices, return_counts=True)
  targets = (origin + points[chosen, ::-1]) * survey.cell
  peak = np.array(np.unravel_index(cove.argmax(), cove.shape))
  water = survey.water[tuple((origin[::-1] + peak) % survey.shape)]
  trees, = survey.read("readings", "forest_cover")
  return sightlines(survey.height, trees, water, survey.cell, walk.eye,
                    walk.look, targets, count / 128)


def episodes(t, field, minimum):
  """The 2D branch finder works on a single row. Retain the interval
  of each branch above half of its own prominence, and its peak.
  """
  result = []
  for c in branches(np.maximum(0, field)[None, :], minimum=minimum):
    support = np.flatnonzero(c.field[0] >= c.strength / 2) + c.box[1].start
    peak = c.peak[1]
    result.append(dict(i=int(peak), time=float(t[peak]),
                       first=float(t[support[0]]), last=float(t[support[-1]]),
                       strength=float(c.strength)))
  return result


def pacing(walk, woods, water, cell, period):
  """Strong moments get ordinary time. All proposed cuts are reversible."""
  t = walk.time
  rest = float(t[walk.sitting][0])
  events = [dict(kind="fork", time=0.), dict(kind="seat", time=rest)]
  if walk.pine is not None:
    gap = offset(walk.feet[:, [0, 2]] - walk.pine[[0, 2]], period)
    d = np.linalg.norm(gap, axis=1)
    if d.min() <= 10:
      events.append(dict(kind="tree", time=float(t[d.argmin()])))
  # Look for a strong glimpse on the walk. The panorama
  # after sitting is its own stop, even if it dwarfs every earlier view.
  before = t < rest - 4
  views = episodes(t[before], water[before], .04) if before.any() else []
  if views:
    best = max(views, key=lambda a: a["strength"])
    if best["first"] > 4:
      events.append(dict(kind="cove", time=best["first"]))
  changes = []
  for sign, kind in [(1, "wood"), (-1, "open")]:
    for moment in episodes(t, sign * woods, cell * .8):
      if moment["last"] - moment["first"] > 1:
        changes.append(dict(kind=kind, **moment))
  # Leave breathing room on either side of the places one can visit.
  for e in sorted(changes, key=lambda a: -a["strength"]):
    if len(events) >= 8 or e["time"] >= rest:
      continue
    # A glade can last half a minute. If we are already stopping by
    # the tree at its heart, linger on entering the glade as well.
    for cue in (e["time"], e["first"]):
      if all(abs(cue - k["time"]) > 11 for k in events):
        events.append(dict(kind=e["kind"], time=cue))
        break
  events.sort(key=lambda e: e["time"])
  hold = np.zeros_like(t, dtype=float)
  for e in events:
    # Cross-fade in *seconds per source second*, not in speed. The
    # resulting play time is the integral of a simple bounded function.
    pause = 2 if e["kind"] in ("cove", "tree", "fork", "seat") else 1
    u = np.clip((np.abs(t - e["time"]) - pause) / 4, 0, 1)
    hold = np.maximum(hold, 1 - u * u * (3 - 2 * u))
  hold[t >= rest] = 1
  return events, hold


def study(survey, folder, log):
  atlas = json.loads((folder / "survey.json").read_text())
  route = atlas["route"]
  if not route or atlas["seed"] != survey.seed or atlas["cell"] != survey.cell:
    raise ValueError("use the world that produced this survey and approach")
  walk = read_walk(log, survey.seed)
  cell = survey.cell
  period = cell * np.array(survey.shape)[::-1]
  path = walk.feet[:, [0, 2]]
  with np.load(folder / "fields.npz") as fields:
    origin = fields["origin_zx"][::-1]
    cove = fields["cove_m"]
  feet = lattice(path, period, origin, cell, cove.shape)
  if (np.linalg.norm(feet[0] - route["stops"][0][:2]) > 2 or
      np.linalg.norm(feet[-1] - route["seat"]) * cell > 4):
    raise ValueError("expected a full recording of this unmodified path")
  with np.load(folder / "approach.npz") as bank:
    depths = bank["signed_m"]
    p = lattice(path, period, bank["origin_zx"][::-1], cell, depths.shape)
    woods = ndi.map_coordinates(depths, p[:, ::-1].T,
                                order=1, cval=np.nan)
  if not np.all(np.isfinite(woods)):
    raise ValueError("the walk leaves the forest survey")
  water = water_in_view(survey, walk, cove, origin)
  events, hold = pacing(walk, woods, water, cell, period)
  run = np.r_[0, np.cumsum(np.linalg.norm(offset(np.diff(path, axis=0),
                                                period), axis=1))]
  rows = np.column_stack((walk.time, feet, run, woods, water, hold))
  scene = atlas["frames"][0]
  return dict(seed=survey.seed, cell=cell, events=events,
              wood=route["woods"], box=route["box"], water=scene["lake"],
              cove=scene["cove"]["levels"], glade=route["glade"],
              rows=rows.round(4).tolist())


def check_cut(shots, seconds):
  """Check a chronological edit against the original 30 fps walk."""
  if not isinstance(shots, list) or not shots:
    raise ValueError("the edit needs at least one shot")
  reel = source = 0
  for i, shot in enumerate(shots):
    if (not isinstance(shot, list) or len(shot) != 4 or
        any(type(n) is not int for n in shot[:3])):
      raise ValueError(f"expected three frame counts and a mode at shot {i+1}")
    start, frame, length, mode = shot
    if (start != reel or frame < source or length < 1 or
        mode not in ("still", "move") or (i == 0 and frame != 0)):
      raise ValueError(f"invalid shot or discontinuity at shot {i+1}")
    reel += length
    source = frame + (length if mode == "move" else 1)
  # Foot positions are logged every quarter second, not every frame.
  if abs(source / 30 - seconds) > .3:
    raise ValueError("the edit must end at the end of the walk")
  return shots


def write_journey(out, data, clips):
  template = Path(__file__).with_name("journey.html").read_text()
  text = json.dumps(dict(data, clips=clips), separators=(",", ":"), allow_nan=False)
  out.write_text(template.replace("/*WALK*/null", text.replace("<", "\\u003c")))
