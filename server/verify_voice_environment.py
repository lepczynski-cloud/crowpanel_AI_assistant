"""Validate the private Windows Voice environment before Uvicorn starts.

Exit codes:
  0 - all required imports passed
  2 - a critical runtime dependency is unavailable

PyAV is intentionally not imported. The panel sends a fixed PCM WAV format,
which local_ai_server.py decodes with wave + NumPy before calling
faster-whisper with an ndarray.
"""

# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (c) 2025-2026 lepczynski-cloud

from __future__ import annotations

import importlib
import sys
from typing import Optional

from pcm_whisper_compat import activate_pcm_only_pyav_stub


def check_import(module_name: str, label: str) -> tuple[bool, Optional[object]]:
    try:
        module = importlib.import_module(module_name)
        version = getattr(module, "__version__", None)
        suffix = f" {version}" if version else ""
        print(f"[OK] {label}{suffix}")
        return True, module
    except Exception as exc:
        print(f"[FAIL] {label}: {type(exc).__name__}: {exc}")
        return False, None


def main() -> int:
    print(f"Python: {sys.version.split()[0]}")

    decoder = activate_pcm_only_pyav_stub()
    print(
        "[OK] PCM WAV decoder: wave + NumPy; "
        "PyAV is not loaded or required"
    )
    print(
        "[OK] Windows App Control compatibility: "
        f"{'enabled' if decoder['app_control_safe'] else 'native module already loaded'}"
    )

    critical_modules = [
        ("numpy", "NumPy"),
        ("ctranslate2", "CTranslate2"),
        ("tokenizers", "Tokenizers"),
        ("onnxruntime", "ONNX Runtime"),
        ("faster_whisper", "faster-whisper"),
        ("piper", "Piper TTS"),
        ("fastapi", "FastAPI"),
        ("uvicorn", "Uvicorn"),
    ]

    critical_ok = True
    for module_name, label in critical_modules:
        ok, _ = check_import(module_name, label)
        critical_ok = critical_ok and ok

    if not critical_ok:
        print(
            "[FAIL] Voice cannot start because a required runtime module is unavailable. "
            "The launcher will not repeatedly reinstall packages on every run."
        )
        return 2

    print("[OK] Local Voice runtime is ready.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
