"""Small vector atlas for the lab. Keep the numerical fields separate."""
import json
from pathlib import Path

import numpy as np
from scipy import ndimage as ndi
from skimage.measure import approximate_polygon, find_contours

from .fields import branches, reach


def xy(point):
  return np.round(np.asarray(point)[::-1], 2).tolist()


def line(points):
  return "M" + " ".join("%g,%g" % (x, y) for y, x in np.round(points, 1))


def contours(field, threshold, origin=(0, 0), scale=1):
  paths = find_contours(np.pad(field, 1), threshold)
  return "".join(line((approximate_polygon(p, 0.4) + origin - 1) / scale) + "Z"
                 for p in paths if len(p) > 3)


def bounds(points, margin):
  left = np.min(points, axis=0) - margin
  size = np.max(points, axis=0) + margin - left
  return xy(left) + xy(size)


def describe(center, start=(0, 0)):
  if center is None:
    return None
  origin = np.add(start, [s.start for s in center.box])
  levels = [contours(center.field, f * center.strength, origin)
            for f in (0.01, 0.25, 0.5, 0.75)]
  return dict(peak=xy(np.add(start, center.peak)), radius=center.radius,
              merge=center.escape, strength=center.strength, levels=levels)


def projected(shore, votes):
  """Ordered runs above half maximum, not a line between isolated hits."""
  runs = []
  for loop in shore.loops:
    active = votes[loop] > votes.max() / 2
    if not active.any():
      continue
    split = np.where(np.diff(active))[0] + 1
    for run in np.split(np.arange(loop.start, loop.stop), split):
      if votes[run[0]] > votes.max() / 2:
        runs.append(line(shore.points[run]))
  return "".join(runs)


def frame(trial, sigma, interval, box):
  shore = trial.shore
  # Clip just the contours to a halo outside the visible viewport.
  start = np.maximum(0, np.floor(box[:2][::-1]).astype(int) - 2)
  end = np.ceil(np.add(box[:2], box[2:])[::-1]).astype(int) + 2
  region = tuple(slice(a, b) for a, b in zip(start, end))
  levels = [i * interval for i in range(1, 6)]
  clearance = [[contours(field[region], d, start) for d in levels]
               for field in (shore.wet, shore.dry)]
  return dict(clearance=clearance, extension=trial.extension,
              passage=trial.passage, reason=trial.reason,
              lake=contours(shore.water, 0.5),
              cove=describe(trial.cove), cape=describe(trial.cape),
              landing=xy(trial.landing) if trial.landing is not None else None,
              joint=projected(shore, trial.support),
              votes=[projected(shore, shore.support(c, sigma)) if c else ""
                     for c in (trial.cove, trial.cape)])


def sections(first):
  """Grow a disk on the unedited lake. Keep the actual pinch threshold
  and the interval immediately above it, even for a weak cove.
  """
  shore, cove = first.shore, first.cove
  marker = np.zeros_like(shore.water)
  marker[shore.open] = True
  main = reach(shore.wet, marker)
  b, r = first.passage, cove.radius
  detached = b + min(shore.cell_m / 4, (r - b) / 2)
  radii = sorted(set([b, detached, r] + np.linspace(0, r, 33).tolist()))
  layers = []
  for d in radii:
    connected = (main >= d) & shore.water
    pocket = (shore.wet >= d) & shore.water & ~connected
    layers.append(dict(radius=d, lake=contours(connected, 0.5),
                       pockets=contours(pocket, 0.5)))
  return dict(layers=layers, exit=radii.index(b), apart=radii.index(detached))


def inspection(first, tree):
  """The unpruned partition and exact closed pixel edges. Store runs
  of labels along a scan line. The viewer can recover the clearance
  and every nearest point independently of the component tree.
  """
  shore = first.shore
  runs = []
  for row in tree.label:
    ends = np.r_[np.flatnonzero(row[:-1] != row[1:]), row.size - 1]
    runs.append(np.column_stack((ends, row[ends])).tolist())
  a, b = first.cape.peak, first.cove.peak
  n = np.max(np.abs(np.subtract(a, b))) + 1
  section = np.rint(np.linspace(a, b, n)).astype(int)
  ids = [int(tree.label[p]) for p in (a, b, shore.open)]
  points = [shore.points[loop] for loop in shore.loops]
  return dict(ids=ids, runs=runs, merge=tree.merge.tolist(),
              wet=tree.wet.tolist(), parent=tree.parent.tolist(),
              peaks=tree.peak[:, ::-1].tolist(),
              section=section[:, ::-1].tolist(),
              boundary=[(2 * p[:, ::-1]).astype(int).tolist() for p in points])


def shelves(checks, pads, before, after, sigma, floor):
  """Compare the same construction at each spacing, in map coordinates."""
  def path(approach):
    if approach:
      return dict(seat=xy(approach.bench), facing=xy(approach.facing),
                  trail=line(approach.path))

  def stats(c):
    if c:
      return dict(radius=c.radius, merge=c.escape, strength=c.strength)

  def view(site, trial, height, access=None):
    return dict(lake=contours(trial.shore.water, 0.5, scale=site.scale),
                cove=stats(trial.cove), cape=stats(trial.cape),
                passage=trial.passage, access=path(access),
                lift=contours(height - site.height, 0.01, scale=site.scale),
                reason=trial.reason, **site.measure(height))

  views = []
  for check in checks:
    site, trial = check.site, check.trial
    scale = site.scale
    bed = site.grade(pads)
    box = bounds(np.argwhere(bed > site.height) / scale, 4)
    marker = np.zeros_like(site.shore.water)
    marker[site.shore.open] = True
    passage = reach(site.shore.wet, marker)[site.cove.peak]
    original = dict(lake=contours(site.shore.water, 0.5, scale=scale),
                    cove=stats(site.cove), cape=stats(site.cape),
                    passage=passage, access=path(before))
    result = dict(before=original, after=view(site, trial, bed, after),
                  **check.measurements())
    # Isolate each operation. At the throat a change can compensate
    # for a loss elsewhere. Do not silently attribute it to the cape.
    if len(pads) == 2:
      for kind, pad in zip(("cape", "lip"), pads):
        only = site.grade([pad])
        single = site.read(only, sigma, floor)
        result[kind] = view(site, single, only)
    views.append(result)
  return dict(box=box, views=views)


def effects(view):
  """Quantitative results without the drawing paths."""
  out = {k: v for k, v in view.items() if not isinstance(v, dict)}
  for kind in ("lip", "cape"):
    if kind in view:
      part = view[kind]
      out[kind + "_only"] = dict(
        fill_m3=part["fill_m3"], passage_m=part["passage"],
        cove_gain_m=part["cove"]["strength"] - out["cove_m"]
        if part["cove"] else None,
        headland_gain_m=part["cape"]["strength"] - out["headland_m"]
        if part["cape"] else None)
  return out


def walk(bank, approach):
  """Sample the walk at equal intervals along the proposed centreline."""
  p = approach.path
  run = np.r_[0, np.cumsum(np.linalg.norm(np.diff(p, axis=0), axis=1))]
  t = np.linspace(0, run[-1], 101)
  along = np.column_stack([np.interp(t, run, y) for y in p.T])
  height = bank.bed(along) - approach.level
  woods = ndi.map_coordinates(bank.forest, (along - bank.start).T, order=1)
  glade = approach.glade
  closest = 50
  if glade:
    delta = along - bank.start - glade.peak
    closest = int(np.linalg.norm(delta, axis=1).argmin())
  return dict(stops=np.round(np.column_stack(
    (along[:, ::-1], t * bank.survey.cell, height, woods)), 2).tolist(),
    nearest=closest)


def atlas(survey, first, remaining, floor, sigma, bank, approach, tree):
  shore = first.shore
  peaks = [xy(c.peak) for c in branches(shore.wet, minimum=0.8 * survey.cell)]
  ix = np.ix_(*[(a + np.arange(n)) % m
                for a, n, m in zip(survey.origin, shore.water.shape,
                                   survey.shape)])
  depth = survey.water[ix] - survey.height[ix]

  interval = max(1, round(first.cove.radius / 4))
  view = np.array([first.cove.peak, first.cape.peak])
  box = bounds(view, 1.65 * max(first.cove.radius, first.cape.radius)
               / survey.cell)
  route = None
  if approach:
    route_box = bounds(np.vstack([approach.path, view]), 12)
    start = np.maximum(0, np.floor(route_box[:2][::-1] - bank.start).astype(int))
    extent = np.ceil(route_box[2:][::-1]).astype(int) + 1
    region = tuple(slice(a, a + n) for a, n in zip(start, extent))
    stands = [[xy(bank.start + c.peak), c.radius] for c in bank.stands
              if all(a <= p < a + n for a, p, n in zip(start, c.peak, extent))
              and c.strength >= survey.cell]
    route = dict(box=route_box, seat=xy(approach.bench),
                 facing=xy(approach.facing),
                 path=line(approach.path), landing=xy(approach.landing),
                 woods=contours(bank.forest[region] > 0, 0.5, bank.start + start),
                 trail=contours(bank.trail[region], 0.5, bank.start + start),
                 glade=describe(approach.glade, bank.start), stands=stands,
                 **walk(bank, approach))
  # Stream one proposal at a time. Only the original lattice and the
  # current trial need to be resident. Retain the small vector drawings.
  frames = [frame(first, sigma, interval, box)]
  chosen = 0
  for i, t in enumerate(remaining, 1):
    if (not chosen and not t.reason and
        t.cove.strength >= first.cove.strength + survey.cell and
        t.cape.strength >= first.cape.strength + survey.cell):
      chosen = i
    f = frame(t, sigma, interval, box)
    lost = shore.water & ~t.shore.water
    f["displaced"] = round(float(depth[lost].sum()) * survey.cell**2)
    frames.append(f)
  return dict(box=box, route=route, interval=interval, disks=sections(first),
              tree=inspection(first, tree),
              seed=survey.seed, cell=survey.cell, floor=floor,
              size=xy(shore.water.shape), selected=chosen, peaks=peaks,
              frames=frames)


def write_report(folder, atlas):
  text = json.dumps(atlas, separators=(",", ":"), allow_nan=False)
  (folder / "survey.json").write_text(text)
  template = Path(__file__).with_name("view.html").read_text()
  html = template.replace("/*SURVEY*/null", text)
  style = Path(__file__).with_name("standalone.css").read_text()
  html = ('<!doctype html><meta charset="utf-8"><title>Shore centers</title>'
            '<meta name="viewport" content="width=device-width,initial-scale=1">'
            '<style>' + style + '</style>' + html)
  (folder / "index.html").write_text(html)
