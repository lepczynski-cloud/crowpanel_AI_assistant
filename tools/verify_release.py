#!/usr/bin/env python3
"""Fail closed if published firmware files or manifests are inconsistent."""

from __future__ import annotations

import json
import re
import sys
from pathlib import Path

from export_web import (
    APP_LIMIT,
    APP_OFFSET,
    ENVIRONMENT,
    FACTORY_NAME,
    FLASH_SIZE,
    PRODUCT_NAME,
    ROOT,
    UPDATE_NAME,
    build_version,
    factory_manifest,
    release_version,
    sha256_file,
    update_manifest,
    validate_esp_image,
    validate_partitions,
)


def verify(folder: Path, expected_version: str) -> str:
    info = json.loads((folder / "build-info.json").read_text(encoding="utf-8"))
    version = info.get("version", "")
    if version != expected_version:
        raise ValueError("Unexpected release version")
    if not re.fullmatch(r"[0-9]+\.[0-9]+\.[0-9]+(?:[-+][0-9A-Za-z.-]+)?", version):
        raise ValueError("Invalid version format")
    if (info.get("name"), info.get("chip"), info.get("environment")) != (
        PRODUCT_NAME,
        "ESP32-S3",
        ENVIRONMENT,
    ):
        raise ValueError("Unexpected release target")
    if info.get("release_version") != release_version():
        raise ValueError("Unexpected base release version")
    if info.get("settings_partition") != "nvs@0x9000":
        raise ValueError("Unexpected settings partition")
    if info.get("normal_update_preserves_settings") is not True:
        raise ValueError("Update metadata does not promise settings preservation")

    factory_data = json.loads((folder / "manifest.json").read_text(encoding="utf-8"))
    update_data = json.loads(
        (folder / "manifest-update.json").read_text(encoding="utf-8")
    )
    if factory_data != factory_manifest(version):
        raise ValueError("Factory manifest mismatch")
    if update_data != update_manifest(version):
        raise ValueError("Update manifest mismatch")

    factory = validate_esp_image(folder / FACTORY_NAME, APP_OFFSET + 65536)
    app = validate_esp_image(folder / UPDATE_NAME, 65536)
    if len(app) > APP_LIMIT or len(factory) > FLASH_SIZE:
        raise ValueError("Firmware exceeds flash layout")
    if factory[2] != 2 or factory[3] != 0x4F:
        raise ValueError("Unexpected browser bootloader flash header")
    validate_partitions(factory[0x8000:0x9000])
    if factory[0xE000:0x10000] == b"\xFF" * 0x2000:
        raise ValueError("Factory image is missing OTA boot data")
    if factory[APP_OFFSET : APP_OFFSET + len(app)] != app:
        raise ValueError("Factory application differs from update image")
    if factory[0x9000:0xE000] != b"\xFF" * 0x5000:
        raise ValueError("Factory image contains NVS data")

    published = [FACTORY_NAME, UPDATE_NAME]
    if set(info.get("files", {})) != set(published):
        raise ValueError("Missing or unexpected release files")

    sums: list[str] = []
    for name in published:
        path = folder / name
        digest = sha256_file(path)
        expected = {"sha256": digest, "bytes": path.stat().st_size}
        if info["files"].get(name) != expected:
            raise ValueError(f"Checksum or size mismatch: {name}")
        sums.append(f"{digest}  {name}")
    if (folder / "SHA256SUMS.txt").read_text(encoding="ascii").splitlines() != sums:
        raise ValueError("Checksum list mismatch")
    return version


if __name__ == "__main__":
    target = Path(sys.argv[1]) if len(sys.argv) > 1 else ROOT / "web" / "firmware"
    print("Validated release:", verify(target, build_version()))
