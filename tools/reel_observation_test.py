# /// script
# requires-python = ">=3.11"
# dependencies = ["numpy>=2", "opencv-python-headless>=4.10", "pillow>=10.4"]
# ///
"""uv run --script tools/reel_observation_test.py"""
from contextlib import redirect_stdout
from io import StringIO
from pathlib import Path
import runpy
from tempfile import TemporaryDirectory
import unittest

import cv2 as cv
import numpy as np


motion = runpy.run_path(str(Path(__file__).with_name("measure-jitter")))
body = runpy.run_path(str(Path(__file__).with_name("reel-body")))


class ObservationTest(unittest.TestCase):
  def test_a_four_frame_pulse_at_an_edge(self):
    p = motion["Phases"](4)
    p.begin(100, 100, (.35, .57, .81, .95), 15)
    grey = np.full((100, 100), 109, np.uint8)
    for i, value in enumerate([86, 100, 109, 112] * 3 + [0, 0, 255]):
      grey[66, 49] = value
      grey[21, 19] = 255 * (i % 2)  # stronger, outside the measured crop
      p.add(grey)
    result = StringIO()
    with redirect_stdout(result):
      p.report()
    self.assertIn("peak 26.00 at (49, 66), explains 100.0%", result.getvalue())

  def test_track_motion_and_light_independently(self):
    cv.setNumThreads(1)
    # A textured patch travels two pixels per frame. A third pixel of
    # travel on the last frame is a unit jump. Raising only the middle
    # frame's brightness by eight should measure eight after tracking.
    tile = np.random.default_rng(42).integers(
      45, 205, size=(144, 192, 3), dtype=np.uint8)
    y, x = np.mgrid[32:112:8, 32:160:8]
    grid = np.column_stack((x.ravel(), y.ravel()))
    def frame(shift, lift=0):
      return motion["samples"](np.roll(tile, shift, axis=1) + lift)
    steady = motion["triple"](frame(-2), frame(0), frame(2), grid, False)
    jerk = motion["triple"](frame(-2), frame(0), frame(3), grid, False)
    flash = motion["triple"](frame(-2), frame(0, 8), frame(2), grid, False)
    self.assertGreater(steady[0], 100)
    self.assertAlmostEqual(steady[3], 0, delta=.03)
    self.assertAlmostEqual(jerk[3], 1, delta=.03)
    self.assertAlmostEqual(flash[3], 0, delta=.1)
    self.assertAlmostEqual(flash[7], 8, delta=.6)

  def test_a_study_uses_only_recorded_rows(self):
    with TemporaryDirectory() as folder:
      path = Path(folder) / "take.log"
      row = ("body 8.00 0 .30 21 .43 .74 .0 .42 0 .6 103 .2 .3 .4 "
             ".81 .19 .16 .42 .65\n")
      path.write_text("moppe: recording\n" + row)
      data = body["read"](path)
      self.assertEqual(len(data), 1)
      self.assertEqual((data[0].bpm, data[0].wet), (103, .65))
      for invalid in ("body 8 0\n", row.replace("103", "nan")):
        path.write_text(row + invalid)
        with self.assertRaisesRegex(ValueError, "line 2"):
          body["read"](path)


if __name__ == "__main__":
  unittest.main()
