from contextlib import redirect_stdout
import io
from pathlib import Path
import runpy
import struct
import tempfile
import unittest


tool = Path(__file__).with_name("vulkan-profile")
analyze = runpy.run_path(str(tool))["analyze"]
shader = runpy.run_path(str(tool.with_name("vulkan_shader.py")))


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

    def test_shader_samples(self):
        # Ignore warmup, weight by waves, preserve the carry and distinguish
        # a branch that never ran from one that measured zero ticks.
        def frame(serial, waves, ticks):
            return struct.pack("<QIIQ1008x", serial, waves, waves * 32, ticks)

        report = dict(file="water.lisp", regions=[dict(line=n, source="")
                                                  for n in (0, 241)])
        with tempfile.TemporaryDirectory() as tmp, redirect_stdout(io.StringIO()):
            path = Path(tmp) / "water.vertex.spv"
            Path(str(path) + ".bin").write_bytes(
                frame(3, 3, 2**32) + frame(1, 9, 9) + frame(2, 1, 8))
            shader["summarize"](path, report, [2, 3])
        entry, branch = report["regions"]
        self.assertEqual(entry["lanes"], 128)
        self.assertEqual(entry["ticks_per_wave"], 2**30 + 2)
        self.assertIsNone(branch["ticks_per_wave"])

    def test_nested_lines_overlap(self):
        assembly = f'''OpEntryPoint Vertex %1 "main"
%2 = OpString "{Path(__file__).resolve()}"
%1 = OpFunction %3 None %4
%5 = OpLabel
OpLine %2 1 1
%6 = OpLoad %7 %8
OpLine %2 2 1
%9 = OpLoad %7 %10
OpLine %2 1 1
%11 = OpFAdd %7 %6 %9'''
        with self.assertRaisesRegex(ValueError, "overlapping probes"):
            shader["instrument"](assembly, Path(__file__).name, [2, 1])


if __name__ == "__main__":
    unittest.main()
