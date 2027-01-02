"""Chapel-side deferred GPU tickets for offline or busy remote devices."""

from __future__ import annotations

import base64
import fcntl
import json
import secrets
import shutil
import threading
import time
from pathlib import Path

from gpu_schedule import DEVICES, pick

TERMINAL = {"done", "cancelled", "failed", "timeout"}


class Pending:
    """Persist bot tickets until a matching device accepts them.

    Jobs live under state/pending/<ticket>/. The chapel worker forwards
    waiting tickets into the relay spool when a fresh accepting inventory
    matches; bots may get/cancel/fetch without staying connected.
    """

    def __init__(self, root, spool):
        self.root = Path(root)
        self.root.mkdir(parents=True, exist_ok=True, mode=0o700)
        self.spool = Path(spool)
        self.lock = (self.root / "lock").open("a")
        fcntl.flock(self.lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
        self.changed = threading.Condition()
        self.jobs = {}
        for path in self.root.glob("*/job.json"):
            job = json.loads(path.read_text())
            self.jobs[job["id"]] = job

    def save(self, job):
        folder = self.root / job["id"]
        folder.mkdir(exist_ok=True, mode=0o700)
        tmp = folder / "job.json.tmp"
        tmp.write_text(json.dumps(job))
        tmp.replace(folder / "job.json")

    def submit(self, owner, ticket, requires, request, *, device=None):
        with self.changed:
            if ticket in self.jobs:
                job = self.lookup(owner, ticket)
                if (
                    job["request"] != request
                    or job["requires"] != list(requires)
                    or job.get("device") != device
                ):
                    raise ValueError("ticket already used")
                return self.public(job)
            if sum(1 for j in self.jobs.values() if j["state"] not in TERMINAL) >= 64:
                raise ValueError("pending queue full")
            job = {
                "id": ticket,
                "owner": owner,
                "requires": list(requires),
                "device": device,
                "request": request,
                "submitted": time.time(),
                "state": "waiting",
            }
            self.save(job)
            self.jobs[ticket] = job
            self.changed.notify_all()
            return self.public(job)

    def lookup(self, owner, ticket):
        job = self.jobs[ticket]
        if job["owner"] != owner:
            raise KeyError(ticket)
        return job

    def public(self, job):
        out = {
            "id": job["id"],
            "state": job["state"],
            "submitted": job["submitted"],
            "requires": job.get("requires", []),
            "device": job.get("forwarded_to") or job.get("device"),
        }
        for key in ("reason", "finished", "started"):
            if key in job:
                out[key] = job[key]
        if "remote" in job:
            out["remote"] = job["remote"]
        return out

    def cancel(self, owner, ticket):
        with self.changed:
            job = self.lookup(owner, ticket)
            if job["state"] == "waiting":
                job.update(state="cancelled", finished=time.time(), reason="cancelled")
                self.save(job)
                return self.public(job)
            if job["state"] in ("forwarded", "fetching"):
                job["state"] = "cancelling"
                self.save(job)
                self._write_remote(
                    job["forwarded_to"],
                    owner,
                    {"action": "cancel", "ticket": ticket, "nonce": ticket},
                )
            return self.public(job)

    def get(self, owner, ticket):
        with self.changed:
            return self.public(self.lookup(owner, ticket))

    def logs(self, owner, ticket):
        with self.changed:
            job = self.lookup(owner, ticket).copy()
        text = ""
        path = self.root / ticket / "capture.log"
        if path.is_file() and not path.is_symlink():
            text = path.read_text(errors="replace")[-200_000:]
        reply = self.public(job)
        reply["log"] = text
        return reply

    def fetch(self, owner, ticket):
        with self.changed:
            job = self.lookup(owner, ticket).copy()
        if job["state"] not in TERMINAL:
            raise ValueError("ticket is still active")
        files = {}
        folder = self.root / ticket
        log = folder / "capture.log"
        if log.is_file() and not log.is_symlink():
            files["capture.log"] = base64.b64encode(log.read_bytes()).decode()
        result = folder / "result"
        if job["state"] == "done" and result.is_dir():
            for path in result.rglob("*"):
                if path.is_file() and not path.is_symlink():
                    name = path.relative_to(result).as_posix()
                    files[name] = base64.b64encode(path.read_bytes()).decode()
        reply = self.public(job)
        reply["files"] = files
        reply["spec"] = job.get("request", {})
        return reply

    def active(self):
        with self.changed:
            return [
                self.public(j)
                for j in sorted(self.jobs.values(), key=lambda j: j["submitted"])
                if j["state"] not in TERMINAL
            ]

    def find(self, ticket):
        with self.changed:
            return self.jobs.get(ticket)

    def _write_remote(self, device, owner, request):
        inbound = self.spool / device / "in"
        inbound.mkdir(parents=True, exist_ok=True)
        path = inbound / f"{request['nonce']}.req"
        tmp = path.with_suffix(".tmp")
        tmp.write_text(json.dumps({"owner": owner, "request": request}) + "\n")
        tmp.replace(path)

    def _inventories(self):
        out = []
        for name in DEVICES:
            if name == "chapel":
                continue
            path = self.spool / name / "queue.json"
            if not path.exists():
                out.append(
                    {
                        "host": name,
                        "capabilities": [],
                        "accepting": False,
                        "updated": 0,
                        "jobs": [],
                        "paused_until": None,
                        "missing": True,
                    }
                )
                continue
            info = json.loads(path.read_text())
            info.setdefault("host", name)
            out.append(info)
        return out

    def _read_out(self, device, nonce):
        path = self.spool / device / "out" / f"{nonce}.json"
        if not path.exists():
            return None
        try:
            reply = json.loads(path.read_text())
        except json.JSONDecodeError:
            return None
        path.unlink(missing_ok=True)
        return reply

    def _store_files(self, ticket, files):
        folder = self.root / ticket
        result = folder / "result"
        for name, blob in (files or {}).items():
            data = base64.b64decode(blob)
            if name == "capture.log":
                (folder / "capture.log").write_bytes(data)
                continue
            dest = result / name
            dest.parent.mkdir(parents=True, exist_ok=True)
            dest.write_bytes(data)

    def forward_once(self):
        inventories = self._inventories()
        now = time.time()
        with self.changed:
            jobs = list(self.jobs.values())
        for job in jobs:
            with self.changed:
                live = self.jobs.get(job["id"])
                if live is None:
                    continue
                job = live
                if job["state"] == "waiting":
                    chosen = pick(
                        inventories,
                        job["requires"],
                        job.get("device"),
                        now=now,
                        allow_paused=False,
                    )
                    if not chosen or not chosen.get("accepting"):
                        continue
                    request = dict(job["request"])
                    if request.get("action") in ("record", "metal-profile"):
                        request["base"] = chosen.get("base") or request.get("base", "")
                        request["patch"] = ""
                    self._write_remote(chosen["host"], job["owner"], request)
                    job.update(
                        state="forwarded",
                        forwarded_to=chosen["host"],
                        started=time.time(),
                        status_at=0,
                    )
                    self.save(job)
                    continue

                if job["state"] not in (
                    "forwarded",
                    "cancelling",
                    "fetching",
                    "logging",
                ):
                    if "finished" in job and job["finished"] < now - 86400:
                        shutil.rmtree(self.root / job["id"], ignore_errors=True)
                        del self.jobs[job["id"]]
                    continue

                device = job["forwarded_to"]
                if job["state"] == "fetching":
                    reply = self._read_out(device, job.get("fetch_nonce", ""))
                    if reply is None:
                        continue
                    if "error" in reply:
                        job.update(
                            state="failed",
                            finished=time.time(),
                            reason=reply["error"],
                        )
                    else:
                        self._store_files(job["id"], reply.get("files"))
                        job.update(state="done", finished=time.time())
                        job["remote"] = {
                            k: reply[k]
                            for k in ("id", "state", "reason", "spec")
                            if k in reply
                        }
                    self.save(job)
                    continue

                if job["state"] == "logging":
                    reply = self._read_out(device, job.get("log_nonce", ""))
                    if reply is None:
                        continue
                    if reply.get("log"):
                        (self.root / job["id"] / "capture.log").write_text(reply["log"])
                    job.update(
                        state=job.get("terminal_state", "failed"),
                        finished=time.time(),
                        reason=job.get("terminal_reason", ""),
                    )
                    self.save(job)
                    continue

                # Poll remote status at most every 15s.
                if now - job.get("status_at", 0) >= 15:
                    nonce = secrets.token_hex(16)
                    self._write_remote(
                        device,
                        job["owner"],
                        {"action": "get", "ticket": job["id"], "nonce": nonce},
                    )
                    job["status_nonce"] = nonce
                    job["status_at"] = now
                    self.save(job)

                reply = self._read_out(device, job.get("status_nonce", ""))
                if reply is None:
                    continue
                if "error" in reply:
                    continue
                state = reply.get("state")
                if state not in TERMINAL:
                    if job["state"] == "cancelling" and state == "cancelled":
                        job.update(state="cancelled", finished=time.time())
                        self.save(job)
                    continue
                if state == "done":
                    nonce = secrets.token_hex(16)
                    self._write_remote(
                        device,
                        job["owner"],
                        {"action": "fetch", "ticket": job["id"], "nonce": nonce},
                    )
                    job.update(state="fetching", fetch_nonce=nonce)
                    job["remote"] = {
                        k: reply[k]
                        for k in ("id", "state", "reason", "spec")
                        if k in reply
                    }
                    self.save(job)
                else:
                    nonce = secrets.token_hex(16)
                    self._write_remote(
                        device,
                        job["owner"],
                        {"action": "logs", "ticket": job["id"], "nonce": nonce},
                    )
                    job.update(
                        state="logging",
                        log_nonce=nonce,
                        terminal_state=state,
                        terminal_reason=reply.get("reason", ""),
                    )
                    self.save(job)

    def run(self):
        while True:
            try:
                self.forward_once()
            except OSError:
                pass
            with self.changed:
                self.changed.wait(5)
