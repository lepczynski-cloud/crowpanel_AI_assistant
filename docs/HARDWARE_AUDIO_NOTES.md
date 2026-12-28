# CrowPanel S3 audio notes

This document applies only to the supported 800 x 480 ESP32-S3 CrowPanel target. It does not describe the ESP32-P4 product.

## Tested default profile

The main environment is:

```text
crowpanel_v12_local_ai
```

It uses the known-working V1.2-compatible display startup path and standard I2S microphone profile. On the tested panel, rear switches are set to:

```text
S1=0 / S0=0  MIC & SPK
```

## Alternative microphone profile

When the panel records nearly silent audio despite correct switch settings, test:

```text
crowpanel_v12_local_ai_mic_pdm
```

An alternate GT911 touch-address environment is also available. Change one hardware assumption at a time.

## Voice capture sequence

1. The panel verifies that the configured STT model is available.
2. The I2S microphone is installed and warmed up.
3. The start tone is played.
4. The tone is allowed to settle and the microphone DMA buffer is cleared.
5. Six seconds of 16 kHz, 16-bit mono PCM are recorded.
6. The WAV is sent directly to LocalAI `/v1/audio/transcriptions`.

Warming the microphone before the tone reduces startup transients without discarding the first word spoken after the cue.

## Audio path

```text
Panel microphone
  -> 16 kHz, 16-bit mono PCM WAV
  -> LocalAI /v1/audio/transcriptions
  -> recognized text
  -> LocalAI /v1/chat/completions
  -> text answer
  -> optional LocalAI /v1/audio/speech
  -> 16-bit PCM WAV
  -> panel I2S speaker
```

The panel validates the WAV header and accepts 16-bit PCM mono or stereo output. STT and TTS are independent. A TTS or speaker problem does not discard a text answer.

## Diagnosing STT

1. Confirm `/v1/models` lists the configured STT model.
2. Test typed chat to isolate the LocalAI chat path.
3. Run Voice and read the audio peak/mean information shown in an error.
4. Confirm the switch position and microphone environment.
5. Watch LocalAI logs while the transcription request arrives.
6. Test the same WAV/STT model independently when possible.

The firmware does not save microphone recordings to the repository or LocalAI host by default. Use LocalAI logs and an independent API test when deeper diagnosis is required.

## Diagnosing TTS

1. Leave spoken reply disabled until chat and STT work.
2. Confirm `/v1/models` lists the configured TTS model.
3. Test `/v1/audio/speech` with `curl` and save a WAV file.
4. Confirm the response is a 16-bit PCM WAV.
5. Enable spoken reply on the panel.

Some TTS backends return formats other than PCM WAV unless `response_format` is honored. Select a LocalAI model/backend compatible with the panel audio parser.
