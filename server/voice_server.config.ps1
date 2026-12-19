# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (c) 2025-2026 lepczynski-cloud

# Local Desk AI voice server configuration.
# START_VOICE_SERVER.cmd reads this file automatically.

$VoiceServer = @{
    Host                       = "0.0.0.0"
    Port                       = 8080
    OllamaBaseUrl              = "http://127.0.0.1:11434"

    # English is the project default for both recognition and AI replies.
    WhisperRepository          = "Systran/faster-whisper-small"
    WhisperModelDirectory      = "models/faster-whisper-small"
    WhisperDevice              = "cpu"
    WhisperComputeType         = "int8"
    WhisperLanguage            = "en"
    WhisperBeamSize            = 5
    WhisperVadFilter           = "false"
    WhisperNoSpeechThreshold  = "0.82"
    WhisperNormalizeAudio      = "true"
    WhisperTrimSilence         = "true"
    WhisperRetryAutoLanguage   = "true"

    SaveLastWav                = "false"
    DebugDirectory             = "debug"
    PreloadModels              = "true"
    PiperStartupSelfTest       = "true"

    # Local English Piper voice. The launcher downloads it once on first use.
    PiperVoice                 = "en_US-lessac-medium"
    PiperModelDirectory        = "models/piper"
    TtsSampleRateHint          = "22050"
}
