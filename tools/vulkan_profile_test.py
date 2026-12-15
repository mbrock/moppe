import io
from pathlib import Path
import runpy
import unittest


tool = Path(__file__).with_name("vulkan-profile")
analyze = runpy.run_path(str(tool))["analyze"]


class VulkanProfileTest(unittest.TestCase):
    def test_frame_budget_and_trace(self):
        # Slots retire out of order. The clock wraps during the second
        # scene pass, and the next frame has no scene pass at all.
        report, events = analyze(io.StringIO(
            "8\t0.5\n"
            "5\t10\t16\tpresent\n"
            "3\t40\t90\tloading\n"
            "4\t251\t254\tscene\n"
            "4\t255\t4\tscene\n"
            "4\t5\t8\tpresent\n"), 2)
        self.assertEqual(report["span"], dict(mean_ms=4.75, median_ms=4.75,
                                              p95_ms=6.5))
        self.assertEqual(report["passes"], [
            dict(label="present", mean_ms=2.25, median_ms=2.25, p95_ms=3),
            dict(label="scene", mean_ms=2, median_ms=2, p95_ms=4),
        ])
        self.assertEqual([e["ts"] for e in events], [0, 2000, 5000, 7500])
        self.assertEqual([e["dur"] for e in events], [1500, 2500, 1500, 3000])

    def test_missing_submission(self):
        ticks = "8\t1\n1\t0\t1\tpresent\n3\t2\t3\tpresent\n"
        with self.assertRaisesRegex(ValueError, "frame 2"):
            analyze(io.StringIO(ticks), 2)


if __name__ == "__main__":
    unittest.main()
