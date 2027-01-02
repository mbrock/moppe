"""Steam Deck (gokart) helpers: play detection, battery, install paths.

The Deck must not take queue work while Mikael is playing, and should pause
when the battery is low and the device is unplugged. Player saves live under
~/.cache/moppe and must not be wiped by deploy or test jobs.
"""

from __future__ import annotations

import os
import re
from pathlib import Path

from gpu_devices import get_device

# Match the portable launcher and bin/moppe without catching unrelated tools.
_MOPPE_CMDLINE = re.compile(r"(?:^|/|\\)(?:bin/)?moppe(?:\s|$)")


def home_dir() -> Path:
    return Path(os.environ.get("HOME") or Path.home()).expanduser()


def game_install(host: str = "gokart") -> Path:
    rel = get_device(host).get("game_dir", "Games/moppe")
    return home_dir() / rel


def player_cache() -> Path:
    xdg = os.environ.get("XDG_CACHE_HOME")
    root = Path(xdg) if xdg else home_dir() / ".cache"
    return root / "moppe"


def battery_floor(host: str = "gokart") -> int:
    return int(get_device(host).get("battery_floor", 20))


def _power_supply_dirs():
    root = Path("/sys/class/power_supply")
    if not root.is_dir():
        return []
    return sorted(p for p in root.iterdir() if p.is_dir())


def read_battery():
    """Return (percent, status) or (None, None) when unavailable."""
    for path in _power_supply_dirs():
        typ = path / "type"
        try:
            if typ.read_text().strip() != "Battery":
                continue
            capacity = int((path / "capacity").read_text().strip())
            status = (path / "status").read_text().strip()
            return capacity, status
        except (OSError, ValueError):
            continue
    return None, None


def battery_blocks(host: str = "gokart") -> str | None:
    """Reason to pause when unplugged below the floor; else None."""
    capacity, status = read_battery()
    if capacity is None:
        return None
    plugged = status in ("Charging", "Full", "Not charging")
    # "Not charging" on Deck often means on AC at 100%. Treat as plugged.
    if plugged:
        return None
    floor = battery_floor(host)
    if capacity < floor:
        return f"battery {capacity}% while unplugged (floor {floor}%)"
    return None


def _proc_cmdlines():
    proc = Path("/proc")
    if not proc.is_dir():
        return
    for entry in proc.iterdir():
        if not entry.name.isdigit():
            continue
        try:
            raw = (entry / "cmdline").read_bytes()
        except OSError:
            continue
        if not raw:
            continue
        text = raw.replace(b"\0", b" ").decode(errors="replace")
        yield entry.name, text


def moppe_is_playing(install: Path | None = None) -> bool:
    """True when a live Moppe process looks like the installed game."""
    install = (install or game_install()).resolve()
    markers = (
        str(install),
        str(install / "moppe"),
        str(install / "bin" / "moppe"),
    )
    for _pid, cmdline in _proc_cmdlines():
        if "gpu-deck-deploy" in cmdline or "gpu-run-deck" in cmdline:
            continue
        if "gpu-worker" in cmdline or "gpu-capture" in cmdline:
            continue
        if any(m in cmdline for m in markers):
            return True
        # Steam Game Mode may show a short argv; still treat as playing.
        if _MOPPE_CMDLINE.search(cmdline) and "Games/moppe" in cmdline:
            return True
    return False


def play_blocks(install: Path | None = None) -> str | None:
    if moppe_is_playing(install):
        return "moppe is running; not interrupting play"
    return None


def deck_block_reason(host: str = "gokart") -> str | None:
    """First reason the Deck should refuse new work, or None."""
    return play_blocks(game_install(host)) or battery_blocks(host)
