"""PCM-only compatibility layer for faster-whisper on Windows.

faster-whisper imports PyAV at module import time even when the caller passes a
NumPy waveform. Local Desk AI receives one known format from the panel
(16-bit mono PCM WAV), decodes it with Python's wave module, and passes a
float32 NumPy array to faster-whisper. PyAV is therefore unnecessary for this
request path.

Some Windows App Control policies block PyAV's native extension modules. This
module registers a small in-memory placeholder before faster-whisper is
imported. The placeholder is never used to decode audio; it only prevents the
unused optional decoder from being loaded. If a caller tries to use the generic
file decoder, it fails with a clear message instead of silently changing the
security policy.
"""

# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (c) 2025-2026 lepczynski-cloud

from __future__ import annotations

import importlib.machinery
import sys
import types
from typing import Any, Dict

_MARKER = "__local_desk_ai_pcm_only__"
_ERROR_MESSAGE = (
    "PyAV is disabled in Local Desk AI's PCM-only speech path. "
    "Send 16-bit mono PCM WAV from the panel so the built-in wave/NumPy "
    "decoder can pass a waveform directly to faster-whisper."
)


class _UnavailableNamespace:
    def __getattr__(self, _name: str) -> Any:
        raise RuntimeError(_ERROR_MESSAGE)


def _unsupported(*_args: Any, **_kwargs: Any) -> Any:
    raise RuntimeError(_ERROR_MESSAGE)


def activate_pcm_only_pyav_stub() -> Dict[str, Any]:
    """Install a non-native ``av`` placeholder without importing PyAV.

    A real module that was already imported is left untouched. In normal Local
    Desk AI startup no code imports PyAV first, so the safe placeholder is used.
    """

    current = sys.modules.get("av")
    if current is not None:
        return {
            "mode": "pcm-wav-numpy",
            "pyav_required": False,
            "pyav_loaded": not bool(getattr(current, _MARKER, False)),
            "compatibility_stub": bool(getattr(current, _MARKER, False)),
            "app_control_safe": bool(getattr(current, _MARKER, False)),
        }

    stub = types.ModuleType("av")
    stub.__doc__ = _ERROR_MESSAGE
    stub.__version__ = "disabled-pcm-only"
    stub.__spec__ = importlib.machinery.ModuleSpec("av", loader=None, is_package=True)
    stub.__path__ = []
    setattr(stub, _MARKER, True)

    # These names make accidental generic decoding fail with an explicit error.
    stub.open = _unsupported
    stub.audio = _UnavailableNamespace()
    stub.error = types.SimpleNamespace(InvalidDataError=RuntimeError)

    sys.modules["av"] = stub
    return {
        "mode": "pcm-wav-numpy",
        "pyav_required": False,
        "pyav_loaded": False,
        "compatibility_stub": True,
        "app_control_safe": True,
    }


def pcm_audio_decoder_status() -> Dict[str, Any]:
    current = sys.modules.get("av")
    using_stub = bool(current is not None and getattr(current, _MARKER, False))
    return {
        "mode": "pcm-wav-numpy",
        "accepted_input": "16-bit mono PCM WAV",
        "pyav_required": False,
        "pyav_loaded": bool(current is not None and not using_stub),
        "compatibility_stub": using_stub,
        "app_control_safe": using_stub,
    }
