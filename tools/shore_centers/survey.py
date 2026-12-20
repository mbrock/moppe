"""Read a finished Moppe cache without booting or modifying the world."""
import re
import struct
from pathlib import Path

import numpy as np
import pyarrow as pa
from scipy import ndimage as ndi

from .fields import Shore, reach, rim


def lake_window(wet, at, padding=32, limit=768):
  """Lift a bounded lake off the torus. Reject a wrapping ocean rather
  than inventing a shore at the edge of the survey.
  """
  if not wet[tuple(at)]:
    raise ValueError("the survey point must be in standing water")
  half = min(limit, (min(wet.shape) - 1) // 2)
  axis = np.arange(-half, half + 1)
  window = wet[np.ix_(*[(a + axis) % n for a, n in zip(at, wet.shape)])]
  labels, _ = ndi.label(window)
  lake = labels == labels[half, half]
  if lake[rim(lake.shape)].any():
    raise ValueError("water reaches the survey edge, select a bounded lake")
  box = ndi.find_objects(lake, max_label=1)[0]
  origin = np.array(at) - half + [s.start for s in box] - padding
  return np.pad(lake[box], padding), origin


class Survey:
  def __init__(self, path):
    self.path = Path(path)
    match = re.search(r'-play-(\d+)-(\d+)-', self.path.name)
    if not match:
      raise ValueError("expected a world-default-…-play-RESOLUTION-SEED cache")
    size, self.seed = map(int, match.groups())
    self.shape = (size, size)
    self.cell = None
    self.water, = self.read("water", "surface_elevation")
    self.height, = self.read("surface", "surface_elevation")

  def read(self, table, *names):
    stream = pa.ipc.open_stream(str(self.path / (table + ".arrows")))
    header = stream.schema.metadata[b"moppe.domain"]
    nx, nz, dx, dz = struct.unpack("<IIff", bytes.fromhex(header.decode()))
    if (nz, nx) != self.shape or dx != dz or dx <= 0 or (
        self.cell is not None and dx != self.cell):
      raise ValueError("expected matching square Moppe domains")
    self.cell = dx
    fields = {n.split("::")[-1]: n for n in stream.schema.names}
    options = pa.ipc.IpcReadOptions(included_fields=[
      stream.schema.get_field_index(fields[n]) for n in names])
    data = pa.ipc.open_stream(str(self.path / (table + ".arrows")),
                              options=options).read_all()
    return tuple(data[fields[n]].to_numpy().reshape(self.shape) for n in names)

  def lake(self, x, z):
    at = np.rint(np.array([z, x]) / self.cell).astype(int) % self.shape
    level = self.water[tuple(at)]
    mask = (self.water == level) & (self.height < level)
    lake, self.origin = lake_window(mask, at)
    return Shore(lake, self.cell)

  def world(self, point):
    return ((self.origin + point) % self.shape)[::-1] * self.cell

  def sample(self, grid, point):
    return ndi.map_coordinates(grid, (self.origin + point)[:, None],
                               order=1, mode="grid-wrap")[0]

  def write_plan(self, approach, output, pads=(), witness=None):
    bench, facing = approach.bench, approach.facing
    path = approach.path
    def point(p):
      return "%.5f %.5f" % tuple(self.world(p))

    with output.open("w") as out:
      version = "shore-v2" if pads else "shore-v1"
      print(version, self.seed, self.shape[0], self.shape[0] * self.cell,
            file=out)
      if pads:
        print(point(witness), approach.level, len(pads), file=out)
        for pad in pads:
          print(point(pad.center), "%.5f" % pad.radius, file=out)
      view = bench + facing * (20 / self.cell)
      print(point(bench), point(view), self.sample(self.height, bench),
            len(path), file=out)
      for p in path:
        print(point(p), file=out)
      if approach.glade:
        print("glade", point(approach.glade_peak),
              "%.5f" % approach.glade.radius, point(approach.cove_peak),
              file=out)

  def anchors(self, count=24):
    """Deepest sample in each of the largest wet components. This is a
    shortlist only. Re-read the selected level as a wrapped standing lake.
    """
    labels, _ = ndi.label(self.water > self.height)
    areas = np.bincount(labels.ravel())[1:]
    boxes = ndi.find_objects(labels)
    for i in np.argsort(-areas, kind="stable")[:count]:
      box = boxes[i]
      depth = np.where(labels[box] == i + 1,
                       self.water[box] - self.height[box], 0)
      point = np.array(np.unravel_index(depth.argmax(), depth.shape))
      yield (point + [s.start for s in box])[::-1] * self.cell

  def discover(self, at, floor, sigma):
    best = None
    seen = set()
    for x, z in ([at] if at else self.anchors()):
      try:
        shore = self.lake(x, z)
      except ValueError:
        if at:
          raise
        continue
      key = tuple(self.world(shore.open))
      if key in seen:
        continue
      seen.add(key)
      marker = np.zeros_like(shore.water)
      marker[shore.open] = True
      open_water = reach(shore.wet, marker)
      for cove, cape, _, overlap in shore.pairs(0.8 * self.cell, sigma):
        if open_water[cove.peak] < floor:
          continue
        score = overlap * min(cove.strength, cape.strength)
        if best is None or score > best[0]:
          best = score, self.origin.copy(), shore, cove, cape
    if best is None:
      raise ValueError("no attached pair above the minimum clearance")
    _, self.origin, shore, cove, cape = best
    return shore, cove, cape
