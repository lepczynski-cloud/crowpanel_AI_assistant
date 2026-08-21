#pragma once

#if __has_include("secrets.h")
  #include "secrets.h"
#endif

#ifndef WIFI_SSID
  #define WIFI_SSID "YOUR_WIFI_NAME"
#endif

#ifndef WIFI_PASSWORD
  #define WIFI_PASSWORD "YOUR_WIFI_PASSWORD"
#endif

#ifndef DEFAULT_AI_HOST
  #define DEFAULT_AI_HOST "192.168.1.100"
#endif

#ifndef DEFAULT_OLLAMA_PORT
  #define DEFAULT_OLLAMA_PORT 11434
#endif

#ifndef DEFAULT_VOICE_PORT
  #define DEFAULT_VOICE_PORT 8080
#endif

#ifndef DEFAULT_OLLAMA_MODEL
  #define DEFAULT_OLLAMA_MODEL "smollm2:latest"
#endif

#ifndef DEFAULT_RESPONSE_LANGUAGE
  #define DEFAULT_RESPONSE_LANGUAGE "English"
#endif
