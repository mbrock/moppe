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


class Queue:
    def __init__(self, root, command, timeout=1800):
        self.root = Path(root)
        self.root.mkdir(parents=True, exist_ok=True, mode=0o700)
        self.lock = (self.root / "lock").open("a")
        fcntl.flock(self.lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
        self.command = command
        self.timeout = timeout
        self.changed = threading.Condition()
        self.jobs = {}
        # systemd kills the entire service cgroup before restarting us.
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

    def submit(self, owner, key, spec, patch):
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

    def run(self):
        while True:
            with self.changed:
                for key, job in list(self.jobs.items()):
                    if "finished" in job and job["finished"] < time.time() - 86400:
                        shutil.rmtree(self.root / key)
                        del self.jobs[key]
                if not (jobs := self.active()):
                    self.changed.wait(60)
                    continue
                job = jobs[0]
                job.update(state="running", started=time.time())
                self.save(job)
            self.execute(job)

    def execute(self, job):
        folder = self.root / job["id"]
        spec = job["spec"]
        args = [
            *self.command,
            str(folder),
            spec["base"],
            spec["scene"],
            str(spec["seconds"]),
            spec["size"],
        ]
        log = folder / "capture.log"
        with log.open("wb") as output:
            process = subprocess.Popen(
                args, start_new_session=True, stdout=output, stderr=subprocess.STDOUT
            )
            deadline = time.monotonic() + self.timeout
            with self.changed:
                while process.poll() is None:
                    left = deadline - time.monotonic()
                    if job["state"] == "stopping" or left <= 0:
                        # The sandbox's PID namespace also closes on parent death.
                        os.killpg(process.pid, signal.SIGKILL)
                        process.wait()
                        break
                    self.changed.wait(min(left, 0.25))
        with log.open(errors="replace") as lines:
            device = next(
                (
                    m[1]
                    for line in lines
                    if (m := re.search(r"NHAL renderer on Vulkan \((.+)\)", line))
                ),
                "",
            )
        result = folder / "result"
        outputs = (result / "capture.mp4", result / "capture.png")
        with self.changed:
            if job["state"] == "stopping":
                self.finish(job, "cancelled")
            elif time.monotonic() >= deadline:
                self.finish(job, "timeout")
            elif process.returncode:
                self.finish(job, "failed", f"capture exited {process.returncode}")
            elif not device or "llvmpipe" in device.lower():
                self.finish(job, "failed", "hardware Vulkan not confirmed")
            elif result.is_symlink() or not all(
                not p.is_symlink() and p.is_file() and p.stat().st_size for p in outputs
            ):
                self.finish(job, "failed", "missing video or contact sheet")
            else:
                job["device"] = device
                self.finish(job, "done")
