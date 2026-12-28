#pragma once

// Copy this file to include/secrets.h and adjust only the values you need.
// include/secrets.h is ignored by git so private Wi-Fi and API credentials
// are not committed.

// First-boot defaults. They can later be edited on the touchscreen and are
// stored in ESP32 NVS.
#define WIFI_SSID "YOUR_WIFI_NAME"
#define WIFI_PASSWORD "YOUR_WIFI_PASSWORD"

// LocalAI runs on another machine on the same trusted LAN.
// Enter only a private IP address or LAN hostname, without http:// or a path.
#define DEFAULT_AI_HOST ""
#define DEFAULT_LOCALAI_PORT 8080
#define DEFAULT_LOCALAI_API_KEY ""

// These IDs must match models installed in LocalAI.
#define DEFAULT_CHAT_MODEL "gemma-4-e2b-it-qat-q4_0"
#define DEFAULT_STT_MODEL "whisper-1"
#define DEFAULT_TTS_MODEL "pocket-tts"
#define DEFAULT_TTS_VOICE "alba"
#define DEFAULT_RESPONSE_LANGUAGE "English"
