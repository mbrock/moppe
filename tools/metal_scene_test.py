from pathlib import Path
import runpy
import unittest


tool = Path(__file__).with_name("metal-scene")
report = runpy.run_path(str(tool))["submission_report"]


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
