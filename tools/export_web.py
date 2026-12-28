#!/usr/bin/env python3
"""Export browser-installable ESP32-S3 firmware and release metadata."""

from __future__ import annotations

import argparse
import hashlib
import json
import os
import re
import shutil
import struct
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
ENVIRONMENT = "crowpanel_v12_local_ai"
PRODUCT_NAME = "Local Desk AI Assistant"
FACTORY_NAME = "local-desk-ai.factory.bin"
UPDATE_NAME = "local-desk-ai.update.bin"
APP_OFFSET = 0x10000
APP_LIMIT = 0x640000
FLASH_SIZE = 0x1000000
MANIFEST_SCHEMA = "https://esphome.github.io/esp-web-tools/manifest.schema.json"
RELEASE_URL = "https://local-desk-ai.lepczynski.it/"


def release_version(root: Path = ROOT) -> str:
    value = (root / "VERSION").read_text(encoding="utf-8").strip()
    if not re.fullmatch(r"[0-9]+\.[0-9]+\.[0-9]+(?:-[0-9A-Za-z.-]+)?", value):
        raise ValueError(f"Invalid VERSION value: {value!r}")
    return value


def build_version(root: Path = ROOT) -> str:
    header = (root / "include" / "generated_version.h").read_text(encoding="utf-8")
    match = re.search(r'^#define LOCAL_DESK_AI_VERSION "([^"]+)"$', header, re.MULTILINE)
    if not match or not re.fullmatch(r"[0-9]+\.[0-9]+\.[0-9]+(?:-[0-9A-Za-z.-]+)?(?:\+g[0-9a-f]{7})?", match.group(1)):
        raise ValueError("Generated firmware build version is missing or invalid")
    return match.group(1)


def source_revision(root: Path = ROOT) -> str:
    for key in ("CF_PAGES_COMMIT_SHA", "SOURCE_REVISION"):
        supplied = os.environ.get(key, "")
        if re.fullmatch(r"[0-9a-fA-F]{7,40}", supplied):
            return supplied[:12].lower()
    try:
        result = subprocess.run(
            ["git", "rev-parse", "--short=12", "HEAD"],
            cwd=root,
            capture_output=True,
            text=True,
            check=False,
        )
        value = result.stdout.strip()
        if result.returncode == 0 and re.fullmatch(r"[0-9a-fA-F]{7,12}", value):
            return value.lower()
    except OSError:
        pass
    return "source-package"


def sha256_file(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        for chunk in iter(lambda: stream.read(1024 * 1024), b""):
            digest.update(chunk)
    return digest.hexdigest()


def validate_esp_image(path: Path, minimum_size: int) -> bytes:
    if not path.is_file() or path.stat().st_size < minimum_size:
        raise ValueError(f"Missing or unexpectedly small firmware component: {path}")
    data = path.read_bytes()
    if data[0] != 0xE9 or int.from_bytes(data[12:14], "little") != 9:
        raise ValueError(f"Not an ESP32-S3 image: {path}")
    return data


def validate_partitions(data: bytes) -> None:
    if not 512 <= len(data) <= 4096 or len(data) % 32:
        raise ValueError("Invalid partition table size")
    entries: dict[str, tuple[int, int, int, int, int]] = {}
    for position in range(0, len(data), 32):
        magic, kind, subtype, offset, size, label, flags = struct.unpack_from(
            "<HBBII16sI", data, position
        )
        if magic in (0xFFFF, 0xEBEB):
            break
        if magic != 0x50AA or offset + size > FLASH_SIZE:
            raise ValueError("Invalid partition entry")
        entries[label.split(b"\0")[0].decode("ascii")] = (
            kind,
            subtype,
            offset,
            size,
            flags,
        )
    expected = {
        "nvs": (1, 2, 0x9000, 0x5000, 0),
        "otadata": (1, 0, 0xE000, 0x2000, 0),
        "app0": (0, 0x10, APP_OFFSET, APP_LIMIT, 0),
        "app1": (0, 0x11, 0x650000, APP_LIMIT, 0),
        "spiffs": (1, 0x82, 0xC90000, 0x360000, 0),
        "coredump": (1, 3, 0xFF0000, 0x10000, 0),
    }
    if entries != expected:
        raise ValueError(f"Unexpected default_16MB partition layout: {entries}")


def find_boot_app0(root: Path = ROOT) -> Path:
    core = Path(
        os.environ.get("PLATFORMIO_CORE_DIR", str(root / ".platformio"))
    ).expanduser()
    candidates = (
        core / "packages/framework-arduinoespressif32/tools/partitions/boot_app0.bin",
        Path.home()
        / ".platformio/packages/framework-arduinoespressif32/tools/partitions/boot_app0.bin",
    )
    for candidate in candidates:
        if candidate.is_file() and candidate.stat().st_size == 0x2000:
            return candidate
    raise FileNotFoundError("boot_app0.bin was not found. Build the firmware first.")


def base_manifest(version: str, summary: str) -> dict:
    return {
        "$schema": MANIFEST_SCHEMA,
        "name": PRODUCT_NAME,
        "version": version,
        "summary": summary,
        "release_url": RELEASE_URL,
        "new_install_improv_wait_time": 0,
    }


def factory_manifest(version: str) -> dict:
    value = base_manifest(
        version,
        "Clean installation for the supported CrowPanel Advance 7-inch ESP32-S3. Saved settings are reset.",
    )
    value["new_install_prompt_erase"] = True
    value["builds"] = [
        {
            "chipFamily": "ESP32-S3",
            "parts": [{"path": FACTORY_NAME, "offset": 0}],
        }
    ]
    return value


def update_manifest(version: str) -> dict:
    value = base_manifest(
        version,
        "Firmware update. Leave erase disabled to keep Wi-Fi, LocalAI and model settings.",
    )
    value["new_install_prompt_erase"] = True
    value["builds"] = [
        {
            "chipFamily": "ESP32-S3",
            "parts": [{"path": UPDATE_NAME, "offset": APP_OFFSET}],
        }
    ]
    return value


def write_json(path: Path, value: object) -> None:
    path.write_text(json.dumps(value, indent=2) + "\n", encoding="utf-8")


def merge_command(
    python_executable: str,
    factory: Path,
    bootloader: Path,
    partitions: Path,
    boot_app0: Path,
    firmware: Path,
) -> list[str]:
    return [
        python_executable,
        "-m",
        "esptool",
        "--chip",
        "esp32s3",
        "merge_bin",
        "-o",
        str(factory),
        "0x0",
        str(bootloader),
        "0x8000",
        str(partitions),
        "0xe000",
        str(boot_app0),
        "0x10000",
        str(firmware),
    ]


def export(
    root: Path = ROOT, python_executable: str = sys.executable, dry_run: bool = False
) -> dict:
    for private_file in (
        "include/secrets.h",
        "include/arduino_secrets.h",
        "arduino_secrets.h",
    ):
        candidate = root / private_file
        if candidate.exists() or candidate.is_symlink():
            raise ValueError(f"Refusing to export with local secrets present: {private_file}")

    build = root / ".pio" / "build" / ENVIRONMENT
    firmware = build / "firmware.bin"
    bootloader = build / "bootloader.bin"
    partitions = build / "partitions.bin"
    output = root / "web" / "firmware"
    factory = output / FACTORY_NAME

    if dry_run:
        placeholder = Path("<framework>") / "boot_app0.bin"
        return {
            "version": build_version(root),
            "factory_command": merge_command(
                python_executable,
                factory,
                bootloader,
                partitions,
                placeholder,
                firmware,
            ),
            "update_parts": [UPDATE_NAME],
        }

    app_data = validate_esp_image(firmware, 65536)
    boot_data = validate_esp_image(bootloader, 2048)
    if len(app_data) > APP_LIMIT or len(boot_data) > 0x8000:
        raise ValueError("Firmware component exceeds its partition")
    if boot_data[2] != 2 or boot_data[3] != 0x4F:
        raise ValueError(
            "Unexpected bootloader flash header. Expected DIO, 80 MHz and 16 MB."
        )

    partition_data = partitions.read_bytes()
    validate_partitions(partition_data)
    boot_app0 = find_boot_app0(root)

    if output.exists():
        shutil.rmtree(output)
    output.mkdir(parents=True)

    subprocess.run(
        merge_command(
            python_executable,
            factory,
            bootloader,
            partitions,
            boot_app0,
            firmware,
        ),
        cwd=root,
        check=True,
    )

    shutil.copy2(firmware, output / UPDATE_NAME)

    factory_data = validate_esp_image(factory, APP_OFFSET + 65536)
    if len(factory_data) > FLASH_SIZE:
        raise ValueError("Merged factory image exceeds configured flash size")
    if factory_data[APP_OFFSET : APP_OFFSET + len(app_data)] != app_data:
        raise ValueError("Merged factory application differs from the update image")
    if factory_data[0x9000:0xE000] != b"\xFF" * 0x5000:
        raise ValueError("Factory image unexpectedly contains NVS data")

    version = build_version(root)
    write_json(output / "manifest.json", factory_manifest(version))
    write_json(output / "manifest-update.json", update_manifest(version))

    published = [FACTORY_NAME, UPDATE_NAME]
    files = {
        name: {
            "sha256": sha256_file(output / name),
            "bytes": (output / name).stat().st_size,
        }
        for name in published
    }
    (output / "SHA256SUMS.txt").write_text(
        "".join(f'{files[name]["sha256"]}  {name}\n' for name in published),
        encoding="ascii",
    )
    write_json(
        output / "build-info.json",
        {
            "name": PRODUCT_NAME,
            "release_version": release_version(root),
            "version": version,
            "revision": source_revision(root),
            "chip": "ESP32-S3",
            "environment": ENVIRONMENT,
            "flash_size": "16MB",
            "settings_partition": "nvs@0x9000",
            "normal_update_preserves_settings": True,
            "files": files,
        },
    )
    print(f"Published firmware v{version} to {output}")
    return {
        "factory": factory_manifest(version),
        "update": update_manifest(version),
        "files": files,
    }


def main() -> int:
    parser = argparse.ArgumentParser(
        description="Export browser-installable CrowPanel ESP32-S3 firmware"
    )
    parser.add_argument("--dry-run", action="store_true")
    args = parser.parse_args()
    try:
        result = export(dry_run=args.dry_run)
        if args.dry_run:
            print(json.dumps(result, indent=2))
    except (OSError, ValueError, subprocess.CalledProcessError) as error:
        print(f"ERROR: {error}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
