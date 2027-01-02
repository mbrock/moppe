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


def selectable(info, requires, device=None, *, now=None, allow_paused=True):
    """Whether a ticket may be placed on this host's queue.

    Paused Macs still accept tickets (they wait in place). Stale or
    capability-mismatched hosts do not. Waiting on yawl never locks chapel.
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
    # Prefer an accepting host, then fewer queued jobs, then chapel last when
    # Metal was not required so personal Macs stay free for kids and travel.
    paused = 1 if info.get("paused_until") else 0
    accepting = 0 if info.get("accepting") else 1
    jobs = len(info.get("jobs") or [])
    personal = 0 if info.get("host") == "chapel" else 1
    return (accepting, paused, jobs, personal)


def pick(inventories, requires, device=None, *, now=None, allow_paused=True):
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
