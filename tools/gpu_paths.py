"""Resolve chapel checkout paths for the GPU gate and relay spool."""

from __future__ import annotations

import os
from pathlib import Path

# tools/gpu-ssh-gate lives in <checkout>/tools/.
CHECKOUT = Path(__file__).resolve().parent.parent


def spool_root() -> Path:
    """Directory that holds chapel/ and HOST/ mirror trees for gpu-relay.

    Prefer an explicit override, then the checkout that contains this file,
    so ForceCommand can start the gate from $HOME without losing Macs.
    """
    if override := os.environ.get("MOPPE_GPU_SPOOL"):
        return Path(override).expanduser().resolve()
    return (CHECKOUT / ".amp/in/gpu").resolve()


def state_root() -> Path:
    if override := os.environ.get("MOPPE_GPU_STATE"):
        return Path(override).expanduser().resolve()
    return (Path.home() / ".local/state/moppe-gpu").resolve()
