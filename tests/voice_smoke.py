"""Optional smoke test using an installed Voice environment and mocked models.

Run from the root with a Python environment containing Voice requirements and
httpx. Not part of Cloudflare's firmware-only build.
"""
import io
import os
from pathlib import Path
import struct
import sys
import unittest
from types import SimpleNamespace
from unittest.mock import patch
import wave

os.environ['PRELOAD_MODELS'] = 'false'
os.environ['STT_SAVE_LAST_WAV'] = 'false'
sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'server'))
from fastapi.testclient import TestClient
import local_ai_server as server


def wav(rate, frames):
    out = io.BytesIO()
    with wave.open(out, 'wb') as stream:
        stream.setnchannels(1)
        stream.setsampwidth(2)
        stream.setframerate(rate)
        stream.writeframes(struct.pack('<h',400)*frames)
    return out.getvalue()


class VoiceSmoke(unittest.TestCase):
    def test_request_limits(self):
        with TestClient(server.app) as c:
            for path in ('/api/stt','/api/generate'):
                self.assertEqual(c.post(path,content=b'x'*(1024*1024+1)).status_code,413)
            self.assertEqual(c.post('/api/tts',content=b'x'*(16*1024+1)).status_code,413)
            self.assertEqual(c.post('/api/tts',content=iter([b'x'*9000,b'y'*9000])).status_code,413)

    def test_invalid_input(self):
        with TestClient(server.app) as c:
            for invalid in (b'bad', wav(1,10), wav(16000,240001), wav(16000,96000)[:-5]):
                self.assertEqual(c.post('/api/stt',content=invalid).status_code,400)
            for invalid in (['bad'],{'text':123}, {'text':''}):
                self.assertEqual(c.post('/api/tts',json=invalid).status_code,400)

    def test_standard_panel_audio(self):
        audio=wav(16000,96000)
        samples, _=server._decode_pcm_wav(audio)
        self.assertEqual(len(samples),96000)
        with TestClient(server.app) as c, patch.object(server,'_load_whisper_model',return_value=object()), patch.object(server,'_transcribe_once',return_value=('Hello',SimpleNamespace(language='en',language_probability=.9))):
            response=c.post('/api/stt',content=audio)
            self.assertEqual(response.status_code,200)
            self.assertEqual(response.json()['text'],'Hello')
            self.assertIsNone(response.json()['saved_wav'])


if __name__ == '__main__': unittest.main()
