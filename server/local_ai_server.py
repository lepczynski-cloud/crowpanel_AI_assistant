"""Local speech companion for Local Desk AI Assistant.

The ESP32 talks directly to Ollama for text generation. This optional FastAPI
service adds fully local speech-to-text with faster-whisper and text-to-speech
with Piper. It is designed to be started only when Voice is needed.

Endpoints:
  GET  /health
  POST /api/stt       raw PCM WAV -> {"text": "..."}
  POST /api/tts       {"text": "..."} -> audio/wav
  POST /api/generate  local Ollama-compatible proxy

No cloud inference API is used. Model downloads performed by the one-click
launcher are the only network-dependent setup step.
"""

# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (c) 2025-2026 lepczynski-cloud

from __future__ import annotations

from contextlib import asynccontextmanager
import importlib.util
import io
import json
import math
import os
import shutil
import struct
import tempfile
import threading
import traceback
import wave
from pathlib import Path
from typing import Any, Dict, Optional, Tuple

import numpy as np
import requests
from fastapi import FastAPI, HTTPException, Request
from fastapi.responses import FileResponse, JSONResponse, Response
from starlette.background import BackgroundTask

from pcm_whisper_compat import activate_pcm_only_pyav_stub, pcm_audio_decoder_status

APP_NAME = "Local Desk AI Voice Server"
APP_VERSION = "0.5.9"
OLLAMA_BASE_URL = os.environ.get("OLLAMA_BASE_URL", "http://127.0.0.1:11434").rstrip("/")

WHISPER_MODEL = os.environ.get("WHISPER_MODEL", "./models/faster-whisper-small")
WHISPER_DEVICE = os.environ.get("WHISPER_DEVICE", "cpu")
WHISPER_COMPUTE_TYPE = os.environ.get("WHISPER_COMPUTE_TYPE", "int8")
WHISPER_LANGUAGE = (os.environ.get("WHISPER_LANGUAGE", "en") or "").strip() or None
WHISPER_BEAM_SIZE = max(1, int(os.environ.get("WHISPER_BEAM_SIZE", "5")))
WHISPER_NO_SPEECH_THRESHOLD = min(1.0, max(0.0, float(os.environ.get("WHISPER_NO_SPEECH_THRESHOLD", "0.82"))))
WHISPER_VAD_FILTER = os.getenv("WHISPER_VAD_FILTER", "false").strip().lower() in {
    "1", "true", "yes", "on"
}
WHISPER_NORMALIZE_AUDIO = os.getenv("WHISPER_NORMALIZE_AUDIO", "true").strip().lower() in {
    "1", "true", "yes", "on"
}
WHISPER_TRIM_SILENCE = os.getenv("WHISPER_TRIM_SILENCE", "true").strip().lower() in {
    "1", "true", "yes", "on"
}
WHISPER_RETRY_AUTO_LANGUAGE = os.getenv(
    "WHISPER_RETRY_AUTO_LANGUAGE", "true"
).strip().lower() in {"1", "true", "yes", "on"}
PRELOAD_MODELS = os.getenv("PRELOAD_MODELS", "true").strip().lower() in {
    "1", "true", "yes", "on"
}
PIPER_STARTUP_SELF_TEST = os.getenv(
    "PIPER_STARTUP_SELF_TEST", "true"
).strip().lower() in {"1", "true", "yes", "on"}

STT_SAVE_LAST_WAV = os.getenv("STT_SAVE_LAST_WAV", "false").strip().lower() in {
    "1", "true", "yes", "on"
}
DEBUG_DIR = Path(os.getenv("CROWPANEL_DEBUG_DIR", "./debug"))

PIPER_MODEL = os.environ.get("PIPER_MODEL", "").strip()
PIPER_CONFIG = os.environ.get("PIPER_CONFIG", "").strip()
TTS_SAMPLE_RATE_HINT = os.environ.get("TTS_SAMPLE_RATE_HINT", "22050")

# Install the in-memory placeholder before faster-whisper is imported. The
# panel WAV path is decoded below with wave + NumPy, so PyAV is not needed.
_PCM_DECODER_STATUS = activate_pcm_only_pyav_stub()

_whisper_model: Optional[Any] = None
_piper_voice: Optional[Any] = None
_whisper_load_error = ""
_piper_load_error = ""
_piper_self_test_ok = False
_piper_self_test_error = ""
_model_lock = threading.Lock()


def _looks_like_local_path(value: str) -> bool:
    path = Path(value)
    return path.is_absolute() or "/" in value or "\\" in value or value.startswith(".")


def _whisper_model_files_ready() -> bool:
    if not _looks_like_local_path(WHISPER_MODEL):
        return True
    model_path = Path(WHISPER_MODEL)
    return (
        model_path.exists()
        and (model_path / "model.bin").exists()
        and (model_path / "config.json").exists()
    )


def _pyav_readiness() -> Dict[str, Any]:
    """Return compatibility information without importing the native PyAV DLLs."""

    status = pcm_audio_decoder_status()
    status["startup"] = _PCM_DECODER_STATUS
    return status


def _load_whisper_model() -> Any:
    global _whisper_model, _whisper_load_error
    if _whisper_model is not None:
        return _whisper_model

    with _model_lock:
        if _whisper_model is not None:
            return _whisper_model

        try:
            activate_pcm_only_pyav_stub()
            from faster_whisper import WhisperModel
        except Exception as exc:
            _whisper_load_error = f"faster-whisper import failed: {exc}"
            raise HTTPException(status_code=503, detail=_whisper_load_error) from exc

        if not _whisper_model_files_ready():
            _whisper_load_error = (
                f"Whisper model path is incomplete: {WHISPER_MODEL}. "
                "Run START_VOICE_SERVER.cmd again to repair the local model."
            )
            raise HTTPException(status_code=503, detail=_whisper_load_error)

        kwargs: Dict[str, Any] = {
            "device": WHISPER_DEVICE,
            "compute_type": WHISPER_COMPUTE_TYPE,
        }
        try:
            try:
                _whisper_model = WhisperModel(
                    WHISPER_MODEL, local_files_only=True, **kwargs
                )
            except TypeError:
                _whisper_model = WhisperModel(WHISPER_MODEL, **kwargs)
            _whisper_load_error = ""
        except Exception as exc:
            _whisper_load_error = f"Whisper model load failed: {exc}"
            raise HTTPException(status_code=503, detail=_whisper_load_error) from exc

    return _whisper_model


def _piper_model_files_ready() -> bool:
    if not PIPER_MODEL:
        return False
    model_path = Path(PIPER_MODEL)
    config_path = Path(PIPER_CONFIG) if PIPER_CONFIG else Path(str(model_path) + ".json")
    return model_path.exists() and config_path.exists()


def _load_piper_voice() -> Any:
    global _piper_voice, _piper_load_error
    if _piper_voice is not None:
        return _piper_voice

    with _model_lock:
        if _piper_voice is not None:
            return _piper_voice
        if not PIPER_MODEL:
            _piper_load_error = "Piper is not configured"
            raise HTTPException(
                status_code=501,
                detail=(
                    "Piper TTS is not configured. Run the updated "
                    "START_VOICE_SERVER.cmd once, or disable TTS on the panel."
                ),
            )
        if not _piper_model_files_ready():
            _piper_load_error = f"Piper voice files are incomplete: {PIPER_MODEL}"
            raise HTTPException(status_code=503, detail=_piper_load_error)

        try:
            from piper import PiperVoice

            _piper_voice = PiperVoice.load(
                PIPER_MODEL,
                config_path=PIPER_CONFIG or None,
            )
            _piper_load_error = ""
        except Exception as exc:
            _piper_load_error = f"Piper voice load failed: {exc}"
            raise HTTPException(status_code=503, detail=_piper_load_error) from exc

    return _piper_voice


def _whisper_readiness() -> Dict[str, Any]:
    dependency_ready = importlib.util.find_spec("faster_whisper") is not None
    files_ready = _whisper_model_files_ready()
    return {
        "ready": dependency_ready and files_ready and not _whisper_load_error,
        "dependency_ready": dependency_ready,
        "model_files_ready": files_ready,
        "loaded": _whisper_model is not None,
        "load_error": _whisper_load_error or None,
        "model": WHISPER_MODEL,
        "language": WHISPER_LANGUAGE or "auto",
        "beam_size": WHISPER_BEAM_SIZE,
        "no_speech_threshold": WHISPER_NO_SPEECH_THRESHOLD,
    }


def _run_piper_self_test() -> None:
    """Synthesize a tiny in-memory WAV so health never reports a false ready state."""

    global _piper_self_test_ok, _piper_self_test_error
    voice = _load_piper_voice()
    output = io.BytesIO()
    try:
        with wave.open(output, "wb") as wav_file:
            voice.synthesize_wav("Voice ready.", wav_file)
        wav_bytes = output.getvalue()
        if len(wav_bytes) <= 44 or not wav_bytes.startswith(b"RIFF"):
            raise RuntimeError("Piper returned an invalid or empty WAV")
        _piper_self_test_ok = True
        _piper_self_test_error = ""
    except Exception as exc:
        _piper_self_test_ok = False
        _piper_self_test_error = f"Piper synthesis self-test failed: {exc}"
        raise HTTPException(status_code=503, detail=_piper_self_test_error) from exc


def _piper_readiness() -> Dict[str, Any]:
    configured = bool(PIPER_MODEL)
    dependency_ready = importlib.util.find_spec("piper") is not None
    files_ready = _piper_model_files_ready() if configured else False
    base_ready = configured and dependency_ready and files_ready and not _piper_load_error
    self_test_ready = _piper_self_test_ok if PIPER_STARTUP_SELF_TEST else True
    return {
        "configured": configured,
        "ready": base_ready and self_test_ready and not _piper_self_test_error,
        "dependency_ready": dependency_ready,
        "model_files_ready": files_ready,
        "loaded": _piper_voice is not None,
        "startup_self_test_enabled": PIPER_STARTUP_SELF_TEST,
        "startup_self_test_ok": _piper_self_test_ok if PIPER_STARTUP_SELF_TEST else None,
        "load_error": _piper_load_error or None,
        "self_test_error": _piper_self_test_error or None,
        "model": PIPER_MODEL or None,
    }


def preload_local_models() -> None:
    """Load models when the on-demand service starts.

    The service is not installed as a Windows background service. Preloading is
    therefore useful: once the user opens the launcher, the first panel request
    does not race model initialization.
    """

    if not PRELOAD_MODELS:
        return

    print("[Local Desk AI] Preloading faster-whisper...", flush=True)
    try:
        _load_whisper_model()
        print("[Local Desk AI] faster-whisper is ready.", flush=True)
    except Exception as exc:  # server remains available for a useful /health response
        print(f"[Local Desk AI] Whisper preload failed: {exc}", flush=True)

    if PIPER_MODEL:
        print("[Local Desk AI] Preloading Piper English voice...", flush=True)
        try:
            _load_piper_voice()
            if PIPER_STARTUP_SELF_TEST:
                print("[Local Desk AI] Running Piper WAV self-test...", flush=True)
                _run_piper_self_test()
            print("[Local Desk AI] Piper TTS is ready.", flush=True)
        except Exception as exc:
            print(f"[Local Desk AI] Piper preload/self-test failed: {exc}", flush=True)


@asynccontextmanager
async def lifespan(_app):
    preload_local_models()
    yield


app = FastAPI(title=APP_NAME, version=APP_VERSION, lifespan=lifespan)


async def _limited_body(request: Request, maximum: int) -> bytes:
    """Bound both Content-Length and chunked bodies before allocating memory."""
    declared = request.headers.get("content-length")
    if declared is not None:
        try:
            size = int(declared)
        except ValueError as exc:
            raise HTTPException(status_code=400, detail="Invalid Content-Length") from exc
        if size < 0:
            raise HTTPException(status_code=400, detail="Invalid Content-Length")
        if size > maximum:
            raise HTTPException(status_code=413, detail="Request too large")
    body = bytearray()
    async for chunk in request.stream():
        if len(body) + len(chunk) > maximum:
            raise HTTPException(status_code=413, detail="Request too large")
        body.extend(chunk)
    return bytes(body)


@app.get("/health")
def health() -> JSONResponse:
    stt = _whisper_readiness()
    tts = _piper_readiness()
    payload = {
        "ok": bool(stt["ready"]),
        "name": APP_NAME,
        "version": APP_VERSION,
        "ollama_base_url": OLLAMA_BASE_URL,
        "stt": stt,
        "tts": tts,
        "pyav": _pyav_readiness(),
        "defaults": {
            "language": WHISPER_LANGUAGE or "auto",
            "vad_filter": WHISPER_VAD_FILTER,
            "normalize_audio": WHISPER_NORMALIZE_AUDIO,
            "trim_silence": WHISPER_TRIM_SILENCE,
            "no_speech_threshold": WHISPER_NO_SPEECH_THRESHOLD,
            "piper_startup_self_test": PIPER_STARTUP_SELF_TEST,
        },
    }
    return JSONResponse(payload, status_code=200 if payload["ok"] else 503)


@app.post("/api/generate")
async def generate_proxy(request: Request) -> Response:
    payload = await _limited_body(request, 1024 * 1024)
    # This optional compatibility endpoint must never forward local prompts
    # to an environment proxy or follow an upstream HTTP redirect.
    try:
        with requests.Session() as session:
            session.trust_env = False
            with session.post(
                f"{OLLAMA_BASE_URL}/api/generate",
                data=payload,
                headers={"Content-Type": "application/json"},
                timeout=(5, 120),
                allow_redirects=False,
                stream=True,
            ) as upstream:
                if 300 <= upstream.status_code < 400:
                    raise HTTPException(status_code=502, detail="Unexpected Ollama redirect")
                body = bytearray()
                for chunk in upstream.iter_content(chunk_size=65536):
                    if len(body) + len(chunk) > 4 * 1024 * 1024:
                        raise HTTPException(status_code=502, detail="Ollama response too large")
                    body.extend(chunk)
                content_type = upstream.headers.get("content-type", "application/json").split(";", 1)[0].strip().lower()
                if content_type not in {"application/json", "application/x-ndjson"}:
                    content_type = "application/octet-stream"
                return Response(content=bytes(body), status_code=upstream.status_code, media_type=content_type,
                                headers={"X-Content-Type-Options": "nosniff"})
    except requests.RequestException as exc:
        raise HTTPException(status_code=503, detail="Cannot reach configured Ollama service") from exc


def _wav_audio_stats_bytes(audio: bytes) -> Dict[str, Any]:
    stats: Dict[str, Any] = {
        "valid_wav": False,
        "duration_sec": 0.0,
        "sample_rate": 0,
        "channels": 0,
        "sample_width": 0,
        "samples": 0,
        "peak": 0,
        "rms": 0,
        "mean_abs": 0,
    }
    try:
        with wave.open(io.BytesIO(audio), "rb") as wav_file:
            channels = wav_file.getnchannels()
            sample_width = wav_file.getsampwidth()
            sample_rate = wav_file.getframerate()
            frames = wav_file.getnframes()
            raw = wav_file.readframes(frames)

        stats.update(
            {
                "valid_wav": True,
                "duration_sec": round(frames / sample_rate, 3) if sample_rate else 0.0,
                "sample_rate": sample_rate,
                "channels": channels,
                "sample_width": sample_width,
                "samples": frames * channels,
            }
        )
        if sample_width != 2 or not raw:
            return stats

        values = np.frombuffer(raw, dtype="<i2").astype(np.float32)
        if values.size == 0:
            return stats
        absolute = np.abs(values)
        stats["peak"] = int(np.max(absolute))
        stats["mean_abs"] = int(np.mean(absolute))
        stats["rms"] = int(math.sqrt(float(np.mean(values * values))))
        stats["min"] = int(np.min(values))
        stats["max"] = int(np.max(values))
    except Exception as exc:
        stats["error"] = str(exc)
    return stats


def _resample_linear(samples: np.ndarray, source_rate: int, target_rate: int) -> np.ndarray:
    if source_rate == target_rate or samples.size == 0:
        return samples.astype(np.float32, copy=False)
    target_length = max(1, int(round(samples.size * target_rate / source_rate)))
    source_positions = np.linspace(0.0, 1.0, num=samples.size, endpoint=False)
    target_positions = np.linspace(0.0, 1.0, num=target_length, endpoint=False)
    return np.interp(target_positions, source_positions, samples).astype(np.float32)


def _decode_pcm_wav(audio: bytes, target_rate: int = 16000) -> Tuple[np.ndarray, Dict[str, Any]]:
    """Decode the panel's PCM WAV without PyAV.

    The CrowPanel sends 16-bit PCM WAV, so the standard library plus NumPy is
    both faster and more reliable than routing this known format through FFmpeg.
    """

    try:
        with wave.open(io.BytesIO(audio), "rb") as wav_file:
            channels = wav_file.getnchannels()
            sample_width = wav_file.getsampwidth()
            sample_rate = wav_file.getframerate()
            compression = wav_file.getcomptype()
            frame_count = wav_file.getnframes()
            if not 8000 <= sample_rate <= 48000 or not 1 <= channels <= 2 or frame_count > sample_rate * 15:
                raise HTTPException(status_code=400, detail="Unsupported WAV format or duration")
            raw = wav_file.readframes(frame_count)
    except (wave.Error, EOFError) as exc:
        raise HTTPException(status_code=400, detail=f"Invalid WAV input: {exc}") from exc

    if compression != "NONE":
        raise HTTPException(status_code=400, detail="Only uncompressed PCM WAV is supported")
    if sample_width != 2:
        raise HTTPException(status_code=400, detail="Only 16-bit PCM WAV is supported")
    if len(raw) != frame_count * channels * sample_width:
        raise HTTPException(status_code=400, detail="Truncated WAV data")

    samples_i16 = np.frombuffer(raw, dtype="<i2")
    if samples_i16.size == 0:
        raise HTTPException(status_code=400, detail="WAV contains no audio samples")

    if channels > 1:
        usable = samples_i16.size - (samples_i16.size % channels)
        samples_i16 = samples_i16[:usable].reshape(-1, channels).mean(axis=1).astype(np.int16)

    samples = samples_i16.astype(np.float32) / 32768.0
    samples = _resample_linear(samples, sample_rate, target_rate)
    return samples, {
        "input_sample_rate": sample_rate,
        "output_sample_rate": target_rate,
        "input_channels": channels,
        "input_frames": frame_count,
    }


def _preprocess_for_whisper(
    samples: np.ndarray,
    sample_rate: int = 16000,
    *,
    trim_silence: Optional[bool] = None,
) -> Tuple[np.ndarray, Dict[str, Any]]:
    processed = samples.astype(np.float32, copy=True)
    diagnostics: Dict[str, Any] = {
        "original_samples": int(processed.size),
        "trimmed": False,
        "gain": 1.0,
    }
    if processed.size == 0:
        return processed, diagnostics

    # Remove microphone DC offset before level analysis.
    processed -= float(np.mean(processed))
    raw_peak = float(np.max(np.abs(processed)))
    raw_rms = float(np.sqrt(np.mean(processed * processed)))
    diagnostics["raw_peak_float"] = round(raw_peak, 6)
    diagnostics["raw_rms_float"] = round(raw_rms, 6)

    should_trim = WHISPER_TRIM_SILENCE if trim_silence is None else trim_silence
    diagnostics["trim_requested"] = bool(should_trim)
    if should_trim and processed.size >= sample_rate // 2:
        frame_size = max(160, sample_rate // 50)  # 20 ms at 16 kHz
        frame_count = processed.size // frame_size
        if frame_count > 0:
            framed = processed[: frame_count * frame_size].reshape(frame_count, frame_size)
            frame_rms = np.sqrt(np.mean(framed * framed, axis=1))
            leading = frame_rms[: min(frame_count, 15)]
            noise_floor = float(np.median(leading)) if leading.size else 0.0
            max_frame_rms = float(np.max(frame_rms)) if frame_rms.size else 0.0
            threshold = max(0.0045, noise_floor * 2.6, max_frame_rms * 0.065)
            active = np.flatnonzero(frame_rms > threshold)
            diagnostics["noise_floor"] = round(noise_floor, 6)
            diagnostics["speech_threshold"] = round(threshold, 6)
            if active.size:
                pad_frames = max(1, int(0.28 * sample_rate / frame_size))
                first_frame = max(0, int(active[0]) - pad_frames)
                last_frame = min(frame_count - 1, int(active[-1]) + pad_frames)
                start = first_frame * frame_size
                end = min(processed.size, (last_frame + 1) * frame_size)
                if end - start >= sample_rate // 3:
                    processed = processed[start:end]
                    diagnostics["trimmed"] = True
                    diagnostics["trim_start_sec"] = round(start / sample_rate, 3)
                    diagnostics["trim_end_sec"] = round(end / sample_rate, 3)

    if WHISPER_NORMALIZE_AUDIO and processed.size:
        peak = float(np.max(np.abs(processed)))
        if peak > 0.002:
            gain = min(8.0, 0.88 / peak)
            processed = np.clip(processed * gain, -1.0, 1.0)
            diagnostics["gain"] = round(gain, 3)

    # Short zero padding improves recognition of clipped first/last phonemes.
    padding = np.zeros(int(sample_rate * 0.18), dtype=np.float32)
    processed = np.concatenate((padding, processed, padding))
    diagnostics["output_samples"] = int(processed.size)
    diagnostics["output_duration_sec"] = round(processed.size / sample_rate, 3)
    return processed, diagnostics


def _normalize_language(value: Optional[str]) -> Optional[str]:
    if value is None:
        return None
    normalized = value.strip().lower()
    if normalized in {"", "auto", "detect", "none", "null"}:
        return None
    return normalized


def _transcribe_once(
    model: Any,
    samples: np.ndarray,
    language: Optional[str],
    beam_size: int,
    *,
    relaxed: bool = False,
) -> Tuple[str, Any]:
    """Run one local Whisper pass.

    The relaxed mode is reserved for recordings that contain measurable audio
    but produced no text after the normal and untrimmed passes. It disables VAD
    and raises the no-speech threshold rather than failing a valid quiet phrase.
    """

    segments, info = model.transcribe(
        samples,
        beam_size=beam_size,
        patience=1.2 if relaxed else 1.15,
        vad_filter=False if relaxed else WHISPER_VAD_FILTER,
        language=_normalize_language(language),
        condition_on_previous_text=False,
        temperature=0.0,
        no_speech_threshold=0.98 if relaxed else WHISPER_NO_SPEECH_THRESHOLD,
        log_prob_threshold=-1.5 if relaxed else -1.2,
    )
    text = " ".join(segment.text.strip() for segment in segments if segment.text.strip()).strip()
    return text, info


def _numeric_audio_header(request: Request, name: str) -> Optional[int]:
    value = request.headers.get(name, "")
    return int(value) if 0 < len(value) <= 5 and value.isascii() and value.isdecimal() else None


@app.post("/api/stt")
async def speech_to_text(request: Request) -> JSONResponse:
    audio = await _limited_body(request, 1024 * 1024)
    if not audio:
        raise HTTPException(status_code=400, detail="Empty audio body")

    samples, decode_info = _decode_pcm_wav(audio)
    audio_stats = _wav_audio_stats_bytes(audio)

    if STT_SAVE_LAST_WAV:
        DEBUG_DIR.mkdir(parents=True, exist_ok=True)
        (DEBUG_DIR / "last_stt.wav").write_bytes(audio)
    processed, preprocessing = _preprocess_for_whisper(samples)
    requested_language = _normalize_language(
        (request.headers.get("x-stt-language") or "").strip() or WHISPER_LANGUAGE
    )
    model = _load_whisper_model()

    attempts = []
    info: Any = None
    text = ""
    try:
        text, info = _transcribe_once(model, processed, requested_language, WHISPER_BEAM_SIZE)
        attempts.append(
            {
                "language": requested_language or "auto",
                "beam_size": WHISPER_BEAM_SIZE,
                "text_length": len(text),
            }
        )

        if not text and WHISPER_RETRY_AUTO_LANGUAGE and requested_language is not None:
            retry_beam = max(5, WHISPER_BEAM_SIZE)
            text, info = _transcribe_once(model, processed, None, retry_beam)
            attempts.append(
                {"language": "auto", "beam_size": retry_beam, "text_length": len(text)}
            )

        # Silence trimming is deliberately conservative, but a noisy desk can
        # still confuse its threshold. If the trimmed pass is empty, retry the
        # original recording so valid speech is never lost only because of the
        # preprocessor.
        if not text and preprocessing.get("trimmed"):
            untrimmed, untrimmed_preprocessing = _preprocess_for_whisper(
                samples, trim_silence=False
            )
            retry_beam = max(5, WHISPER_BEAM_SIZE)
            text, info = _transcribe_once(
                model, untrimmed, requested_language, retry_beam
            )
            attempts.append(
                {
                    "language": requested_language or "auto",
                    "beam_size": retry_beam,
                    "variant": "untrimmed",
                    "text_length": len(text),
                }
            )
            if not text and WHISPER_RETRY_AUTO_LANGUAGE and requested_language is not None:
                text, info = _transcribe_once(model, untrimmed, None, retry_beam)
                attempts.append(
                    {
                        "language": "auto",
                        "beam_size": retry_beam,
                        "variant": "untrimmed",
                        "text_length": len(text),
                    }
                )
            preprocessing["untrimmed_fallback"] = untrimmed_preprocessing

        # A final, deliberately guarded pass helps with quiet English phrases
        # that Whisper labels as no-speech despite a measurable microphone
        # signal. The RMS/peak gate avoids turning actual silence into a model
        # hallucination.
        signal_rms = float(preprocessing.get("raw_rms_float", 0.0) or 0.0)
        signal_peak = float(preprocessing.get("raw_peak_float", 0.0) or 0.0)
        if not text and signal_rms >= 0.0025 and signal_peak >= 0.02:
            relaxed_samples = processed
            if preprocessing.get("trimmed"):
                relaxed_samples, _ = _preprocess_for_whisper(
                    samples, trim_silence=False
                )
            retry_beam = max(5, WHISPER_BEAM_SIZE)
            text, info = _transcribe_once(
                model,
                relaxed_samples,
                requested_language,
                retry_beam,
                relaxed=True,
            )
            attempts.append(
                {
                    "language": requested_language or "auto",
                    "beam_size": retry_beam,
                    "variant": "relaxed-no-speech",
                    "text_length": len(text),
                }
            )
            if not text and requested_language is not None:
                text, info = _transcribe_once(
                    model,
                    relaxed_samples,
                    None,
                    retry_beam,
                    relaxed=True,
                )
                attempts.append(
                    {
                        "language": "auto",
                        "beam_size": retry_beam,
                        "variant": "relaxed-no-speech",
                        "text_length": len(text),
                    }
                )
    except HTTPException:
        raise
    except Exception as exc:
        traceback.print_exc()
        raise HTTPException(
            status_code=500,
            detail=(
                "Local STT failed after WAV preprocessing. "
                f"{type(exc).__name__}: {exc}"
            ),
        ) from exc

    print(
        "STT audio stats:",
        audio_stats,
        "preprocessing=", preprocessing,
        "panel_peak=", _numeric_audio_header(request, "x-audio-peak"),
        "panel_mean_abs=", _numeric_audio_header(request, "x-audio-mean-abs"),
        "attempts=", attempts,
        "text_length=", len(text),
        flush=True,
    )

    return JSONResponse(
        {
            "text": text,
            "language": getattr(info, "language", None),
            "language_probability": getattr(info, "language_probability", None),
            "audio": audio_stats,
            "decode": decode_info,
            "preprocessing": preprocessing,
            "attempts": attempts,
            "vad_filter": WHISPER_VAD_FILTER,
            "saved_wav": str(DEBUG_DIR / "last_stt.wav") if STT_SAVE_LAST_WAV else None,
        }
    )


@app.post("/api/tts")
async def text_to_speech(request: Request) -> FileResponse:
    try:
        payload = json.loads(await _limited_body(request, 16 * 1024))
    except (json.JSONDecodeError, UnicodeDecodeError) as exc:
        raise HTTPException(status_code=400, detail="Expected JSON body") from exc

    if not isinstance(payload, dict) or not isinstance(payload.get("text"), str):
        raise HTTPException(status_code=400, detail="Expected JSON object with text string")
    text = payload["text"].strip()
    if not text:
        raise HTTPException(status_code=400, detail="Text is empty")
    if len(text) > 1200:
        text = text[:1200]

    voice = _load_piper_voice()
    output_file = tempfile.NamedTemporaryFile(suffix=".wav", delete=False)
    output_path = output_file.name
    output_file.close()

    try:
        with wave.open(output_path, "wb") as wav_file:
            voice.synthesize_wav(text, wav_file)
    except Exception as exc:
        Path(output_path).unlink(missing_ok=True)
        traceback.print_exc()
        raise HTTPException(
            status_code=500,
            detail=f"Piper synthesis failed: {type(exc).__name__}: {exc}",
        ) from exc

    return FileResponse(
        output_path,
        media_type="audio/wav",
        filename="local_desk_ai_tts.wav",
        background=BackgroundTask(lambda path: Path(path).unlink(missing_ok=True), output_path),
    )
