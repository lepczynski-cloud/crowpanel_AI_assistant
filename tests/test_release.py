"""Offline tests of the release contract (synthetic binaries are never published)."""
import json
from pathlib import Path
import struct
import sys
import tempfile
import unittest
import zipfile
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'tools'))
import export_web as e
import verify_release as v


def partition_table():
    rows = [('nvs',1,2,0x9000,0x5000),('otadata',1,0,0xe000,0x2000),('app0',0,0x10,0x10000,0x640000),
            ('app1',0,0x11,0x650000,0x640000),('spiffs',1,0x82,0xc90000,0x360000),('coredump',1,3,0xff0000,0x10000)]
    return b''.join(struct.pack('<HBBII16sI',0x50aa,t,st,off,size,label.encode(),0) for label,t,st,off,size in rows).ljust(3072,b'\xff')


def image(size):
    out = bytearray(size)
    out[0] = 0xe9
    out[2:4] = b'\x02\x4f'
    out[12] = 9
    return bytes(out)


class ReleaseTests(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.folder = Path(self.tmp.name)
        self.version = e.release_version()
        app = image(65536)
        factory = bytearray(b'\xff'*(e.APP_OFFSET+len(app)))
        factory[:4096] = image(4096)
        factory[0x8000:0x8c00] = partition_table()
        factory[e.APP_OFFSET:] = app
        (self.folder/e.FACTORY).write_bytes(factory)
        (self.folder/e.UPDATE).write_bytes(app)
        e.voice_archive(e.ROOT, self.folder/e.VOICE)
        e.write_json(self.folder/'manifest.json',e.manifest(e.FACTORY,0,self.version))
        e.write_json(self.folder/'manifest-update.json',e.manifest(e.UPDATE,e.APP_OFFSET,self.version))
        self.update_checksums()

    def update_checksums(self):
        files = {n:{'sha256':e.sha256(self.folder/n),'bytes':(self.folder/n).stat().st_size} for n in (e.FACTORY,e.UPDATE,e.VOICE)}
        e.write_json(self.folder/'build-info.json',{'name':e.NAME,'chip':'ESP32-S3','environment':e.ENV,'version':self.version,'files':files})
        (self.folder/'SHA256SUMS.txt').write_text(''.join(f'{d["sha256"]}  {n}\n' for n,d in files.items()))

    def test_valid_release(self):
        self.assertEqual(v.verify(self.folder,self.version),self.version)

    def test_bad_manifest_offset(self):
        e.write_json(self.folder/'manifest-update.json',e.manifest(e.UPDATE,0,self.version))
        with self.assertRaises(ValueError): v.verify(self.folder,self.version)

    def test_wrong_chip(self):
        data = bytearray((self.folder/e.UPDATE).read_bytes()); data[12]=0
        (self.folder/e.UPDATE).write_bytes(data)
        with self.assertRaises(ValueError): v.verify(self.folder,self.version)

    def test_corrupted_binary(self):
        data = bytearray((self.folder/e.UPDATE).read_bytes()); data[100]=2
        (self.folder/e.UPDATE).write_bytes(data)
        with self.assertRaises(ValueError): v.verify(self.folder,self.version)

    def test_factory_contains_nvs(self):
        data = bytearray((self.folder/e.FACTORY).read_bytes()); data[0x9000]=0
        (self.folder/e.FACTORY).write_bytes(data)
        self.update_checksums()
        with self.assertRaises(ValueError): v.verify(self.folder,self.version)

    def test_bad_partition_layout(self):
        data = bytearray(partition_table()); data[4]=1
        with self.assertRaises(ValueError): e.check_partitions(data)

    def test_voice_zip_allowlist(self):
        with zipfile.ZipFile(self.folder/e.VOICE) as z:
            self.assertIn('server/requirements.txt',z.namelist())
            self.assertIn('server/LICENSE',z.namelist())
            self.assertTrue(all(not any(x in n for x in ('/.venv/','/models/','/debug/','secrets.h')) for n in z.namelist()))

    def test_public_export_refuses_secrets(self):
        (self.folder/'include').mkdir()
        (self.folder/'include/secrets.h').write_text('private')
        with self.assertRaisesRegex(ValueError,'secrets'): e.export(self.folder)

    def test_commit_version(self):
        with patch.dict('os.environ',{'CF_PAGES_COMMIT_SHA':'0123456789abcdef'}):
            self.assertEqual(e.build_version(),self.version+'+g0123456')

if __name__ == '__main__': unittest.main()
