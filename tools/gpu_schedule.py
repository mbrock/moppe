"""Pick a GPU device from per-host inventories without a global lock."""

from __future__ import annotations

import time

DEVICES = ("chapel", "temple", "yawl")
# Future tags can join this set without renaming the scheduler: steam-deck,
# xbox, d3d12, and so on. Each remains its own queue and availability signal.
KNOWN_CAPS = frozenset(
    {
        "record",
        "run",
        "vulkan",
        "metal",
        "ray-tracing",
        "metal-profile",
    }
)


def fresh(info, *, now=None):
    now = time.time() if now is None else now
    host = info.get("host", "")
    limit = 150 if host == "yawl" else 60
    return abs(now - float(info.get("updated", 0))) <= limit


def has_caps(info, requires):
    caps = set(info.get("capabilities") or [])
    return set(requires) <= caps


def selectable(info, requires, device=None, *, now=None, allow_paused=False):
    """Whether work may be placed on this host now.

    Default: only fresh, capability-matching, accepting hosts. Paused Macs
    are skipped for generic Metal jobs so another Mac can win when it
    wakes. Pass allow_paused=True only when the caller pinned --device.
    Offline hosts (stale heartbeat) never match; chapel stores those
    tickets as waiting and forwards later.
    """
    if device and info.get("host") != device:
        return False
    if not fresh(info, now=now):
        return False
    if not has_caps(info, requires):
        return False
    if info.get("accepting"):
        return True
    if allow_paused and info.get("paused_until") is not None:
        return True
    return False


def rank(info):
    # Prefer accepting hosts with shorter queues. Prefer temple over yawl
    # for generic Metal when both accept (yawl is intermittent).
    paused = 1 if info.get("paused_until") else 0
    accepting = 0 if info.get("accepting") else 1
    jobs = len(info.get("jobs") or [])
    prefer = {"temple": 0, "chapel": 1, "yawl": 2}.get(info.get("host"), 9)
    return (accepting, paused, jobs, prefer)


def pick(inventories, requires, device=None, *, now=None, allow_paused=False):
    candidates = [
        info
        for info in inventories
        if selectable(
            info, requires, device, now=now, allow_paused=allow_paused
        )
    ]
    if not candidates:
        return None
    candidates.sort(key=rank)
    return candidates[0]
