"""Pick a device from per-host inventories without a global lock."""

from __future__ import annotations

import time

from gpu_devices import (
    CPU_CAPS,
    CPU_HOSTS,
    DECK_CAPS,
    DEVICE_NAMES,
    KNOWN_CAPS,
    STEAM_DECK_HOSTS,
    get_device,
)

# Callers import DEVICES as the ordered host name list.
DEVICES = DEVICE_NAMES


def fresh(info, *, now=None):
    now = time.time() if now is None else now
    host = info.get("host", "")
    try:
        limit = get_device(host)["heartbeat"]
    except KeyError:
        limit = 60
    return abs(now - float(info.get("updated", 0))) <= limit


def has_caps(info, requires):
    caps = set(info.get("capabilities") or [])
    return set(requires) <= caps


def selectable(info, requires, device=None, *, now=None, allow_paused=False):
    """Whether work may be placed on this host now.

    CPU builders and the Steam Deck only match when the submitter passed
    --device or an opt-in capability (cpu/linux/arch, steam-deck). Generic
    run/metal/vulkan jobs keep using chapel and the Macs. Paused Macs /
    Deck holds are skipped unless allow_paused (explicit --device). Offline
    hosts never match; chapel stores those tickets as waiting and forwards
    later.
    """
    host = info.get("host", "")
    if device and host != device:
        return False
    if host in CPU_HOSTS:
        if not (device == host or CPU_CAPS.intersection(requires or [])):
            return False
    if host in STEAM_DECK_HOSTS:
        if not (device == host or DECK_CAPS.intersection(requires or [])):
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
    paused = 1 if info.get("paused_until") else 0
    accepting = 0 if info.get("accepting") else 1
    jobs = len(info.get("jobs") or [])
    try:
        prefer = get_device(info.get("host", ""))["prefer"]
    except KeyError:
        prefer = 99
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


__all__ = [
    "DEVICES",
    "KNOWN_CAPS",
    "CPU_CAPS",
    "DECK_CAPS",
    "fresh",
    "has_caps",
    "selectable",
    "rank",
    "pick",
]
