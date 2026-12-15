import sys
import tempfile
import threading
import time
import unittest
from pathlib import Path

from gpu_queue import Queue

# Hold the first ticket until cancelled. The second checks that the first
# process no longer exists before writing its result.
CAPTURE = """
import os, sys, time
from pathlib import Path
path = Path(sys.argv[1])
if path.name == 'first':
    (path / 'pid').write_text(str(os.getpid()))
    time.sleep(30)
if path.name == 'second':
    pid = int((path.parent / 'first/pid').read_text())
    assert not Path(f'/proc/{pid}').exists()
(path / 'result').mkdir()
for name in ('capture.mp4', 'capture.png'):
    (path / 'result' / name).write_bytes(b'data')
print('NHAL renderer on Vulkan (' + sys.argv[3] + ')')
"""


class QueueTest(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)
        self.queue = Queue(self.root, [sys.executable, "-c", CAPTURE])
        self.addCleanup(self.queue.lock.close)
        self.spec = {
            "scene": "hardware",
            "base": "base",
            "seconds": 1,
            "size": "640x360",
        }

    def test_replay_and_ownership(self):
        q = self.queue
        job = q.submit("A", "id", self.spec, b"")
        self.assertEqual(job, q.submit("A", "id", self.spec, b""))
        with self.assertRaises(ValueError):
            q.submit("A", "id", dict(self.spec, seconds=3), b"")
        with self.assertRaises(KeyError):
            q.cancel("B", "id")
        with self.assertRaises(KeyError):
            q.lookup("B", "id")
        self.assertEqual(q.cancel("A", "id")["state"], "cancelled")
        self.assertFalse(q.active())

    def test_restart(self):
        q = self.queue
        for key in ("running", "waiting"):
            q.submit("A", key, self.spec, b"")
        q.save(dict(q.jobs["running"], state="running"))
        q.lock.close()
        recovered = Queue(self.root, q.command)
        self.addCleanup(recovered.lock.close)
        self.assertEqual(recovered.jobs["running"]["state"], "failed")
        self.assertEqual([j["id"] for j in recovered.active()], ["waiting"])

    def test_deadline(self):
        q = self.queue
        q.timeout = 0.25
        q.submit("A", "first", self.spec, b"")
        q.execute(q.jobs["first"])
        self.assertEqual(q.jobs["first"]["state"], "timeout")
        self.assertFalse(q.active())

    def test_handoff(self):
        q = self.queue
        q.submit("A", "first", self.spec, b"")
        q.submit("B", "second", self.spec, b"")
        q.submit("C", "software", dict(self.spec, scene="llvmpipe"), b"")
        worker = threading.Thread(target=q.run, daemon=True)
        worker.start()
        deadline = time.monotonic() + 5
        while not (self.root / "first/pid").exists():
            self.assertLess(time.monotonic(), deadline)
            time.sleep(0.02)
        self.assertEqual(q.jobs["second"]["state"], "queued")
        q.cancel("A", "first")
        while q.active():
            self.assertLess(time.monotonic(), deadline)
            time.sleep(0.02)
        self.assertEqual(q.jobs["first"]["state"], "cancelled")
        self.assertLessEqual(q.jobs["first"]["finished"], q.jobs["second"]["started"])
        self.assertEqual(q.jobs["second"]["state"], "done")
        self.assertEqual(q.jobs["software"]["state"], "failed")


if __name__ == "__main__":
    unittest.main()
