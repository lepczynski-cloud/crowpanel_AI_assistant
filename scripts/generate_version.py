#!/usr/bin/env python3
"""Generate release and build version macros from VERSION and the source revision."""
from __future__ import annotations

import os
import re
import subprocess
from pathlib import Path

VERSION_RE = re.compile(r"^[0-9]+\.[0-9]+\.[0-9]+(?:-[0-9A-Za-z.-]+)?$")
REVISION_RE = re.compile(r"^[0-9a-fA-F]{7,40}$")


def source_revision(root: Path) -> str:
    for key in ("CF_PAGES_COMMIT_SHA", "SOURCE_REVISION"):
        value = os.environ.get(key, "")
        if REVISION_RE.fullmatch(value):
            return value[:12].lower()
    try:
        result = subprocess.run(
            ["git", "rev-parse", "--short=12", "HEAD"],
            cwd=root,
            capture_output=True,
            text=True,
            check=False,
        )
        value = result.stdout.strip()
        if result.returncode == 0 and REVISION_RE.fullmatch(value):
            return value.lower()
    except OSError:
        pass
    return ""


def main(root: Path) -> int:
    release = (root / "VERSION").read_text(encoding="utf-8").strip()
    if not VERSION_RE.fullmatch(release):
        raise SystemExit(f"Invalid VERSION value: {release!r}")

    revision = source_revision(root)
    build = release + ("+g" + revision[:7] if revision else "")
    header = root / "include" / "generated_version.h"
    content = (
        "#pragma once\n\n"
        "// Generated from VERSION and the current source revision.\n"
        f'#define LOCAL_DESK_AI_RELEASE_VERSION "{release}"\n'
        f'#define LOCAL_DESK_AI_VERSION "{build}"\n'
        f'#define LOCAL_DESK_AI_REVISION "{revision or "source-package"}"\n'
    )
    if not header.exists() or header.read_text(encoding="utf-8") != content:
        header.parent.mkdir(parents=True, exist_ok=True)
        header.write_text(content, encoding="utf-8", newline="\n")
        print(f"Generated {header.relative_to(root)} for v{build}")
    return 0


if "Import" in globals():
    Import("env")  # type: ignore[name-defined]
    main(Path(env.subst("$PROJECT_DIR")).resolve())  # type: ignore[name-defined]
elif __name__ == "__main__":
    raise SystemExit(main(Path(__file__).resolve().parents[1]))
