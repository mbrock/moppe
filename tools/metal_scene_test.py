from pathlib import Path
import runpy
import unittest


tool = Path(__file__).with_name("metal-scene")
functions = runpy.run_path(str(tool))
report = functions["submission_report"]
presentations = functions["presentation_report"]


class MetalSceneTest(unittest.TestCase):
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
