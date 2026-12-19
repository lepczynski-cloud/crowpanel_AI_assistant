#!/usr/bin/env python3
"""Fail closed if release files are missing, mismatched or incorrectly laid out."""
import json
from pathlib import Path
import re
import sys
import zipfile
from export_web import (ROOT, ENV, NAME, APP_OFFSET, APP_LIMIT, FLASH_SIZE, FACTORY, UPDATE, VOICE,
                        esp_image, check_partitions, sha256, release_version, manifest)


def verify(folder, expected_version):
    info = json.loads((folder/'build-info.json').read_text())
    version = info['version']
    if not re.fullmatch(re.escape(expected_version) + r'(?:\+g[0-9a-f]{7})?', version):
        raise ValueError('Unexpected version')
    if (info['name'], info['chip'], info['environment']) != (NAME, 'ESP32-S3', ENV):
        raise ValueError('Unexpected target')
    for name, binary, offset in [('manifest.json', FACTORY, 0), ('manifest-update.json', UPDATE, APP_OFFSET)]:
        if json.loads((folder/name).read_text()) != manifest(binary, offset, version):
            raise ValueError('Manifest mismatch: '+name)
    factory = esp_image(folder/FACTORY, APP_OFFSET+65536)
    app = esp_image(folder/UPDATE, 65536)
    if len(app) > APP_LIMIT or len(factory) > FLASH_SIZE or factory[APP_OFFSET:] != app:
        raise ValueError('Factory application differs from update or exceeds flash')
    if factory[2:4] != b'\x02\x4f':
        raise ValueError('Unexpected factory flash header')
    check_partitions(factory[0x8000:0x9000])
    if factory[0x9000:0xe000] != b'\xff'*0x5000:
        raise ValueError('Factory image must not contain NVS credentials')
    if set(info['files']) != {FACTORY, UPDATE, VOICE}:
        raise ValueError('Missing release files')
    sums = []
    for name in (FACTORY, UPDATE, VOICE):
        path = folder/name
        digest = sha256(path)
        if info['files'][name] != {'sha256': digest, 'bytes': path.stat().st_size}:
            raise ValueError('Checksum or size mismatch: '+name)
        sums.append(f'{digest}  {name}')
    if (folder/'SHA256SUMS.txt').read_text().splitlines() != sums:
        raise ValueError('Checksum list mismatch')
    with zipfile.ZipFile(folder/VOICE) as z:
        if z.testzip() or 'START_VOICE_SERVER.cmd' not in z.namelist() or 'server/LICENSE' not in z.namelist():
            raise ValueError('Voice companion archive failed verification')
    return version


if __name__ == '__main__':
    print('Validated release:', verify(Path(sys.argv[1]) if len(sys.argv)>1 else ROOT/'web/firmware', release_version()))
