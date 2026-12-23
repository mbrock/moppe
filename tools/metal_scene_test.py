import csv
from pathlib import Path
import runpy
import tempfile
import unittest


tool = Path(__file__).with_name("metal-scene")
functions = runpy.run_path(str(tool))
report = functions["submission_report"]
presentations = functions["presentation_report"]


class MetalSceneTest(unittest.TestCase):
    def test_fullscreen_rides_can_adapt_to_the_actual_display(self):
        setup = functions["scene_options"]
        env = {}
        self.assertIn("--windowed", setup("ride", "960x540", env))
        self.assertEqual(env["MOPPE_PIXELDENSITY"], "2")
        for scene in ("ride", "trailhead", "rally-start", "rally", "shuttle"):
            env = {}
            options = setup(scene, None, env)
            self.assertIn("--inactive", options)
            self.assertIn("--fullscreen", options)
            self.assertNotIn("--window-size", options)
            self.assertNotIn("MOPPE_PIXELDENSITY", env)
            self.assertEqual(options[options.index("--world-size") + 1], "80")
        env = {"MOPPE_PIXELDENSITY": "1"}
        setup("ride", None, env)
        self.assertEqual(env["MOPPE_PIXELDENSITY"], "1")

    def test_fixed_scene_uses_wall_time_and_excludes_warmup_size(self):
        samples = [(300, "0x0", "hardware")]
        for frame in range(600):
            # One long interval in ten. The simulation always steps 1/60 s.
            dt = 32000 if frame % 10 == 0 else 16000
            samples.append((samples[-1][0] + dt, "1280x720", "shader"))
        result = report(samples, adaptive=False)
        self.assertEqual(result["scene_frames"], {"1280x720": 600})
        self.assertEqual(result["resolve_frames"], {"shader": 600})
        self.assertEqual(result["mean_scene_pixels"], 1280 * 720)
        cadence = result["submission"]
        self.assertAlmostEqual(cadence["fps"], 1000 / 17.6)
        self.assertEqual(cadence["median_ms"], 16)
        self.assertEqual(cadence["p95_ms"], 32)
        self.assertEqual(cadence["over_20ms_frames"], 60)

    def test_long_ride_includes_late_misses_and_requires_every_frame(self):
        samples = [(i * 16667, "1152x694", "shader") for i in range(1781)]
        for _ in range(20):
            samples.append((samples[-1][0] + 33333, "1152x694", "shader"))
        result = report(samples, adaptive=False, frames=1800)
        self.assertEqual(result["scene_frames"], {"1152x694": 1800})
        cadence = result["submission"]
        self.assertEqual(cadence["frames"], 1800)
        self.assertEqual(cadence["p95_ms"], 16.667)
        self.assertEqual(cadence["p99_ms"], 33.333)
        self.assertEqual(cadence["max_ms"], 33.333)
        self.assertEqual(cadence["over_20ms_frames"], 20)
        with self.assertRaisesRegex(ValueError, "incomplete"):
            report(samples[:-1], adaptive=False, frames=1800)

    def test_presentation_is_matched_by_serial_including_the_start(self):
        seen = {18: 99999, 17: 66666, 16: 50000, 15: 33333, 14: 0}
        cadence = presentations([15, 16, 17, 18], seen)
        self.assertEqual(cadence["frames"], 3)
        self.assertEqual(cadence["over_20ms_frames"], 1)
        self.assertEqual(cadence["max_ms"], 33.333)
        self.assertAlmostEqual(cadence["fps"], 3000000 / 66666)
        self.assertEqual(presentations([14, 15, 16], seen),
                         {"missing_timestamps": 1})
        self.assertEqual(presentations([17, 18, 19], seen),
                         {"missing_timestamps": 1})
        with self.assertRaisesRegex(ValueError, "non-consecutive"):
            presentations([15, 17, 18], seen)

    def test_display_clock_never_fills_a_gap_or_reorders_samples(self):
        serials = [122, 123, 124]
        self.assertEqual(presentations(serials, {}), {})
        self.assertEqual(presentations(serials, {122: 17, 124: 50}),
                         {"missing_timestamps": 1})
        for last in (32, 33):
            times = {122: 17, 123: 33, 124: last}
            self.assertEqual(presentations(serials, times),
                             {"non_increasing_timestamps": 1})

    def test_work_passes_and_presentation_share_the_submission_serial(self):
        # The newer slot completed first. A pass can occur twice, even
        # with other work in between. The warmup is a boundary only.
        log = [
            "moppe: Metal passes 43 scene, resumed=3.1",
            "moppe: Metal passes 42 blur=0.25 sun shadow=1.2 blur=0.15",
            "moppe: Metal work 42 1100 1200 5100 5800 6000 16000 us",
            "moppe: Metal work 41 100 200 300 500 700 5500 us",
            "moppe: Metal work 43 6000 6100 11800 12600 16000 33000 us",
        ]
        samples = [(t, "1152x694", "shader") for t in (1000, 5900, 12700)]
        seen = {41: 23333, 42: 40000, 43: 73333}
        with tempfile.TemporaryDirectory() as path:
            out = Path(path)
            (out / "game.log").write_text("\n".join(log))
            gpu = functions["write_costs"](out, [41, 42, 43], samples, seen)
            with (out / "frames.csv").open() as stream:
                a, b = csv.DictReader(stream)
        self.assertEqual(gpu["frames"], 2)
        self.assertEqual(gpu["mean_ms"], 13.5)
        self.assertEqual(gpu["over_60hz_frames"], 1)
        self.assertEqual(gpu["missing_counters"], 0)
        self.assertEqual(gpu["missing_feedback"], 0)
        self.assertEqual(float(a["pass_ms/blur"]), .4)
        self.assertEqual(float(a["pass_ms/sun shadow"]), 1.2)
        self.assertEqual(float(a["gpu_gap_ms"]), .5)
        self.assertEqual(float(a["slot_ms"]), .1)
        self.assertEqual(float(a["drawable_ms"]), 3.9)
        self.assertEqual(float(a["encode_ms"]), .7)
        self.assertEqual(float(a["gpu_ms"]), 10)
        self.assertEqual(float(a["display_wait_ms"]), 24)
        self.assertEqual(float(b["pass_ms/scene, resumed"]), 3.1)
        self.assertEqual(float(b["display_ms"]), 33.333)
        self.assertEqual(float(b["queue_ms"]), 3.4)
        self.assertEqual(float(b["gpu_gap_ms"]), 0)

    def test_feedback_holes_do_not_shift_neighbouring_frames(self):
        log = ["moppe: Metal passes 2 scene=9",
               "moppe: Metal work 3 400 500 600 700 900 1900 us"]
        samples = [(i * 300, "1152x694", "shader") for i in range(1, 4)]
        a, b = functions["frame_costs"](log, [1, 2, 3], samples, {3: 2100})
        self.assertNotIn("gpu_ms", a)
        self.assertEqual(a["pass_ms/scene"], 9)
        self.assertNotIn("pass_ms/scene", b)
        self.assertNotIn("gpu_gap_ms", b)
        self.assertNotIn("display_ms", b)
        self.assertEqual(b["gpu_ms"], 1)
        self.assertEqual(b["display_wait_ms"], .2)

    def test_a_long_interval_can_follow_a_run_of_expensive_frames(self):
        serials = list(range(13))
        samples = [(i * 17000, "1152x694", "hardware") for i in serials]
        seen = {i: i * 16667 + (16667 if i >= 9 else 0) for i in serials}
        log = []
        for i in serials:
            if i == 10:
                continue
            start = i * 20000
            end = start + (18000 if 1 <= i <= 8 else 10000)
            log.append(f"moppe: Metal work {i} 0 0 0 0 {start} {end} us")
        with tempfile.TemporaryDirectory() as path:
            out = Path(path)
            (out / "game.log").write_text("\n".join(log))
            gpu = functions["write_costs"](out, serials, samples, seen)
            with (out / "frames.csv").open() as stream:
                rows = list(csv.DictReader(stream))
        self.assertEqual(gpu["long_intervals_with_history"], 1)
        self.assertEqual(gpu["long_intervals_after_gpu_overrun"], 1)
        self.assertEqual(rows[7]["prior_8_gpu_ms"], "")
        self.assertEqual(float(rows[8]["prior_8_gpu_ms"]), 18)
        self.assertEqual(float(rows[8]["gpu_ms"]), 10)
        self.assertEqual(rows[10]["prior_8_gpu_ms"], "")

    def test_counts_changes_inside_the_reporting_window(self):
        samples = [(t * 16000, "880x530", "shader") for t in range(601)]
        samples[50] = (50 * 16000, "960x578", "hardware")
        result = report(samples, adaptive=True)
        self.assertEqual(result["scene_frames"], {"880x530": 599, "960x578": 1})
        self.assertEqual(result["resolve_frames"], {"shader": 599, "hardware": 1})
        self.assertEqual(result["mean_scene_pixels"],
                         (599 * 880 * 530 + 960 * 578) / 600)
        with self.assertRaisesRegex(ValueError, "changed"):
            report(samples, adaptive=False)

    def test_rejects_incomplete_or_repeated_timestamps(self):
        samples = [(t * 16000, "880x530", "shader") for t in range(600)]
        for sequence in [samples, samples + [samples[-1]]]:
            with self.assertRaisesRegex(ValueError, "incomplete"):
                report(sequence, adaptive=True)


if __name__ == "__main__":
    unittest.main()
