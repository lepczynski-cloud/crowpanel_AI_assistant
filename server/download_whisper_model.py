"""Download a faster-whisper/CTranslate2 model into a deterministic local folder."""

# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (c) 2025-2026 lepczynski-cloud

from __future__ import annotations

import argparse
from pathlib import Path

from huggingface_hub import snapshot_download


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("--repository", required=True)
    parser.add_argument("--output", required=True)
    args = parser.parse_args()

    output = Path(args.output).resolve()
    output.mkdir(parents=True, exist_ok=True)
    print(f"Downloading {args.repository} to {output}", flush=True)
    snapshot_download(repo_id=args.repository, local_dir=str(output))
    print("Whisper model download completed.", flush=True)


if __name__ == "__main__":
    main()
