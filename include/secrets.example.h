#pragma once

// Copy this file to include/secrets.h and adjust the values.
// include/secrets.h is ignored by git so private Wi-Fi credentials are not committed.

// These credentials are first-boot defaults only. They can be edited later
// on the touchscreen under Settings > Wi-Fi and are stored in ESP32 NVS.
#define WIFI_SSID "YOUR_WIFI_NAME"
#define WIFI_PASSWORD "YOUR_WIFI_PASSWORD"

// Default values used on first boot. They can be changed later from the touch UI.
#define DEFAULT_AI_HOST "192.168.1.100"
#define DEFAULT_OLLAMA_PORT 11434
#define DEFAULT_VOICE_PORT 8080
#define DEFAULT_OLLAMA_MODEL "smollm2:latest"
