"""Test the shot list, cache and actual video pipe without the game."""
from contextlib import redirect_stdout
import io
import json
from pathlib import Path
import runpy
import shutil
import subprocess
import tempfile
from types import SimpleNamespace
import unittest

reel = runpy.run_path(str(Path(__file__).with_name("reel")))
timeline = reel["timeline"]
recipe = reel["recipe"]


class ReelTest(unittest.TestCase):
  def setUp(self):
    self.book = {
      "game": ["--seed", "129"],
      "env": {"WEATHER": "clear"},
      "take": {
        "sign": {"seconds": 2, "clock": 15, "scene": "post",
                 "wide_control": ["click 480 283"],
                 "tall_control": ["click 216 402"]},
        "evening": {"seconds": 2, "clock": 18, "scene": "post",
                    "controls_from": "sign", "env": {"WEATHER": "mist"}},
      },
      "cut": {"trip": {"shots": [["sign", 0, 1, 2], ["sign", 1.5, .5]]}},
    }

  def test_last_source_frame_and_stride(self):
    self.assertEqual(timeline(self.book, "trip"),
                     [("sign", 0, 30, 2), ("sign", 45, 15, 1)])
    for shot in ([-1, 1], [1.5, .54], [0, 1.04, 2], [0, 0],
                 [0, 1, 0], [0, 1, 1.5], [0, 1, True]):
      self.book["cut"]["trip"]["shots"] = [["sign", *shot]]
      with self.subTest(shot=shot), self.assertRaises(ValueError):
        timeline(self.book, "trip")

  def test_pointer_moves_with_the_lens(self):
    script = reel["pointer_script"]
    steps = script(["press 320 180", "glide 350 150 .2", "release 350 150"],
                   "640x360", "432x768")
    self.assertEqual(steps[0], "press 216.000 384.000")
    self.assertEqual(steps[6], "point 248.000 352.000")
    self.assertEqual(steps[-2:], ["point 280.000 320.000",
                                 "release 280.000 320.000"])
    self.assertAlmostEqual(sum(float(s.split()[1]) for s in steps
                               if s.startswith("wait ")), .2)
    for bad in (["glide 0 0 1"], ["point 0 0", "glide 5 5 0"]):
      with self.assertRaises(ValueError):
        script(bad, None, "960x540")

  def test_orbit_preserves_turn_and_wheel_travel(self):
    script = reel["pointer_script"]
    for window in ("960x540", "432x768"):
      commands = script(["point 320 180", "orbit 250 -48 3.5 .4"],
                        "640x360", window)
      anchor = commands[0].removeprefix("point ")
      self.assertEqual(commands[1], f"press {anchor} right")
      self.assertEqual(commands[-1], f"release {anchor} right")
      turns = [list(map(float, s.split()[1:])) for s in commands
               if s.startswith("look ")]
      self.assertEqual(len(turns), 12)
      self.assertAlmostEqual(sum(x for x, _ in turns), 250)
      self.assertAlmostEqual(sum(y for _, y in turns), -48)
      self.assertLess(turns[0][0], turns[5][0])
      self.assertAlmostEqual(sum(float(s.split()[-1]) for s in commands
                                 if s.startswith("scroll ")), 3.5)
    for bad in (["orbit 1 1 1 1"], ["point 0 0", "orbit 0 0 0 0"],
                ["point 0 0", "orbit nan 1 1 2"]):
      with self.assertRaises(ValueError):
        script(bad, None, "960x540")

  def test_a_camera_cut_two_frames_inside_a_trim(self):
    changes = [2] * 100
    for frame in (2, 24, 49, 50, 93):
      changes[frame] = 33
    shots = [("pan", 300, 50, 2), ("cork", 100, 50, 1)]
    self.assertEqual(list(reel["short_shots"](changes, shots)),
                     [(2, "pan", 304), (49, "pan", 398), (93, "cork", 143)])
    self.assertFalse(list(reel["short_shots"]([12] * 100, shots)))

  def test_input_belongs_to_window_and_cache_belongs_to_take(self):
    for layout, click, height in (("tall", "216 402", "1536"),
                                   ("wide", "480 283", "1080")):
      switches, args = recipe(self.book, "evening", layout)
      self.assertEqual(switches, {"WEATHER": "mist", "VIDEO_HEIGHT": height})
      self.assertIn("click " + click, args)
      self.assertEqual(args[args.index("--clock") + 1], "18")
      self.book["cut"]["trip"]["shots"].clear()
      self.assertEqual(recipe(self.book, "evening", layout), [switches, args])
      self.book["take"]["sign"][layout + "_control"] = ["tap E"]
      self.assertNotEqual(recipe(self.book, "evening", layout),
                          [switches, args])

  def test_a_drag_flows_through_marks_and_lands_on_the_button(self):
    path = reel["pointer_script"](
      ["press 30 20", "glide 60 14 .3 90 18 .3 106 18 .2",
       "release 106 18"], None, "160x90")
    self.assertEqual(len(path), 2 + 24*2)
    points = [list(map(float, s.split()[1:])) for s in path[2:-1:2]]
    self.assertEqual(points[8], [60, 14])
    self.assertEqual(points[-1], [106, 18])
    self.assertGreater(points[9][0] - points[7][0], 6)
    self.assertTrue(all(14 <= y <= 20 for _, y in points))
    for bad in ["glide 60 30 .5 20", "glide 5 5 .4 60 5 0"]:
      with self.assertRaises(ValueError):
        reel["pointer_script"](["point 10 5", bad], None, "160x90")

  @unittest.skipUnless(shutil.which("ffmpeg") and shutil.which("ffprobe"),
                       "needs FFmpeg and ffprobe")
  def test_delivery_and_new_soundtrack(self):
    # A small odd cut with two visits to a source, including its last
    # frame. Neither the capture window nor any external assets are needed.
    with tempfile.TemporaryDirectory() as temp, redirect_stdout(io.StringIO()):
      work = Path(temp)
      source = work / "sign.mp4"
      subprocess.run([*reel["FFMPEG"], "-f", "lavfi", "-i",
                      "color=orange:s=864x1536:r=30:d=2",
                      "-c:v", "libx264", "-preset", "ultrafast", source],
                     check=True)
      opt = SimpleNamespace(audio=None, cut="trip", draft=True, titles=None)
      reel["assemble"](work, {"sign": source}, "tall",
                       timeline(self.book, "trip"), opt, True,
                       "På väg 100%")
      film = work / "trip-tall.mp4"

      def picture():
        return subprocess.check_output([
          *reel["FFMPEG"], "-i", film, "-map", "0:v", "-c", "copy",
          "-f", "hash", "-"])

      before = picture()
      tone = work / "tone.wav"
      subprocess.run([*reel["FFMPEG"], "-f", "lavfi", "-i", "sine=d=1", tone],
                     check=True)
      reel["rescore"](film, "tall", 45, tone)
      self.assertEqual(before, picture())
      probe = subprocess.check_output([
        "ffprobe", "-v", "error", "-show_streams", "-of", "json", film])
      v, a = json.loads(probe)["streams"]
      for key in ("color_space", "color_primaries", "color_transfer"):
        self.assertEqual(v[key], "bt709")
      self.assertEqual((v["nb_frames"], v["pix_fmt"]), ("45", "yuv420p"))
      self.assertEqual((a["codec_name"], a["channels"]), ("aac", 2))
      self.assertAlmostEqual(float(a["duration"]), 1.5, places=2)
      audio = reel["check_edit"](film, "tall", timeline(self.book, "trip"))
      self.assertIn(b"SHA256=", audio)


  @unittest.skipUnless(shutil.which("ffmpeg") and shutil.which("ffprobe"),
                       "needs FFmpeg and ffprobe")
  def test_titles_end_and_phone_copy_keeps_the_score(self):
    with tempfile.TemporaryDirectory() as temp, redirect_stdout(io.StringIO()):
      work = Path(temp)
      source = work / "test.mp4"
      layer = work / "card.mov"
      output = work / "trip-tall.mp4"
      tone = work / "tone.wav"
      ff = reel["FFMPEG"]
      # A very short credit should uncover the rest of the picture.
      subprocess.run([*ff, "-f", "lavfi", "-i", "testsrc2=s=864x1536:r=30",
                      "-frames:v", "18", "-c:v", "libx264", "-preset",
                      "ultrafast", source], check=True)
      subprocess.run([*ff, "-f", "lavfi", "-i", "color=black:s=864x1536:r=30",
                      "-frames:v", "3", "-c:v", "qtrle", "-pix_fmt", "argb",
                      layer], check=True)
      subprocess.run([*ff, "-f", "lavfi", "-i", "sine=d=1", tone], check=True)
      opt = SimpleNamespace(audio=tone, cut="trip", draft=True, titles=layer)
      shots = [("test", 0, 18, 1)]
      reel["assemble"](work, {"test": source}, "tall", shots, opt, False)
      luma = subprocess.check_output([
        *ff, "-i", output, "-an", "-vf", "scale=1:1,format=gray",
        "-c:v", "rawvideo", "-f", "rawvideo", "-"])
      self.assertEqual(len(luma), 18)
      self.assertLess(max(luma[:3]), 5)
      # Sample before the closing fade takes the whole screen to black.
      self.assertGreater(min(luma[3:9]), 50)
      with self.assertRaises(ValueError):
        reel["check_video"](layer, "wide", None)
      self.assertGreater(output.stat().st_size, 60_000)
      smaller = reel["share"](output, "tall", 18, .06)
      self.assertLessEqual(smaller.stat().st_size, 60_000)
      reel["check_video"](smaller, "tall", 18, size=(720, 1280))

      def sound(path):
        return subprocess.check_output(
          [*ff, "-i", path, "-map", "0:a", "-c:a", "copy", "-f", "hash", "-"])

      self.assertEqual(sound(smaller), sound(output))
      with self.assertRaises(ValueError):
        reel["share"](output, "tall", 18, .003)
      copied = reel["share"](output, "tall", 18, 1)
      self.assertEqual(copied.read_bytes(), output.read_bytes())


if __name__ == "__main__":
  unittest.main()
