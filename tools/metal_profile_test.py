import json
from pathlib import Path
import runpy
import subprocess
import unittest
from unittest.mock import patch


tool = runpy.run_path(str(Path(__file__).with_name("metal-profile")))
records = tool["records"]
ranked_shaders = tool["ranked_shaders"]
compiler_rows = tool["compiler_rows"]


def shader(name, cost, uses):
    return dict(name=name, values=[
        dict(type="string", value="terrain"),
        dict(type="string", value="@rps4"),
        dict(type="percentage", value=cost),
        dict(type="string", value=str(uses)),
    ])


def properties(stage, uses, spill):
    return {"Stage": stage, "Invocations": str(uses), "Instructions": "119",
            "Temp registers": "27", "Texture reads": "4",
            "Spilled bytes": str(spill)}


class MetalProfileTest(unittest.TestCase):
    def test_complete_table_and_multiline_properties(self):
        vertex = shader("vert1", 0, 7)
        fragment = shader("frag0", 8.5, 1)
        page = dict(children=[vertex], totalCount=2)
        full = dict(children=[vertex, fragment], totalCount=2)
        output = "Session 23 created.\n" + json.dumps(page) + "\n"
        rows = ranked_shaders(records(output + json.dumps(full)))
        self.assertEqual([r["id"] for r in rows], ["frag0", "vert1"])
        info = [properties("fragment", 1, 16), properties("vertex", 7, 0)]
        details = "\n".join(json.dumps(p, indent=2) for p in info)
        result = compiler_rows(rows, records(details))
        self.assertEqual([r["spilled_bytes"] for r in result], [16, 0])
        self.assertEqual(result[0]["temp_registers"], 27)
        self.assertEqual(result[1]["cost_percent"], 0)

    def test_rejects_missing_or_misaligned_properties(self):
        table = dict(children=[shader("frag7", 9, 2)], totalCount=1)
        rows = ranked_shaders([table])
        for info in ([], [properties("vertex", 2, 0)],
                     [properties("fragment", 1, 0)]):
            with self.assertRaises(ValueError):
                compiler_rows(rows, info)

    def test_rejects_incomplete_or_failed_profiles(self):
        for data in (dict(children=[shader("comp0", 0, 1)], totalCount=1),
                     dict(children=[shader("frag1", 5, 1)], totalCount=2),
                     dict(success=False, notification="no replay")):
            with self.assertRaises(ValueError):
                ranked_shaders(records(json.dumps(data)))
        with self.assertRaisesRegex(ValueError, "missing trace"):
            list(records("error: missing trace\n"))

    def test_failed_query_releases_its_own_session(self):
        table = dict(children=[shader("frag7", 9, 2)], totalCount=1)
        replies = ["Session 45 created.\n", json.dumps(table),
                   "error: lost device", ""]
        with patch("subprocess.run") as run:
            run.side_effect = [subprocess.CompletedProcess([], 0, stdout=s)
                               for s in replies]
            with self.assertRaisesRegex(ValueError, "lost device"):
                tool["replay"](Path("test.gputrace"))
            self.assertIn("info frag7 --all", run.call_args_list[2][0][0])
            self.assertEqual(run.call_args[0][0],
                             ["gpudebug", "--terminate", "45"])


if __name__ == "__main__":
    unittest.main()
