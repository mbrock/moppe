"""Configurable moppe-gpu device registry.

Chapel keeps Amp + Vulkan. Temple/yawl are personal Metal Macs. swa, igloo
and squire are shared Linux CPU builders reached through chapel's relay and
pending store. Steam Deck / Xbox stay out of this table for a later change.
"""

from __future__ import annotations

from types import MappingProxyType

# Families: chapel (local Vulkan), metal (Mac), cpu (Linux builders).
_DEVICES = {
    "chapel": {
        "family": "chapel",
        "backend": "Vulkan",
        "arch": "x86_64-linux",
        "relay": False,
        "heartbeat": 60,
        "min_free_bytes": 8 * 1024**3,
        "prefer": 1,
        "base_capabilities": ("record", "run", "vulkan"),
        "notes": "RX 6600 XT; Bubblewrap GPU jobs",
    },
    "temple": {
        "family": "metal",
        "backend": "Metal 4",
        "arch": "aarch64-darwin",
        "relay": True,
        "heartbeat": 60,
        "min_free_bytes": 4 * 1024**3,
        "prefer": 0,
        "base_capabilities": ("record", "run", "metal"),
        "notes": "M2 Pro Mac mini; respect pause",
    },
    "yawl": {
        "family": "metal",
        "backend": "Metal 4",
        "arch": "aarch64-darwin",
        "relay": True,
        "heartbeat": 150,
        "min_free_bytes": 4 * 1024**3,
        "prefer": 2,
        "base_capabilities": ("record", "run", "metal"),
        "notes": "M5 MacBook; intermittent; metal-profile when enabled",
    },
    "swa": {
        "family": "cpu",
        "backend": "CPU",
        "arch": "x86_64-linux",
        "relay": True,
        "heartbeat": 120,
        "min_free_bytes": 8 * 1024**3,
        "prefer": 10,
        "nice": 10,
        "ionice_class": 3,
        "base_capabilities": ("run", "cpu", "linux", "x86_64-linux"),
        "notes": "Hetzner Ryzen 9 7950X3D; Filnix/build cache; no useful GPU",
    },
    "igloo": {
        "family": "cpu",
        "backend": "CPU",
        "arch": "x86_64-linux",
        "relay": True,
        "heartbeat": 120,
        # Disk often tight; refuse to start before filling the root volume.
        "min_free_bytes": 20 * 1024**3,
        "prefer": 11,
        "nice": 10,
        "ionice_class": 3,
        "base_capabilities": ("run", "cpu", "linux", "x86_64-linux"),
        "notes": "i5-13500 web/forge host; stricter free-disk floor",
    },
    "squire": {
        "family": "cpu",
        "backend": "CPU",
        "arch": "aarch64-linux",
        "relay": True,
        "heartbeat": 120,
        "min_free_bytes": 8 * 1024**3,
        "prefer": 12,
        "nice": 10,
        "ionice_class": 3,
        "base_capabilities": ("run", "cpu", "linux", "aarch64-linux"),
        "notes": "netcup ARM64 Nix builder; provide bubblewrap via Nix",
    },
}

DEVICES = MappingProxyType(_DEVICES)
DEVICE_NAMES = tuple(_DEVICES)
METAL_HOSTS = frozenset(n for n, d in _DEVICES.items() if d["family"] == "metal")
CPU_HOSTS = frozenset(n for n, d in _DEVICES.items() if d["family"] == "cpu")
RELAY_HOSTS = frozenset(n for n, d in _DEVICES.items() if d["relay"])
# Caps that opt a job into the shared CPU builders (or an explicit --device).
CPU_CAPS = frozenset(
    {"cpu", "linux", "x86_64-linux", "aarch64-linux"}
)
KNOWN_CAPS = frozenset(
    {
        "record",
        "run",
        "vulkan",
        "metal",
        "ray-tracing",
        "metal-profile",
        *CPU_CAPS,
    }
)


def get_device(name: str) -> dict:
    try:
        return dict(_DEVICES[name])
    except KeyError as error:
        raise KeyError(f"unknown device {name!r}") from error


def is_metal(name: str) -> bool:
    return name in METAL_HOSTS


def is_cpu(name: str) -> bool:
    return name in CPU_HOSTS


def wants_cpu(requires, device=None) -> bool:
    if device in CPU_HOSTS:
        return True
    return bool(CPU_CAPS.intersection(requires or []))
