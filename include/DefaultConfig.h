#pragma once

#if __has_include("secrets.h")
  #include "secrets.h"
#endif

#ifndef WIFI_SSID
  #define WIFI_SSID ""
#endif

#ifndef WIFI_PASSWORD
  #define WIFI_PASSWORD ""
#endif

#ifndef DEFAULT_AI_HOST
  #define DEFAULT_AI_HOST ""
#endif

#ifndef DEFAULT_LOCALAI_PORT
  #define DEFAULT_LOCALAI_PORT 8080
#endif

#ifndef DEFAULT_LOCALAI_API_KEY
  #define DEFAULT_LOCALAI_API_KEY ""
#endif

#ifndef DEFAULT_CHAT_MODEL
  #define DEFAULT_CHAT_MODEL "gemma-4-e2b-it-qat-q4_0"
#endif

#ifndef DEFAULT_STT_MODEL
  #define DEFAULT_STT_MODEL "whisper-1"
#endif

#ifndef DEFAULT_TTS_MODEL
  #define DEFAULT_TTS_MODEL "pocket-tts"
#endif

#ifndef DEFAULT_TTS_VOICE
  #define DEFAULT_TTS_VOICE "alba"
#endif

#ifndef DEFAULT_RESPONSE_LANGUAGE
  #define DEFAULT_RESPONSE_LANGUAGE "English"
#endif
