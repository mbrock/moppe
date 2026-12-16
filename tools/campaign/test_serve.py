"""Campaign provenance tests. No network, repository or server required."""

import json
import runpy
import subprocess
import tempfile
import unittest
from pathlib import Path
from unittest.mock import Mock, patch

DASH = runpy.run_path(str(Path(__file__).with_name("serve")))
G = DASH["run"].__globals__
HERE, TEMPLE = DASH["HERE"], DASH["TEMPLE"]
A, B, C, D, E, F = [c * 40 for c in "abcdef"]


class Campaign(unittest.TestCase):
    def test_remote_filters_paths_titles_and_unpublished_commits(self):
        # Exercise the actual remote filter with a synthetic Git command.
        git = r'''
git() {
  case "$*" in
    *"log -g "*) printf '%s\n' "$LOG";;
    *"rev-list "*) printf '%s\n' "$PUBLIC";;
    *"status "*) printf '%s\n' "$CHANGES";;
    *) exit 1;;
  esac
}
'''
        log = "\n".join([
            f"{A}\t100\trebase (pick): gait",
            f"{B}\t100\tcommit: gait",
            f"{C}\t101\trebase (pick): gait",
            f"{D}\t102\tcommit: unpublished",
            f"{E}\t103\tmerge master: Fast-forward",
            f"{F}\t104\tcommit (amend): pose",
        ])
        with tempfile.TemporaryDirectory() as home:
            (Path(home) / "src/moppe").mkdir(parents=True)
            env = dict(HOME=home, LOG=log, PUBLIC="\n".join((A, C, E, F)),
                       CHANGES=" M moppe/game/avatar.cc\nA  tests/gait.cc")
            out = subprocess.check_output(
                ["sh", "-c", git + DASH["TEMPLE_QUERY"]], text=True, env=env)
        self.assertEqual(out.splitlines(), [A, F, "work 2 10010"])

    def test_full_hash_and_upstream_required_for_temple(self):
        with patch.dict(G, run=Mock(side_effect=[B, A])):
            labels = DASH["origins"]([D[:8]], {A, C})
        url = DASH["AMP_LINK"] + "T-" + "0" * 36
        def row(oid, trailer=""):
            return "\x1f".join((oid, oid[:8], "now", "title", trailer)) + "\x1e"
        data = (row(A) + row(B) + row(C) + row(D) + row(A[:8] + E[8:]) +
                row(B, url) + row(F, "elsewhere/" + url.split("/")[-1]))
        with patch.dict(G, run=lambda *a: data):
            items = list(DASH["commits"]("HEAD", labels))
        self.assertEqual([x["source"] for x in items],
                         [TEMPLE, HERE, "Git", HERE, "Git", "Amp", "Git"])
        self.assertEqual(items[5]["href"], url)

    def test_opt_in_and_last_good_sample(self):
        call = Mock(side_effect=[A + "\nwork 2 10010",
                                              "bad output", OSError()])
        with patch.dict(G, run=call):
            DASH["Feed"]().refresh_temple()
            call.assert_not_called()
            feed = DASH["Feed"](temple=True)
            feed.refresh_temple()
            self.assertEqual(feed.temple["status"], "Connected")
            self.assertEqual(feed.temple["areas"],
                             ["Body & animation", "Tests"])
            checked = feed.temple["checked"]
            for _ in range(2):
                feed.refresh_temple()
                self.assertEqual(feed.temple["status"], "Unavailable")
                self.assertEqual(feed.temple["checked"], checked)
                self.assertEqual(feed.temple_ids, {A})

    def test_snapshot_shows_three_recent_public_commits_once(self):
        feed = DASH["Feed"](temple=True)
        feed.pending = True  # No background thread.
        feed.temple_ids = {F}
        def log(rev, labels, incoming=False):
            return [dict(id=str(n), source=TEMPLE if n >= 9 else HERE,
                         incoming=incoming) for n in
                    ([14] if incoming else range(1, 13))]
        shell = Mock(side_effect=["master", "a" * 8, "0 1"])
        with patch.object(Path, "read_text", return_value="{}"), patch.dict(
                G, commits=log, origins=lambda *a: {}, run=shell):
            state = json.loads(feed.snapshot())
        rows = state["temple"]["commits"]
        self.assertEqual([r["id"] for r in rows], ["14", "9", "10"])
        self.assertTrue(rows[0]["incoming"])
        self.assertEqual(len(state["git"]["commits"]), 11)
        self.assertNotIn(F, json.dumps(state))


if __name__ == "__main__":
    unittest.main()
