import contextlib
import json
import os
import runpy
import subprocess
import sys
import tempfile
import threading
import time
import unittest
from pathlib import Path
from unittest.mock import patch

from gpu_deck import battery_blocks, moppe_is_playing, play_blocks
from gpu_devices import (
    CPU_CAPS,
    CPU_HOSTS,
    DECK_CAPS,
    DEVICE_NAMES,
    RELAY_HOSTS,
    STEAM_DECK_HOSTS,
)
from gpu_paths import spool_root
from gpu_pending import Pending
from gpu_queue import Queue, result_names, validate_outputs
from gpu_schedule import DEVICES, pick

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

RUN = """
import json, sys
from pathlib import Path
job = Path(sys.argv[1])
spec = json.loads((job / 'job.json').read_text())['spec']
assert spec['kind'] == 'run'
(job / 'pid').write_text(str(__import__('os').getpid()))
out = job / 'result'
out.mkdir()
for name in spec['outputs']:
    path = out / name
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(b'data')
print('ran', ' '.join(spec['command']))
"""


class RecordingBaseTest(unittest.TestCase):
    def test_warm_build_requires_matching_shell(self):
        client = runpy.run_path(str(Path(__file__).with_name("gpu")))
        with tempfile.TemporaryDirectory() as root, contextlib.chdir(root):
            def git(*args):
                return subprocess.check_output(
                    ["git", *args], text=True
                ).strip()

            git("init", "-q")
            git("config", "user.name", "test")
            git("config", "user.email", "test@example.org")
            lock = Path("flake.lock")
            lock.write_text("old")
            git("add", "flake.lock")
            git("commit", "-qm", "warm")
            warm = git("rev-parse", "HEAD")
            inventory = Path("queue.json")
            inventory.write_text(json.dumps({"base": warm}))
            git("commit", "--allow-empty", "-qm", "same tools")
            git("update-ref", "refs/remotes/origin/master", "HEAD")
            self.assertEqual(client["recording_base"](None, inventory), warm)
            lock.write_text("new")
            git("commit", "-qam", "new compiler")
            git("update-ref", "refs/remotes/origin/master", "HEAD")
            self.assertEqual(client["recording_base"](None, inventory),
                             git("rev-parse", "HEAD"))


class RecordSlotTest(unittest.TestCase):
    def test_waits_across_processes_and_releases_on_exit(self):
        with tempfile.TemporaryDirectory() as home:
            slot = Path(__file__).with_name("record-slot")
            args = [sys.executable, slot, sys.executable, "-c"]
            env = dict(os.environ, HOME=home)
            script = "print('ready', flush=True); input()"
            with subprocess.Popen(
                [*args, script], env=env, stdin=subprocess.PIPE,
                stdout=subprocess.PIPE, text=True
            ) as first:
                try:
                    self.assertEqual(first.stdout.readline().strip(), "ready")
                    with subprocess.Popen(
                        [*args, "print('done')"], env=env,
                        stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True
                    ) as second:
                        try:
                            self.assertIn("waiting", second.stderr.readline())
                            self.assertIsNone(second.poll())
                            first.kill()
                            first.wait(timeout=5)
                            self.assertEqual(second.communicate(timeout=5)[0],
                                             "done\n")
                            self.assertEqual(second.returncode, 0)
                        finally:
                            if second.poll() is None:
                                second.kill()
                finally:
                    if first.poll() is None:
                        first.kill()


class QueueTest(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name) / "jobs"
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

    def test_pause_requeues_until_idle(self):
        q = self.queue
        q.metal = True
        spec = dict(self.spec, kind="record")
        q.submit("orb", "first", spec, b"")
        q.submit("local", "second", spec, b"")
        threading.Thread(target=q.run, daemon=True).start()
        deadline = time.monotonic() + 5
        while not (self.root / "first/pid").exists():
            self.assertLess(time.monotonic(), deadline)
            time.sleep(0.02)
        with q.changed:
            q.hold.write_text(str(time.time() + 3600))
            q.changed.notify_all()
        while q.jobs["first"]["state"] != "queued":
            self.assertLess(time.monotonic(), deadline)
            time.sleep(0.02)
        with q.changed:
            self.assertEqual([j["id"] for j in q.active()], ["first", "second"])
            self.assertNotIn("started", q.jobs["second"])
            pid = int((self.root / "first/pid").read_text())
            self.assertFalse(Path(f"/proc/{pid}").exists())
            self.assertTrue(q.paused())
            q.hold.write_text("1")
            with patch.object(q, "idle_seconds", return_value=599):
                self.assertTrue(q.paused())
            with patch.object(q, "idle_seconds", return_value=600):
                self.assertFalse(q.paused())
            self.assertFalse(q.hold.exists())
            q.cancel("orb", "first")
            q.cancel("local", "second")

    def test_profile_requires_the_shader_export(self):
        q = self.queue
        q.metal = True
        q.command = [
            sys.executable,
            "-c",
            """
import sys
from pathlib import Path
out = Path(sys.argv[1]) / 'result'
out.mkdir()
assert sys.argv[-1] == 'metal-profile'
print('NHAL renderer on Metal 4 (Apple M5)')
for name in ('timings.json', 'view.png', 'shaders.json'):
    if name != 'shaders.json' or out.parent.name == 'complete':
        (out / name).write_bytes(b'data')
""",
        ]
        for key in ("partial", "complete"):
            q.submit("local", key, dict(self.spec, kind="metal-profile"), b"")
            q.execute(q.jobs[key])
        self.assertEqual(q.jobs["partial"]["state"], "failed")
        self.assertEqual(q.jobs["complete"]["state"], "done")
        self.assertEqual(q.jobs["complete"]["device"], "Apple M5")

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

    def test_run_job_skips_renderer_line(self):
        q = self.queue
        q.run_command = [sys.executable, "-c", RUN]
        spec = {
            "kind": "run",
            "nix": "job",
            "base": "",
            "command": ["true"],
            "outputs": ["metrics.json", "frames/out.png"],
            "disk_mb": 256,
            "memory_mb": 512,
            "scene": "bench",
            "sha256": "0" * 64,
            "input_names": [],
            "has_source": True,
        }
        q.submit("ssh:agent", "run1", spec, b"", source=b"fake")
        self.assertEqual(result_names(spec), ("metrics.json", "frames/out.png"))
        q.execute(q.jobs["run1"])
        self.assertEqual(q.jobs["run1"]["state"], "done")
        self.assertTrue((self.root / "run1/result/frames/out.png").is_file())

    def test_run_job_requires_declared_outputs(self):
        q = self.queue
        q.run_command = [
            sys.executable,
            "-c",
            """
import json, sys
from pathlib import Path
job = Path(sys.argv[1])
(job / 'result').mkdir()
(job / 'result' / 'only.json').write_bytes(b'x')
""",
        ]
        spec = {
            "kind": "run",
            "nix": "moppe",
            "base": "a" * 40,
            "command": ["echo"],
            "outputs": ["only.json", "missing.json"],
            "disk_mb": 256,
            "memory_mb": 512,
            "scene": "run",
            "sha256": "1" * 64,
            "input_names": [],
            "has_source": False,
        }
        q.submit("ssh:agent", "run2", spec, b"")
        q.execute(q.jobs["run2"])
        self.assertEqual(q.jobs["run2"]["state"], "failed")

    def test_low_disk_keeps_jobs_queued(self):
        q = self.queue
        q.submit("A", "waiting", self.spec, b"")
        with patch.object(q, "disk_ok", return_value=False):
            worker = threading.Thread(target=q.run, daemon=True)
            worker.start()
            time.sleep(0.2)
            self.assertEqual(q.jobs["waiting"]["state"], "queued")
            self.assertNotIn("started", q.jobs["waiting"])
            q.cancel("A", "waiting")

    def test_validate_outputs_rejects_traversal(self):
        with self.assertRaises(ValueError):
            validate_outputs(["../escape"])
        with self.assertRaises(ValueError):
            validate_outputs(["/abs"])
        self.assertEqual(validate_outputs(["a/b.json"]), ("a/b.json",))


class GateHelpTest(unittest.TestCase):
    def test_gpuq_help(self):
        tool = Path(__file__).with_name("gpuq")
        out = subprocess.check_output([sys.executable, tool, "--help"], text=True)
        self.assertIn("Tailscale", out)
        self.assertIn("--require", out)
        gate = Path(__file__).with_name("gpu-ssh-gate")
        completed = subprocess.run(
            [sys.executable, gate], capture_output=True, text=True
        )
        self.assertNotEqual(completed.returncode, 0)
        self.assertIn("CLIENT_ID", completed.stderr)


class ScheduleTest(unittest.TestCase):
    def _host(self, name, caps, *, accepting=True, paused=None, jobs=None, updated=None):
        return {
            "host": name,
            "capabilities": caps,
            "accepting": accepting,
            "updated": time.time() if updated is None else updated,
            "jobs": jobs or [],
            "paused_until": paused,
        }

    def test_wait_for_yawl_does_not_claim_chapel(self):
        now = time.time()
        chapel = self._host("chapel", ["record", "run", "vulkan"], updated=now)
        temple = self._host(
            "temple",
            ["record", "run", "metal"],
            accepting=False,
            paused=now + 3600,
            updated=now,
        )
        yawl = self._host(
            "yawl",
            ["run", "metal", "ray-tracing", "metal-profile"],
            updated=now,
        )
        self.assertEqual(
            pick([chapel, temple, yawl], ["metal-profile"])["host"], "yawl"
        )
        # Generic Metal must not pin to a paused Mac while another may wake.
        self.assertIsNone(pick([chapel, temple], ["metal"]))
        self.assertEqual(
            pick([chapel, temple], ["metal"], device="temple", allow_paused=True)[
                "host"
            ],
            "temple",
        )
        self.assertIsNone(pick([chapel], ["metal-profile"]))
        self.assertIsNone(pick([dict(yawl, updated=0)], ["metal-profile"]))

    def test_cpu_hosts_need_explicit_opt_in(self):
        now = time.time()
        chapel = self._host("chapel", ["record", "run", "vulkan"], updated=now)
        swa = self._host(
            "swa", ["run", "cpu", "linux", "x86_64-linux"], updated=now
        )
        igloo = self._host(
            "igloo", ["run", "cpu", "linux", "x86_64-linux"], updated=now
        )
        squire = self._host(
            "squire", ["run", "cpu", "linux", "aarch64-linux"], updated=now
        )
        temple = self._host("temple", ["record", "run", "metal"], updated=now)
        # Generic run/vulkan/metal must not steal shared builders.
        self.assertEqual(
            pick([chapel, swa, igloo, squire, temple], ["run", "vulkan"])["host"],
            "chapel",
        )
        self.assertEqual(
            pick([chapel, swa, temple], ["run", "metal"])["host"], "temple"
        )
        self.assertIsNone(pick([swa, igloo, squire], ["run"]))
        self.assertEqual(
            pick([swa, igloo, squire], ["run", "cpu"])["host"], "swa"
        )
        self.assertEqual(
            pick([swa, igloo, squire], ["run", "x86_64-linux"])["host"], "swa"
        )
        self.assertEqual(
            pick([swa, igloo, squire], ["run", "aarch64-linux"])["host"], "squire"
        )
        self.assertEqual(
            pick([swa, igloo], ["run"], device="igloo")["host"], "igloo"
        )
        self.assertEqual(DEVICES, DEVICE_NAMES)
        self.assertEqual(CPU_HOSTS, frozenset({"swa", "igloo", "squire"}))
        self.assertTrue(CPU_CAPS <= frozenset({"cpu", "linux", "x86_64-linux", "aarch64-linux"}))
        self.assertTrue(
            {"temple", "yawl", "swa", "igloo", "squire", "gokart"} <= RELAY_HOSTS
        )

    def test_gokart_needs_steam_deck_opt_in(self):
        now = time.time()
        chapel = self._host("chapel", ["record", "run", "vulkan"], updated=now)
        gokart = self._host(
            "gokart",
            ["run", "vulkan", "steam-deck", "record"],
            updated=now,
        )
        self.assertEqual(
            pick([chapel, gokart], ["run", "vulkan"])["host"], "chapel"
        )
        self.assertIsNone(pick([gokart], ["run", "vulkan"]))
        self.assertEqual(
            pick([chapel, gokart], ["run", "steam-deck", "vulkan"])["host"],
            "gokart",
        )
        self.assertEqual(
            pick([gokart], ["run"], device="gokart")["host"], "gokart"
        )
        self.assertEqual(STEAM_DECK_HOSTS, frozenset({"gokart"}))
        self.assertEqual(DECK_CAPS, frozenset({"steam-deck"}))


class PendingTest(unittest.TestCase):
    def _spool_hosts(self, spool):
        for name in ("temple", "yawl", "swa", "igloo", "squire", "gokart"):
            (spool / name / "in").mkdir(parents=True)
            (spool / name / "out").mkdir(parents=True)

    def test_defer_then_forward_when_accepting(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        root = Path(temp.name)
        spool = root / "spool"
        self._spool_hosts(spool)
        pending = Pending(root / "pending", spool)
        self.addCleanup(pending.lock.close)
        ticket = "a" * 32
        req = {
            "action": "run",
            "ticket": ticket,
            "nonce": ticket,
            "command": ["true"],
            "outputs": ["out.txt"],
            "nix": "host",
        }
        job = pending.submit("ssh:bot", ticket, ["run", "metal"], req)
        self.assertEqual(job["state"], "waiting")
        # Offline yawl / paused temple: still waiting.
        pending.forward_once()
        self.assertEqual(pending.jobs[ticket]["state"], "waiting")
        (spool / "temple" / "queue.json").write_text(
            json.dumps(
                {
                    "host": "temple",
                    "capabilities": ["run", "metal"],
                    "accepting": True,
                    "updated": time.time(),
                    "jobs": [],
                    "base": "b" * 40,
                }
            )
        )
        pending.forward_once()
        self.assertEqual(pending.jobs[ticket]["state"], "forwarded")
        self.assertEqual(pending.jobs[ticket]["forwarded_to"], "temple")
        self.assertTrue((spool / "temple" / "in" / f"{ticket}.req").exists())
        self.assertEqual(pending.cancel("ssh:bot", ticket)["state"], "cancelling")

    def test_cpu_ticket_forwards_to_swa_not_macs(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        root = Path(temp.name)
        spool = root / "spool"
        self._spool_hosts(spool)
        pending = Pending(root / "pending", spool)
        self.addCleanup(pending.lock.close)
        ticket = "b" * 32
        req = {
            "action": "run",
            "ticket": ticket,
            "nonce": ticket,
            "command": ["uname"],
            "outputs": ["out.txt"],
            "nix": "job",
        }
        pending.submit("ssh:bot", ticket, ["run", "cpu", "x86_64-linux"], req)
        (spool / "temple" / "queue.json").write_text(
            json.dumps(
                {
                    "host": "temple",
                    "capabilities": ["run", "metal"],
                    "accepting": True,
                    "updated": time.time(),
                    "jobs": [],
                }
            )
        )
        pending.forward_once()
        self.assertEqual(pending.jobs[ticket]["state"], "waiting")
        (spool / "swa" / "queue.json").write_text(
            json.dumps(
                {
                    "host": "swa",
                    "capabilities": ["run", "cpu", "linux", "x86_64-linux"],
                    "accepting": True,
                    "updated": time.time(),
                    "jobs": [],
                }
            )
        )
        pending.forward_once()
        self.assertEqual(pending.jobs[ticket]["forwarded_to"], "swa")
        self.assertTrue((spool / "swa" / "in" / f"{ticket}.req").exists())

    def test_deck_ticket_waits_offline_then_forwards(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        root = Path(temp.name)
        spool = root / "spool"
        self._spool_hosts(spool)
        pending = Pending(root / "pending", spool)
        self.addCleanup(pending.lock.close)
        ticket = "c" * 32
        req = {
            "action": "deck-deploy",
            "ticket": ticket,
            "nonce": ticket,
            "scene": "ride",
            "seconds": 2,
            "size": "640x360",
        }
        pending.submit(
            "ssh:bot", ticket, ["steam-deck"], req, device="gokart"
        )
        pending.forward_once()
        self.assertEqual(pending.jobs[ticket]["state"], "waiting")
        (spool / "gokart" / "queue.json").write_text(
            json.dumps(
                {
                    "host": "gokart",
                    "capabilities": ["run", "vulkan", "steam-deck", "record"],
                    "accepting": True,
                    "updated": time.time(),
                    "jobs": [],
                }
            )
        )
        pending.forward_once()
        self.assertEqual(pending.jobs[ticket]["forwarded_to"], "gokart")
        self.assertTrue((spool / "gokart" / "in" / f"{ticket}.req").exists())


class MetalRunnerTest(unittest.TestCase):
    def test_watcher_survives_without_outer_exec(self):
        text = Path(__file__).with_name("gpu-run-metal").read_text()
        self.assertIn("cleanup()", text)
        self.assertIn("sandbox-exec", text)
        self.assertIn("gpu-metal.sb", text)
        self.assertNotIn('exec "$here/record-slot"', text)
        self.assertIn('"$here/record-slot"', text)


class LinuxRunnerTest(unittest.TestCase):
    def test_gpu_mounts_are_optional_and_bwrap_overridable(self):
        text = Path(__file__).with_name("gpu-run").read_text()
        self.assertIn("MOPPE_BWRAP", text)
        self.assertIn('[[ -e /run/opengl-driver ]]', text)
        self.assertIn('[[ -e /dev/dri ]]', text)
        self.assertNotIn(
            "--ro-bind /run/opengl-driver /run/opengl-driver\n"
            "  --ro-bind /usr/bin/env",
            text,
        )


class DeckRunnerTest(unittest.TestCase):
    def test_deck_runner_avoids_player_cache_and_system_nix(self):
        text = Path(__file__).with_name("gpu-run-deck").read_text()
        self.assertIn("MOPPE_BWRAP", text)
        self.assertIn("--setenv MOPPE_CACHE_DIR /cache", text)
        self.assertNotIn("--ro-bind /nix/store", text)
        self.assertIn("gpu-deck-deploy", Path(__file__).with_name("gpu-deck-deploy").read_text())
        deploy = Path(__file__).with_name("gpu-deck-deploy").read_text()
        self.assertIn("player_cache", deploy)
        self.assertIn("moppe.next", deploy)


class DeckHelpersTest(unittest.TestCase):
    def test_battery_blocks_only_when_unplugged_and_low(self):
        with patch("gpu_deck.read_battery", return_value=(5, "Charging")):
            self.assertIsNone(battery_blocks())
        with patch("gpu_deck.read_battery", return_value=(5, "Discharging")):
            self.assertIn("battery 5%", battery_blocks())
        with patch("gpu_deck.read_battery", return_value=(50, "Discharging")):
            self.assertIsNone(battery_blocks())

    def test_play_blocks_when_moppe_cmdline_matches(self):
        with patch("gpu_deck.moppe_is_playing", return_value=True):
            self.assertIn("running", play_blocks())
        with patch("gpu_deck.moppe_is_playing", return_value=False):
            self.assertIsNone(play_blocks())

    def test_queue_defers_when_deck_block_reason_set(self):
        with tempfile.TemporaryDirectory() as root:
            queue = Queue(
                Path(root) / "jobs",
                [sys.executable, "-c", "pass"],
                deck=True,
                min_free=0,
                block_reason=lambda: "moppe is running; not interrupting play",
            )
            self.addCleanup(queue.lock.close)
            self.assertTrue(queue.paused())
            self.assertIsNotNone(queue.paused_until())
            self.assertEqual(
                result_names({"kind": "deck-deploy"}),
                ("revision.txt", "shot.png"),
            )


class NiceQueueTest(unittest.TestCase):
    def test_cpu_queue_prefixes_nice_and_ionice(self):
        with tempfile.TemporaryDirectory() as root:
            seen = {}

            def fake_which(name):
                return f"/bin/{name}" if name in ("nice", "ionice", "prlimit") else None

            class FakePopen:
                def __init__(self, args, **kwargs):
                    seen["args"] = list(args)
                    self.pid = 1
                    self.returncode = 0

                def poll(self):
                    return 0

                def wait(self):
                    return 0

            queue = Queue(
                Path(root) / "jobs",
                [sys.executable, "-c", "pass"],
                run_command=[sys.executable, "-c", RUN],
                nice=10,
                ionice_class=3,
                min_free=0,
            )
            self.addCleanup(queue.lock.close)
            spec = {
                "kind": "run",
                "nix": "job",
                "base": "",
                "command": ["true"],
                "outputs": ["out.txt"],
                "disk_mb": 256,
                "memory_mb": 512,
                "scene": "run",
                "sha256": "0" * 64,
                "input_names": [],
                "has_source": True,
            }
            queue.submit("ssh:bot", "n1", spec, b"", source=b"fake")
            with patch("gpu_queue.shutil.which", side_effect=fake_which), patch(
                "gpu_queue.subprocess.Popen", FakePopen
            ):
                queue.execute(queue.jobs["n1"])
            self.assertEqual(seen["args"][:4], ["ionice", "-c3", "nice", "-n10"])


class SpoolPathTest(unittest.TestCase):
    def test_spool_follows_checkout_not_cwd(self):
        expected = (Path(__file__).resolve().parent.parent / ".amp/in/gpu").resolve()
        self.assertEqual(spool_root(), expected)
        gate = Path(__file__).with_name("gpu-ssh-gate")
        script = f"""
import runpy, os, sys
from pathlib import Path
os.chdir("/")
sys.path.insert(0, {str(gate.parent)!r})
mod = runpy.run_path({str(gate)!r})
assert Path(mod["SPOOL"]).resolve() == Path({str(expected)!r}).resolve(), mod["SPOOL"]
print("ok")
"""
        out = subprocess.check_output(
            [sys.executable, "-c", script],
            text=True,
            env=dict(os.environ, PYTHONPATH=str(gate.parent)),
            cwd="/tmp",
        )
        self.assertIn("ok", out)


if __name__ == "__main__":
    unittest.main()
