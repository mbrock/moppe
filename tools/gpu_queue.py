"""One supervised worker owns one GPU. Only the worker frees a running slot."""

import fcntl
import json
import os
import re
import shutil
import signal
import subprocess
import threading
import time
from pathlib import Path

TERMINAL = {"done", "cancelled", "failed", "timeout"}
MIN_FREE_BYTES = 8 * 1024**3
MAX_DISK_MB = 16 * 1024
MAX_MEMORY_MB = 12 * 1024
DEFAULT_DISK_MB = 4 * 1024
DEFAULT_MEMORY_MB = 4 * 1024
OUTPUT_NAME = re.compile(r"(?!\.\.?$)[A-Za-z0-9][A-Za-z0-9._+/-]{0,120}")
INPUT_NAME = re.compile(r"(?!\.\.?$)[A-Za-z0-9][A-Za-z0-9._-]{0,80}")


def free_bytes(path):
    st = os.statvfs(path)
    return st.f_bavail * st.f_frsize


def result_names(spec):
    if spec.get("kind") == "metal-profile":
        return ("timings.json", "shaders.json", "view.png")
    if spec.get("kind") == "deck-deploy":
        return ("revision.txt", "shot.png")
    if spec.get("kind") == "run":
        return tuple(spec["outputs"])
    return ("capture.mp4", "capture.png")


def validate_outputs(outputs):
    if not isinstance(outputs, list) or not 1 <= len(outputs) <= 16:
        raise ValueError("outputs must list 1 to 16 paths")
    seen = set()
    for name in outputs:
        if (
            not isinstance(name, str)
            or name.startswith("/")
            or ".." in name.split("/")
            or not OUTPUT_NAME.fullmatch(name)
        ):
            raise ValueError(f"invalid output path {name!r}")
        if name in seen:
            raise ValueError(f"duplicate output {name!r}")
        seen.add(name)
    return tuple(outputs)


def validate_limits(spec):
    disk = spec.get("disk_mb", DEFAULT_DISK_MB)
    memory = spec.get("memory_mb", DEFAULT_MEMORY_MB)
    if type(disk) is not int or not 64 <= disk <= MAX_DISK_MB:
        raise ValueError("disk_mb out of range")
    if type(memory) is not int or not 256 <= memory <= MAX_MEMORY_MB:
        raise ValueError("memory_mb out of range")
    return disk, memory


class Queue:
    def __init__(
        self,
        root,
        command,
        timeout=1800,
        *,
        metal=False,
        deck=False,
        run_command=None,
        deploy_command=None,
        min_free=None,
        nice=None,
        ionice_class=None,
        block_reason=None,
    ):
        self.root = Path(root)
        self.root.mkdir(parents=True, exist_ok=True, mode=0o700)
        self.lock = (self.root / "lock").open("a")
        fcntl.flock(self.lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
        self.command = command
        self.run_command = run_command or ["tools/gpu-run"]
        self.deploy_command = deploy_command or ["tools/gpu-deck-deploy"]
        self.timeout = timeout
        self.metal = metal
        self.deck = deck
        self.min_free = MIN_FREE_BYTES if min_free is None else min_free
        self.nice = nice
        self.ionice_class = ionice_class
        # Optional callable returning a human reason to defer starts (Deck).
        self.block_reason = block_reason
        self.hold = self.root.parent / "pause"
        self.changed = threading.Condition()
        self.jobs = {}
        # The supervisor cleans up processes before restarting us.
        for path in self.root.glob("*/job.json"):
            job = json.loads(path.read_text())
            if job["state"] in ("running", "stopping"):
                self.finish(job, "failed", "worker restarted")
            self.jobs[job["id"]] = job

    def save(self, job):
        path = self.root / job["id"] / "job.json"
        tmp = path.with_suffix(".tmp")
        tmp.write_text(json.dumps(job))
        tmp.replace(path)

    def finish(self, job, state, reason=""):
        job.update(state=state, finished=time.time(), reason=reason)
        self.save(job)

    def active(self):
        return sorted(
            (j for j in self.jobs.values() if j["state"] not in TERMINAL),
            key=lambda j: j["submitted"],
        )

    def submit(self, owner, key, spec, patch, *, inputs=None, source=None):
        with self.changed:
            if key in self.jobs:
                job = self.lookup(owner, key)
                if job["spec"] != spec:
                    raise ValueError("ticket already used")
                return job.copy()
            if len(self.active()) >= 16:
                raise ValueError("queue full")
            folder = self.root / key
            folder.mkdir(exist_ok=True)
            (folder / "changes.patch").write_bytes(patch)
            if source is not None:
                (folder / "source.tar").write_bytes(source)
            if inputs:
                indir = folder / "inputs"
                indir.mkdir()
                for name, data in inputs.items():
                    if not INPUT_NAME.fullmatch(name) or "/" in name or name in (".", ".."):
                        raise ValueError(f"invalid input name {name!r}")
                    (indir / name).write_bytes(data)
            job = {
                "id": key,
                "owner": owner,
                "spec": spec,
                "submitted": time.time(),
                "state": "queued",
            }
            self.save(job)
            self.jobs[key] = job
            self.changed.notify_all()
            return job.copy()

    def lookup(self, owner, key):
        job = self.jobs[key]
        if job["owner"] != owner:
            raise KeyError(key)
        return job

    def cancel(self, owner, key):
        with self.changed:
            job = self.lookup(owner, key)
            if job["state"] == "queued":
                self.finish(job, "cancelled")
            elif job["state"] == "running":
                job["state"] = "stopping"
                self.save(job)
                self.changed.notify_all()
            return job.copy()

    def live_block_reason(self):
        if not self.block_reason:
            return None
        try:
            return self.block_reason()
        except OSError:
            return None

    def paused_until(self):
        reason = self.live_block_reason()
        if reason:
            # Soft hold so inventories show paused_until while play/battery blocks.
            return time.time() + 60
        if not self.metal:
            return None
        try:
            return float(self.hold.read_text())
        except FileNotFoundError:
            return None

    def paused(self):
        if self.live_block_reason():
            return True
        until = None
        if self.metal:
            try:
                until = float(self.hold.read_text())
            except FileNotFoundError:
                until = None
        if until is None:
            return False
        if until > time.time():
            return True
        # A night owl still using the Mac wins over the overnight timer.
        # Keep the expired marker: only the worker clears it, under the
        # same lock as the local pause/release commands.
        if self.idle_seconds() < 600:
            return True
        self.hold.unlink(missing_ok=True)
        return False

    def idle_seconds(self):
        import plistlib

        try:
            data = subprocess.check_output(
                ["/usr/sbin/ioreg", "-r", "-c", "IOHIDSystem", "-a"], timeout=2
            )
            return plistlib.loads(data)[0]["HIDIdleTime"] / 1e9
        except (OSError, subprocess.SubprocessError, ValueError, KeyError, IndexError):
            return 0

    def disk_ok(self):
        return free_bytes(self.root) >= self.min_free

    def run(self):
        while True:
            with self.changed:
                for key, job in list(self.jobs.items()):
                    if "finished" in job and job["finished"] < time.time() - 86400:
                        shutil.rmtree(self.root / key)
                        del self.jobs[key]
                if self.paused() or not (jobs := self.active()):
                    self.changed.wait(5 if self.metal else 60)
                    continue
                if not self.disk_ok():
                    # Leave queued jobs alone until space returns. Avoid a
                    # restart storm when the home disk is nearly full.
                    self.changed.wait(30)
                    continue
                job = jobs[0]
                job.update(state="running", started=time.time())
                job.pop("reason", None)
                self.save(job)
            self.execute(job)

    def execute(self, job):
        folder = self.root / job["id"]
        spec = job["spec"]
        kind = spec.get("kind", "record")
        if kind == "run":
            args = [*self.run_command, str(folder)]
            require_device = False
        elif kind == "deck-deploy":
            args = [*self.deploy_command, str(folder)]
            require_device = True
        else:
            args = [
                *self.command,
                str(folder),
                spec["base"],
                spec["scene"],
                str(spec["seconds"]),
                spec["size"],
            ]
            if self.metal:
                args.append(kind)
            require_device = True
        if kind in ("run", "deck-deploy"):
            limits = spec if kind == "run" else {"disk_mb": 1024, "memory_mb": 4096}
            if kind == "run":
                _disk_mb, memory_mb = validate_limits(spec)
            else:
                memory_mb = limits["memory_mb"]
            # Soften the host-facing process; the sandbox also sizes its tmpfs.
            wrapped = shutil.which("prlimit")
            if wrapped:
                args = [
                    wrapped,
                    f"--as={memory_mb << 20}",
                    f"--data={memory_mb << 20}",
                    "--",
                    *args,
                ]
        # Shared builders / Deck keep lower priority beside interactive use.
        if self.nice is not None and shutil.which("nice"):
            args = ["nice", f"-n{self.nice}", *args]
        if self.ionice_class is not None and shutil.which("ionice"):
            args = ["ionice", f"-c{self.ionice_class}", *args]
        interrupted = False
        interrupt_reason = ""
        log = folder / "capture.log"
        with log.open("wb") as output:
            process = subprocess.Popen(
                args, start_new_session=True, stdout=output, stderr=subprocess.STDOUT
            )
            deadline = time.monotonic() + self.timeout
            with self.changed:
                while process.poll() is None:
                    left = deadline - time.monotonic()
                    # Mac pause file or Deck play/battery hold.
                    if self.metal and self.paused_until() is not None and not self.live_block_reason():
                        interrupted = True
                        interrupt_reason = "paused on this Mac"
                    elif self.deck and (reason := self.live_block_reason()):
                        # Never kill a deploy mid-swap for battery alone once started;
                        # play detection during deploy aborts inside the tool.
                        if kind != "deck-deploy":
                            interrupted = True
                            interrupt_reason = reason
                    if job["state"] == "stopping" or left <= 0 or interrupted:
                        # The sandbox's PID namespace also closes on parent death.
                        os.killpg(process.pid, signal.SIGKILL)
                        process.wait()
                        break
                    self.changed.wait(min(left, 0.25))
        backend = "Metal 4" if self.metal else "Vulkan"
        device = ""
        if require_device:
            with log.open(errors="replace") as lines:
                device = next(
                    (
                        m[1]
                        for line in lines
                        if (
                            m := re.search(
                                rf"NHAL renderer on {backend} \((.+)\)", line
                            )
                        )
                    ),
                    "",
                )
        result = folder / "result"
        outputs = [result / name for name in result_names(spec)]
        with self.changed:
            if job["state"] == "stopping":
                self.finish(job, "cancelled")
            elif interrupted:
                job.update(
                    state="queued",
                    reason=interrupt_reason or "paused",
                )
                job.pop("started", None)
                self.save(job)
            elif time.monotonic() >= deadline:
                self.finish(job, "timeout")
            elif process.returncode:
                self.finish(job, "failed", f"capture exited {process.returncode}")
            elif require_device and (not device or "llvmpipe" in device.lower()):
                self.finish(job, "failed", f"hardware {backend} not confirmed")
            elif result.is_symlink() or not all(
                not p.is_symlink() and p.is_file() and p.stat().st_size for p in outputs
            ):
                self.finish(job, "failed", "missing job output")
            else:
                if device:
                    job["device"] = device
                self.finish(job, "done")
