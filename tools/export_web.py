#!/usr/bin/env python3
"""Publish the public standard CrowPanel v1.2 build, never local credentials."""
from __future__ import annotations
import hashlib
import json
import os
import re
from pathlib import Path
import shutil
import struct
import subprocess
import sys
import zipfile

ROOT = Path(__file__).resolve().parents[1]
ENV = 'crowpanel_v12_local_ai'
NAME = 'Local Desk AI Assistant'
APP_OFFSET = 0x10000
APP_LIMIT = 0x640000
FLASH_SIZE = 0x1000000
FACTORY = 'local-desk-ai.factory.bin'
UPDATE = 'local-desk-ai.update.bin'
VOICE = 'local-desk-ai-voice-windows.zip'


def release_version(root=ROOT):
    match = re.search(r'APP_VERSION\s*=\s*"(\d+\.\d+\.\d+)"', (root/'src/main.cpp').read_text(encoding='utf-8'))
    if not match:
        raise ValueError('Firmware APP_VERSION not found')
    return match.group(1)


def build_version(root=ROOT):
    version = release_version(root)
    sha = os.environ.get('CF_PAGES_COMMIT_SHA') or os.environ.get('GITHUB_SHA') or ''
    if not sha:
        result = subprocess.run(['git', 'rev-parse', '--short=7', 'HEAD'], cwd=root, capture_output=True, text=True, check=False)
        sha = result.stdout.strip()
    return version + ('+g' + sha[:7].lower() if re.fullmatch(r'[0-9a-fA-F]{7,40}', sha) else '')


def sha256(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def esp_image(path, minimum):
    data = path.read_bytes()
    # ESP32-S3 image header chip ID = 9 (little endian, offset 12).
    if len(data) < minimum or data[0] != 0xe9 or int.from_bytes(data[12:14], 'little') != 9:
        raise ValueError(f'Invalid ESP32-S3 image: {path}')
    return data


def check_partitions(data):
    if not 512 <= len(data) <= 4096 or len(data) % 32:
        raise ValueError('Invalid partition table size')
    entries = {}
    for pos in range(0, len(data), 32):
        magic, typ, subtype, offset, size, label, flags = struct.unpack_from('<HBBII16sI', data, pos)
        if magic in (0xffff, 0xebeb):
            break
        if magic != 0x50aa or offset + size > FLASH_SIZE:
            raise ValueError('Invalid partition entry')
        entries[label.split(b'\0')[0].decode('ascii')] = (typ, subtype, offset, size, flags)
    expected = {'nvs': (1, 2, 0x9000, 0x5000, 0), 'otadata': (1, 0, 0xe000, 0x2000, 0),
                'app0': (0, 0x10, APP_OFFSET, APP_LIMIT, 0), 'app1': (0, 0x11, 0x650000, APP_LIMIT, 0),
                'spiffs': (1, 0x82, 0xc90000, 0x360000, 0), 'coredump': (1, 3, 0xff0000, 0x10000, 0)}
    if entries != expected:
        raise ValueError(f'Unexpected default_16MB partition layout: {entries}')


def manifest(binary, offset, version):
    return {'name': NAME, 'version': version, 'new_install_prompt_erase': True,
            'new_install_improv_wait_time': 0,
            'builds': [{'chipFamily': 'ESP32-S3', 'parts': [{'path': binary, 'offset': offset}]}]}


def write_json(path, value):
    path.write_text(json.dumps(value, indent=2)+'\n', encoding='utf-8')


def voice_archive(root, destination):
    # Explicit allowlist prevents bundling a private venv, debug recordings,
    # models, or unlisted local files by accident.
    files = ['LICENSE', 'THIRD_PARTY_NOTICES.md', 'START_VOICE_SERVER.cmd', 'CREATE_VOICE_SERVER_SHORTCUT.cmd',
             'docs/VOICE_SETUP.md', 'docs/LOCAL_NETWORK_CHECKLIST.md', 'server/LICENSE', 'server/README.md',
             'server/create_desktop_shortcut.ps1', 'server/download_whisper_model.py', 'server/local_ai_server.py',
             'server/pcm_whisper_compat.py', 'server/requirements.txt', 'server/start_voice_server.ps1',
             'server/verify_voice_environment.py', 'server/voice_server.config.ps1']
    with zipfile.ZipFile(destination, 'w', compression=zipfile.ZIP_DEFLATED) as z:
        for name in files:
            z.write(root/name, name)


def export(root=ROOT):
    if any((root/p).exists() or (root/p).is_symlink() for p in ('include/secrets.h','include/arduino_secrets.h','arduino_secrets.h')):
        raise ValueError('Refusing to export a build with local secrets present')
    build = root/'.pio/build'/ENV
    firmware = build/'firmware.bin'
    bootloader = build/'bootloader.bin'
    partitions = build/'partitions.bin'
    app = esp_image(firmware, 65536)
    boot = esp_image(bootloader, 2048)
    if len(app) > APP_LIMIT or len(boot) > 0x8000:
        raise ValueError('Firmware component exceeds partition size')
    # PlatformIO generates the QIO-capable bootloader with a DIO ROM header,
    # 80 MHz and 16 MB. Preserve that exact header instead of overriding QIO.
    if boot[2] != 2 or boot[3] != 0x4f:
        raise ValueError(f'Unexpected bootloader flash header: {boot[2:4].hex()} (expected DIO/80MHz/16MB)')
    check_partitions(partitions.read_bytes())
    core = Path(os.environ.get('PLATFORMIO_CORE_DIR', str(Path.home()/'.platformio'))).expanduser()
    boot_app0 = core/'packages/framework-arduinoespressif32/tools/partitions/boot_app0.bin'
    if boot_app0.stat().st_size != 0x2000:
        raise ValueError('Unexpected boot_app0 size')
    out = root/'web/firmware'
    out.mkdir(parents=True, exist_ok=True)
    subprocess.run([sys.executable, '-m', 'esptool', '--chip', 'esp32s3', 'merge_bin', '-o', str(out/FACTORY),
                    '0x0', str(bootloader), '0x8000', str(partitions), '0xe000', str(boot_app0),
                    '0x10000', str(firmware)], check=True)
    shutil.copyfile(firmware, out/UPDATE)
    voice_archive(root, out/VOICE)
    version = build_version(root)
    write_json(out/'manifest.json', manifest(FACTORY, 0, version))
    write_json(out/'manifest-update.json', manifest(UPDATE, APP_OFFSET, version))
    files = {name: {'sha256': sha256(out/name), 'bytes': (out/name).stat().st_size} for name in (FACTORY, UPDATE, VOICE)}
    (out/'SHA256SUMS.txt').write_text(''.join(f'{v["sha256"]}  {n}\n' for n,v in files.items()), encoding='ascii')
    write_json(out/'build-info.json', {'name': NAME, 'version': version, 'chip': 'ESP32-S3', 'environment': ENV, 'files': files})
    print('Exported', version)


if __name__ == '__main__':
    export()
