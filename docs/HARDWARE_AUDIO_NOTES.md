# Hardware audio notes

The default firmware profile matches the switch position confirmed on the tested panel.

## Recommended default

```text
S1 = 0
S0 = 0
Mode = MIC & SPK
PlatformIO env = crowpanel_v12_local_ai
```

This route enables the standard three-wire I2S microphone and speaker output used by the main build.

## Voice capture sequence

1. The panel verifies that the local STT endpoint is ready.
2. The I2S microphone is installed and warmed up for approximately 260 ms.
3. The start tone is played.
4. The tone is allowed to settle and the microphone DMA buffer is cleared.
5. Six seconds of 16 kHz, 16-bit mono PCM are recorded.
6. The WAV is sent to the local faster-whisper server.

Warming the microphone before the tone reduces startup transients without discarding the first word spoken after the cue.

## Alternate PDM profile

Some other board revisions route the microphone as a two-wire/PDM device. The project keeps an alternate target:

```bash
pio run -e crowpanel_v12_local_ai_mic_pdm -t upload
```

Do not use it on the tested unit when the normal build works at `S1=0 / S0=0`.

## Diagnosing missed speech

1. Keep `S1=0 / S0=0`.
2. Use `crowpanel_v12_local_ai`.
3. Start `START_VOICE_SERVER.cmd` and wait for application startup to complete.
4. Disable Spoken reply while checking STT.
5. Speak after the start tone for a complete sentence.
6. Listen to `server/debug/last_stt.wav`.
7. Review `peak`, `rms`, preprocessing decisions, and recognition attempts in the Voice console.

The server now retries language detection and untrimmed audio when the first transcription is empty.

## Speaker output

Spoken reply requires:

- the `MIC & SPK` switch route,
- TTS enabled on the panel,
- Piper ready in `/health`,
- a connected speaker on hardware variants where the speaker is external.

STT and TTS are independent. A Piper or speaker failure does not discard the text answer.
