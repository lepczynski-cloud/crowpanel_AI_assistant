#include <Arduino.h>
#include <WiFi.h>
#include <HTTPClient.h>
#include <Preferences.h>
#include <ArduinoJson.h>
#include <Wire.h>
#include <driver/i2s.h>
#include <driver/gpio.h>
#include <esp_heap_caps.h>
#include <esp_idf_version.h>
#include <esp_system.h>
#include <cstring>
#include <cmath>

#include "DefaultConfig.h"
#include "BoardConfig.h"
#include "CrowPanelDisplay.h"
#include "generated_version.h"

static CrowPanelDisplay panel;
// Draw directly into the panel's retained RGB framebuffer. v0.5.0 rendered
// every page into a second 800x480 PSRAM surface and copied the complete frame
// after every touch. That extra PSRAM burst competed with RGB scanout and was
// visible as a shake or full-screen flash.
static CrowPanelDisplay& gfx = panel;
static Preferences preferences;

static constexpr const char* APP_NAME = "Local Desk AI";
static constexpr const char* APP_VERSION = LOCAL_DESK_AI_RELEASE_VERSION;
static constexpr const char* PROJECT_OWNER = "lepczynski-cloud";
static constexpr const char* PROJECT_URL = "github.com/lepczynski-cloud/crowpanel_AI_assistant";

static constexpr uint16_t COLOR_BG = 0x0006;
static constexpr uint16_t COLOR_PANEL = 0x018D;
static constexpr uint16_t COLOR_PANEL_2 = 0x0A30;
static constexpr uint16_t COLOR_CARD = 0x09F0;
static constexpr uint16_t COLOR_CARD_SOFT = 0x1232;
static constexpr uint16_t COLOR_BORDER = 0x2D7D;
static constexpr uint16_t COLOR_TEXT = 0xFFFF;
static constexpr uint16_t COLOR_MUTED = 0xA61B;
static constexpr uint16_t COLOR_ACCENT = 0x5EFF;
static constexpr uint16_t COLOR_ACCENT_DARK = 0x04B5;
static constexpr uint16_t COLOR_AI = 0x9FDF;
static constexpr uint16_t COLOR_SUCCESS = 0x57B4;
static constexpr uint16_t COLOR_WARNING = 0xFD80;
static constexpr uint16_t COLOR_ERROR = 0xFA49;
static constexpr uint16_t COLOR_SHADOW = 0x0001;
static constexpr uint16_t COLOR_HUD_DEEP = 0x0005;
static constexpr uint16_t COLOR_HUD_BLUE = 0x04FF;
static constexpr uint16_t COLOR_HUD_GRID = 0x21D4;
static constexpr uint16_t COLOR_HUD_GRID_SOFT = 0x10EC;
static constexpr uint16_t COLOR_GLASS_HIGHLIGHT = 0x1AF6;

static constexpr i2s_port_t MIC_I2S_PORT = I2S_NUM_0;
static constexpr i2s_port_t SPEAKER_I2S_PORT = I2S_NUM_1;
static constexpr size_t WAV_HEADER_BYTES = 44;
static constexpr uint32_t AI_TIMEOUT_MS = 60000;
static constexpr uint16_t CHAT_MAX_TOKENS = 768;
static constexpr uint16_t CHAT_RETRY_MAX_TOKENS = 1536;
static constexpr size_t MAX_CHAT_RESPONSE_BYTES = 64U * 1024U;
static constexpr uint16_t TOUCH_DEBOUNCE_MS = 180;
static constexpr uint32_t HEALTH_LOCALAI_TIMEOUT_MS = 6500;
static constexpr size_t MAX_MODELS_RESPONSE_BYTES = 64U * 1024U;
static constexpr size_t MAX_TTS_WAV_BYTES = 2U * 1024U * 1024U;
static constexpr uint16_t MIC_WARMUP_MS = 260;
static constexpr uint16_t MIC_POST_TONE_SETTLE_MS = 120;

struct AppSettings {
  String wifiSsid;
  String wifiPassword;
  String aiHost;
  uint16_t localAiPort;
  String apiKey;
  String chatModel;
  String sttModel;
  String ttsModel;
  String ttsVoice;
  String responseLanguage;
  bool ttsEnabled;
};

struct AudioBuffer {
  uint8_t* data = nullptr;
  size_t size = 0;

  void release() {
    if (data != nullptr) {
      free(data);
      data = nullptr;
      size = 0;
    }
  }
};

struct AudioStats {
  uint32_t samples = 0;
  int16_t minSample = 0;
  int16_t maxSample = 0;
  uint16_t peak = 0;
  uint32_t meanAbs = 0;
};

static AudioStats lastAudioStats;

struct WavInfo {
  uint16_t channels = 1;
  uint32_t sampleRate = AUDIO_SAMPLE_RATE;
  uint16_t bitsPerSample = AUDIO_BITS_PER_SAMPLE;
  uint32_t dataBytes = 0;
};

enum class Screen : uint8_t {
  Home,
  Keyboard,
  Settings,
  QuickPrompts,
  About
};

static const char* screenName(Screen screen) {
  switch (screen) {
    case Screen::Home: return "Home";
    case Screen::Keyboard: return "Keyboard";
    case Screen::Settings: return "Settings";
    case Screen::QuickPrompts: return "Quick";
    case Screen::About: return "About";
    default: return "Unknown";
  }
}

enum class KeyboardTarget : uint8_t {
  Prompt,
  WifiSsid,
  WifiPassword,
  Host,
  LocalAiPort,
  ApiKey,
  ChatModel,
  SttModel,
  TtsModel,
  TtsVoice
};

enum class SettingsSection : uint8_t {
  Wifi,
  Server,
  Models,
  Voice
};

enum class ServiceState : uint8_t {
  Unknown,
  Checking,
  Ok,
  Optional,
  Warning,
  Failed
};

struct RuntimeHealth {
  bool wifiChecked = false;
  bool wifiOk = false;
  bool localAiChecked = false;
  bool localAiHttpOk = false;  // A response was received from the shared API.
  bool modelsListed = false;   // The latest model-list response was valid.
  bool chatModelReady = false; // Configured ID was listed or generated an answer.
  bool chatRequestFailed = false; // Last generation failed; not an offline signal.
  bool voiceChecked = false;
  bool voiceHttpOk = false;  // Configured STT model is listed by LocalAI.
  bool voiceTtsChecked = false;
  bool voiceTtsOk = false;  // Configured TTS model is listed by LocalAI.
  String wifiDetail = "not checked";
  String localAiDetail = "not checked";
  String voiceDetail = "optional";
};

static AppSettings settings;
static Screen currentScreen = Screen::Home;
static KeyboardTarget keyboardTarget = KeyboardTarget::Prompt;
static SettingsSection settingsSection = SettingsSection::Wifi;
static String keyboardTitle;
static String keyboardValue;
// Byte offsets always point to a complete UTF-8 character boundary.
static size_t keyboardCaret = 0;
static size_t keyboardViewStart = 0;
static size_t keyboardViewEnd = 0;
static bool keyboardShift = false;
static bool keyboardSymbols = false;
static bool keyboardShowPassword = false;
static String lastQuestion;
static String lastAnswer;
static String serviceStatus = "Starting local-only assistant";
static ServiceState bootDisplayState = ServiceState::Ok;
static ServiceState bootWifiState = ServiceState::Unknown;
static ServiceState bootLocalAiState = ServiceState::Unknown;
static ServiceState bootVoiceState = ServiceState::Optional;
static String bootWifiDetail = "not connected";
static String bootLocalAiDetail = "not tested";
static String bootVoiceDetail = "optional";
static RuntimeHealth runtimeHealth;
static bool needsRedraw = true;
static bool touchWasDown = false;
static uint32_t lastTouchMs = 0;

static void presentFrame() {
  // Direct framebuffer rendering is committed by endWrite(). This intentionally
  // performs no second full-screen copy.
}

static bool isEnglishLanguage() {
  return settings.responseLanguage.equalsIgnoreCase("English");
}

static bool isPolishLanguage() {
  return settings.responseLanguage.equalsIgnoreCase("Polish");
}

static String sttLanguageCode() {
  if (isEnglishLanguage()) return "en";
  if (isPolishLanguage()) return "pl";
  return "auto";
}

static String responseSystemPrompt() {
  if (isPolishLanguage()) {
    return "Always answer in clear, natural Polish. Be concise enough for an 800x480 desk display unless the user explicitly asks for detail. Do not switch languages unless asked.";
  }
  if (settings.responseLanguage.equalsIgnoreCase("Auto")) {
    return "Reply in the same language as the user's request. Keep the answer clear and concise enough for an 800x480 desk display unless the user explicitly asks for detail.";
  }
  return "Always answer in clear, natural English. English is the default language. Be concise enough for an 800x480 desk display unless the user explicitly asks for detail. Do not switch languages unless asked.";
}

static String maskedPassword(const String& password) {
  if (password.length() == 0) return "Not set";
  String masked;
  const size_t visibleLength = password.length() > 18 ? 18 : password.length();
  masked.reserve(visibleLength + 3);
  for (size_t i = 0; i < visibleLength; ++i) masked += '*';
  if (password.length() > visibleLength) masked += "...";
  return masked;
}

static bool utf8Continuation(char c) {
  return (static_cast<uint8_t>(c) & 0xC0) == 0x80;
}

static size_t keyboardNext(size_t pos) {
  if (pos >= keyboardValue.length()) return keyboardValue.length();
  ++pos;
  while (pos < keyboardValue.length() && utf8Continuation(keyboardValue[pos])) ++pos;
  return pos;
}

static size_t keyboardPrevious(size_t pos) {
  if (pos == 0) return 0;
  --pos;
  while (pos > 0 && utf8Continuation(keyboardValue[pos])) --pos;
  return pos;
}

// Render only the selected range. A masked secret uses one star per
// character, not per UTF-8 byte; caret positions remain in the original text.
static String keyboardDisplayRange(size_t start, size_t end) {
  const bool secretTarget = keyboardTarget == KeyboardTarget::WifiPassword ||
                            keyboardTarget == KeyboardTarget::ApiKey;
  if (!secretTarget || keyboardShowPassword) {
    return keyboardValue.substring(start, end);
  }
  String masked;
  masked.reserve(end - start);
  for (size_t pos = start; pos < end; pos = keyboardNext(pos)) masked += '*';
  return masked;
}

static size_t keyboardMaxBytes() {
  switch (keyboardTarget) {
    case KeyboardTarget::WifiSsid: return 32;
    case KeyboardTarget::WifiPassword: return 64;
    case KeyboardTarget::Host: return 253;
    case KeyboardTarget::LocalAiPort: return 5;
    case KeyboardTarget::ApiKey: return 256;
    case KeyboardTarget::ChatModel:
    case KeyboardTarget::SttModel:
    case KeyboardTarget::TtsModel:
    case KeyboardTarget::TtsVoice: return 256;
    case KeyboardTarget::Prompt: return 2048;
  }
  return 2048;
}

static void keyboardInsert(char c) {
  if (keyboardValue.length() >= keyboardMaxBytes()) return;
  String updated;
  if (!updated.reserve(keyboardValue.length() + 1)) return;
  updated = keyboardValue.substring(0, keyboardCaret);
  updated += c;
  updated += keyboardValue.substring(keyboardCaret);
  if (updated.length() != keyboardValue.length() + 1) return;
  keyboardValue = updated;
  ++keyboardCaret;
}

static void keyboardEraseBeforeCaret() {
  if (keyboardCaret == 0) return;
  const size_t previous = keyboardPrevious(keyboardCaret);
  keyboardValue.remove(previous, keyboardCaret - previous);
  keyboardCaret = previous;
  if (keyboardViewStart > keyboardCaret) keyboardViewStart = keyboardCaret;
}

static void keyboardClear() {
  keyboardValue = "";
  keyboardCaret = keyboardViewStart = keyboardViewEnd = 0;
}

static String trimToWidth(const String& input, size_t maxLen) {
  if (input.length() <= maxLen) {
    return input;
  }
  return input.substring(0, maxLen - 3) + "...";
}

static uint16_t serviceColor(ServiceState state) {
  switch (state) {
    case ServiceState::Ok:
      return COLOR_SUCCESS;
    case ServiceState::Checking:
      return COLOR_ACCENT;
    case ServiceState::Optional:
    case ServiceState::Warning:
      return COLOR_WARNING;
    case ServiceState::Failed:
      return COLOR_ERROR;
    case ServiceState::Unknown:
    default:
      return COLOR_MUTED;
  }
}

static String serviceLabel(ServiceState state) {
  switch (state) {
    case ServiceState::Ok:
      return "Online";
    case ServiceState::Checking:
      return "Checking";
    case ServiceState::Optional:
      return "Optional";
    case ServiceState::Warning:
      return "Check";
    case ServiceState::Failed:
      return "Offline";
    case ServiceState::Unknown:
    default:
      return "Waiting";
  }
}


static uint16_t blend565(uint16_t a, uint16_t b, uint8_t amount) {
  const uint8_t ar = (a >> 11) & 0x1F;
  const uint8_t ag = (a >> 5) & 0x3F;
  const uint8_t ab = a & 0x1F;
  const uint8_t br = (b >> 11) & 0x1F;
  const uint8_t bg = (b >> 5) & 0x3F;
  const uint8_t bb = b & 0x1F;
  const uint8_t rr = ar + ((static_cast<int16_t>(br) - ar) * amount) / 255;
  const uint8_t rg = ag + ((static_cast<int16_t>(bg) - ag) * amount) / 255;
  const uint8_t rb = ab + ((static_cast<int16_t>(bb) - ab) * amount) / 255;
  return static_cast<uint16_t>((rr << 11) | (rg << 5) | rb);
}

enum class UiFont : uint8_t {
  Micro,
  Small,
  Body,
  Medium,
  Title,
  Hero
};

static void useUiFont(UiFont font) {
  // v0.3.0 was stable because it used LovyanGFX bitmap fonts and opaque writes.
  // Keep the modern proportions, but avoid the much heavier DejaVu/Roboto
  // raster path while the RGB controller scans the same PSRAM framebuffer.
  gfx.setTextSize(1);
  switch (font) {
    case UiFont::Micro:
      gfx.setFont(&fonts::Font0);
      break;
    case UiFont::Small:
    case UiFont::Body:
    case UiFont::Medium:
      gfx.setFont(&fonts::Font2);
      break;
    case UiFont::Title:
    case UiFont::Hero:
      gfx.setFont(&fonts::Font4);
      break;
  }
}

static UiFont fontFromLegacySize(uint8_t textSize, bool bold = false) {
  if (textSize >= 3) {
    return bold ? UiFont::Title : UiFont::Hero;
  }
  if (textSize == 2) {
    return bold ? UiFont::Medium : UiFont::Body;
  }
  return bold ? UiFont::Small : UiFont::Micro;
}

static void drawVerticalGradient(int16_t x, int16_t y, int16_t w, int16_t h,
                                 uint16_t top, uint16_t bottom) {
  if (w <= 0 || h <= 0) return;
  // A single opaque band replaces the multi-pass gradient used by the visual
  // redesign. It keeps the same color family without repeatedly writing the
  // active RGB framebuffer.
  gfx.fillRect(x, y, w, h, blend565(top, bottom, 112));
}

static int16_t safeRadius(int16_t w, int16_t h, int16_t requested) {
  const int16_t limit = (w < h ? w : h) / 2;
  if (requested < 1) return 1;
  return requested > limit ? limit : requested;
}

// Fast renderer: use the same rounded geometry and color palette as v0.5.1,
// but rely on LovyanGFX's native integer primitives. The previous smooth/wide
// primitives are visually attractive but expensive enough to span several RGB
// scanout frames on this 800x480 panel, which is perceived as shaking/flicker.
static void fillSmoothRounded(int16_t x, int16_t y, int16_t w, int16_t h,
                              int16_t radius, uint16_t color, uint16_t baseColor) {
  (void)baseColor;
  if (w <= 0 || h <= 0) return;
  gfx.fillRoundRect(x, y, w, h, safeRadius(w, h, radius), color);
}

static void fillSmoothDot(int16_t x, int16_t y, int16_t radius,
                          uint16_t color, uint16_t baseColor) {
  (void)baseColor;
  if (radius <= 0) return;
  gfx.fillCircle(x, y, radius, color);
}

static void drawFastLine(int16_t x0, int16_t y0, int16_t x1, int16_t y1,
                         float width, uint16_t color) {
  gfx.drawLine(x0, y0, x1, y1, color);
  // A second adjacent line is enough to retain the weight of larger icons
  // without invoking the costly anti-aliased wide-line rasterizer.
  if (width >= 1.6f) {
    if (abs(x1 - x0) >= abs(y1 - y0)) {
      gfx.drawLine(x0, y0 + 1, x1, y1 + 1, color);
    } else {
      gfx.drawLine(x0 + 1, y0, x1 + 1, y1, color);
    }
  }
}

static void drawFastSmoothLine(int16_t x0, int16_t y0, int16_t x1, int16_t y1,
                               uint16_t color) {
  gfx.drawLine(x0, y0, x1, y1, color);
}

static void drawFastWedgeLine(int16_t x0, int16_t y0, int16_t x1, int16_t y1,
                              float width0, float width1, uint16_t color) {
  drawFastLine(x0, y0, x1, y1, width0 > width1 ? width0 : width1, color);
}

static void drawHorizontalGlow(int16_t y, int16_t height, uint16_t color,
                               uint8_t strength) {
  if (height <= 0) return;
  const int16_t center = y + height / 2;
  const uint16_t outer = blend565(COLOR_BG, color, strength / 3);
  const uint16_t middle = blend565(COLOR_BG, color, strength / 2);
  const uint16_t inner = blend565(COLOR_BG, color, strength);
  gfx.fillRect(0, center - 10, SCREEN_WIDTH, 20, outer);
  gfx.fillRect(0, center - 5, SCREEN_WIDTH, 10, middle);
  gfx.fillRect(0, center - 1, SCREEN_WIDTH, 2, inner);
}

static void drawSoftRibbon(int16_t startY, int16_t endY, int16_t halfWidth,
                           uint16_t color, uint8_t strength) {
  (void)halfWidth;
  // Keep only a subtle diagonal accent. The former wide anti-aliased ribbon
  // was one of the most expensive elements on every full-page transition.
  gfx.drawLine(0, startY, SCREEN_WIDTH - 1, endY,
               blend565(COLOR_BG, color, strength));
}

static void drawAmbientBackground() {
  // This deliberately mirrors the stable v0.3.0 cost profile: one framebuffer
  // clear and only two small accent bands. No scanlines, glow layers, textures,
  // or full-screen gradients are generated during interaction.
  gfx.fillScreen(COLOR_BG);
  gfx.fillRect(0, SCREEN_HEIGHT - 12, SCREEN_WIDTH, 12,
               blend565(COLOR_BG, COLOR_ACCENT_DARK, 12));
  gfx.drawLine(18, SCREEN_HEIGHT - 13, SCREEN_WIDTH - 19, SCREEN_HEIGHT - 13,
               blend565(COLOR_BG, COLOR_HUD_GRID, 44));
}

static void drawGlassPanel(int16_t x, int16_t y, int16_t w, int16_t h,
                           uint16_t fill, uint16_t accent, uint8_t radius = 18,
                           uint16_t baseColor = COLOR_BG) {
  (void)baseColor;
  const int16_t r = safeRadius(w, h, radius);
  const uint16_t edge = blend565(COLOR_BORDER, accent, 48);

  // One opaque fill and one outline. The previous shadow/highlight layers
  // multiplied PSRAM writes for every large panel and caused visible scanout
  // disturbance on this RGB display.
  gfx.fillRoundRect(x, y, w, h, r, fill);
  gfx.drawRoundRect(x, y, w, h, r, edge);
}

static void drawBackground() {
  drawAmbientBackground();
}

enum class UiIcon : uint8_t {
  None,
  Keyboard,
  Microphone,
  Spark,
  Settings,
  Speaker,
  Health,
  Info,
  Back,
  Edit,
  DeleteKey,
  Confirm
};

static void drawUiIcon(UiIcon icon, int16_t cx, int16_t cy, uint16_t color,
                       uint16_t background, int16_t size = 18) {
  if (icon == UiIcon::None) return;
  const float stroke = size >= 20 ? 1.65f : 1.25f;
  gfx.setBaseColor(background);

  switch (icon) {
    case UiIcon::Keyboard: {
      const int16_t w = size + 4;
      const int16_t h = size - 4;
      fillSmoothRounded(cx - w / 2, cy - h / 2, w, h, 4, color, background);
      fillSmoothRounded(cx - w / 2 + 2, cy - h / 2 + 2, w - 4, h - 4, 3,
                        background, color);
      for (int row = 0; row < 2; ++row) {
        for (int col = 0; col < 4; ++col) {
          fillSmoothDot(cx - 7 + col * 5, cy - 3 + row * 5, 1, color, background);
        }
      }
      drawFastLine(cx - 6, cy + 5, cx + 6, cy + 5, 0.8f, color);
      break;
    }
    case UiIcon::Microphone: {
      const int16_t bodyW = size / 2;
      const int16_t bodyH = size;
      fillSmoothRounded(cx - bodyW / 2, cy - bodyH / 2 - 2, bodyW, bodyH,
                        bodyW / 2, color, background);
      fillSmoothRounded(cx - bodyW / 2 + 2, cy - bodyH / 2, bodyW - 4, bodyH - 5,
                        (bodyW - 4) / 2, background, color);
      drawFastLine(cx - size / 2, cy + 1, cx - size / 3, cy + size / 2 - 1,
                       stroke, color);
      drawFastLine(cx + size / 2, cy + 1, cx + size / 3, cy + size / 2 - 1,
                       stroke, color);
      drawFastLine(cx - size / 3, cy + size / 2 - 1, cx + size / 3,
                       cy + size / 2 - 1, stroke, color);
      drawFastLine(cx, cy + size / 2 - 1, cx, cy + size / 2 + 4, stroke, color);
      drawFastLine(cx - 5, cy + size / 2 + 4, cx + 5, cy + size / 2 + 4,
                       stroke, color);
      break;
    }
    case UiIcon::Spark: {
      drawFastLine(cx, cy - size / 2, cx, cy + size / 2, stroke, color);
      drawFastLine(cx - size / 2, cy, cx + size / 2, cy, stroke, color);
      drawFastLine(cx - size / 3, cy - size / 3, cx + size / 3, cy + size / 3,
                       stroke * 0.75f, color);
      drawFastLine(cx + size / 3, cy - size / 3, cx - size / 3, cy + size / 3,
                       stroke * 0.75f, color);
      break;
    }
    case UiIcon::Settings: {
      fillSmoothDot(cx, cy, size / 2, color, background);
      fillSmoothDot(cx, cy, size / 2 - 3, background, color);
      fillSmoothDot(cx, cy, 2, color, background);
      drawFastLine(cx, cy - size / 2 - 2, cx, cy - size / 2 + 2, stroke, color);
      drawFastLine(cx, cy + size / 2 - 2, cx, cy + size / 2 + 2, stroke, color);
      drawFastLine(cx - size / 2 - 2, cy, cx - size / 2 + 2, cy, stroke, color);
      drawFastLine(cx + size / 2 - 2, cy, cx + size / 2 + 2, cy, stroke, color);
      break;
    }
    case UiIcon::Speaker: {
      fillSmoothRounded(cx - size / 2, cy - 4, 6, 8, 2, color, background);
      drawFastWedgeLine(cx - size / 2 + 4, cy, cx + 1, cy, 3.7f, 7.0f, color);
      drawFastLine(cx + 5, cy - 5, cx + 8, cy - 2, stroke, color);
      drawFastLine(cx + 8, cy - 2, cx + 8, cy + 2, stroke, color);
      drawFastLine(cx + 8, cy + 2, cx + 5, cy + 5, stroke, color);
      break;
    }
    case UiIcon::Health: {
      drawFastLine(cx - size / 2, cy, cx - 3, cy, stroke, color);
      drawFastLine(cx - 3, cy, cx, cy - size / 3, stroke, color);
      drawFastLine(cx, cy - size / 3, cx + 3, cy + size / 3, stroke, color);
      drawFastLine(cx + 3, cy + size / 3, cx + size / 2, cy - 2, stroke, color);
      break;
    }
    case UiIcon::Info: {
      fillSmoothDot(cx, cy - size / 3, 2, color, background);
      drawFastLine(cx, cy - 1, cx, cy + size / 2, stroke, color);
      break;
    }
    case UiIcon::Back: {
      drawFastLine(cx + size / 2, cy, cx - size / 2, cy, stroke, color);
      drawFastLine(cx - size / 2, cy, cx - 1, cy - size / 2, stroke, color);
      drawFastLine(cx - size / 2, cy, cx - 1, cy + size / 2, stroke, color);
      break;
    }
    case UiIcon::Edit: {
      drawFastLine(cx - size / 2, cy + size / 2, cx + size / 3, cy - size / 3,
                       stroke * 1.2f, color);
      drawFastLine(cx + size / 3, cy - size / 3, cx + size / 2, cy - size / 2,
                       stroke * 1.2f, color);
      drawFastLine(cx - size / 2, cy + size / 2, cx - size / 4, cy + size / 2,
                       stroke, color);
      break;
    }
    case UiIcon::DeleteKey: {
      drawFastLine(cx - size / 2, cy, cx + size / 2, cy, stroke, color);
      drawFastLine(cx - size / 2, cy, cx - size / 4, cy - size / 3, stroke, color);
      drawFastLine(cx - size / 2, cy, cx - size / 4, cy + size / 3, stroke, color);
      drawFastLine(cx + 1, cy - 3, cx + 7, cy + 3, stroke, color);
      drawFastLine(cx + 7, cy - 3, cx + 1, cy + 3, stroke, color);
      break;
    }
    case UiIcon::Confirm: {
      drawFastLine(cx - size / 2, cy, cx - 2, cy + size / 3, stroke, color);
      drawFastLine(cx - 2, cy + size / 3, cx + size / 2, cy - size / 3,
                       stroke, color);
      break;
    }
    case UiIcon::None:
    default:
      break;
  }
}

static void drawButton(int16_t x, int16_t y, int16_t w, int16_t h, const String& label,
                       uint16_t fill = COLOR_CARD, uint16_t border = COLOR_BORDER,
                       uint16_t text = COLOR_TEXT, uint8_t textSize = 2,
                       UiIcon icon = UiIcon::None, uint16_t baseColor = COLOR_BG) {
  (void)baseColor;
  const int16_t radius = safeRadius(w, h, h / 2);
  const uint16_t edge = blend565(border, COLOR_ACCENT, 28);
  const uint16_t surface = blend565(fill, COLOR_BG, 5);

  // Stable capsule from the v0.3.x renderer: a single fill and outline. The
  // silhouette remains rounded, but no offset shadow or highlight pass is made.
  gfx.fillRoundRect(x, y, w, h, radius, surface);
  gfx.drawRoundRect(x, y, w, h, radius, edge);

  useUiFont(textSize >= 2 ? UiFont::Medium : UiFont::Small);
  const int16_t textW = gfx.textWidth(label);
  const int16_t iconSize = textSize >= 2 ? 18 : 14;
  const int16_t iconGap = icon == UiIcon::None ? 0 : 8;
  const int16_t totalW = textW + (icon == UiIcon::None ? 0 : iconSize + iconGap);
  const int16_t startX = x + (w - totalW) / 2;
  const int16_t centerY = y + h / 2;

  if (icon != UiIcon::None) {
    drawUiIcon(icon, startX + iconSize / 2, centerY - 1, border, surface, iconSize);
  }

  gfx.setTextColor(text, surface);
  const int16_t tx = startX + (icon == UiIcon::None ? 0 : iconSize + iconGap);
  const int16_t ty = y + (h - gfx.fontHeight()) / 2;
  gfx.setCursor(tx, ty);
  gfx.print(label);
}

static bool inRect(uint16_t x, uint16_t y, int16_t rx, int16_t ry, int16_t rw, int16_t rh) {
  return x >= rx && x < rx + rw && y >= ry && y < ry + rh;
}

static int drawWrappedText(const String& rawText, int16_t x, int16_t y, int16_t maxWidth,
                           uint8_t maxLines, uint16_t color, uint8_t textSize = 2,
                           uint16_t background = COLOR_CARD) {
  String text = rawText;
  text.replace("\r", " ");
  text.replace("\n", " ");
  text.replace("\t", " ");

  useUiFont(fontFromLegacySize(textSize, false));
  gfx.setTextColor(color, background);
  const int lineHeight = gfx.fontHeight() + (textSize >= 2 ? 5 : 3);
  String line;
  String word;
  uint8_t lines = 0;

  for (size_t i = 0; i <= text.length(); ++i) {
    const char c = (i < text.length()) ? text[i] : ' ';
    if (c == ' ' || i == text.length()) {
      if (word.length() == 0) continue;
      const String candidate = line.length() == 0 ? word : line + " " + word;
      if (gfx.textWidth(candidate) > maxWidth && line.length() > 0) {
        gfx.setCursor(x, y + lines * lineHeight);
        gfx.print(line);
        ++lines;
        if (lines >= maxLines) return lines * lineHeight;
        line = word;
      } else {
        line = candidate;
      }
      word = "";
    } else {
      word += c;
    }
  }

  if (line.length() > 0 && lines < maxLines) {
    gfx.setCursor(x, y + lines * lineHeight);
    gfx.print(line);
    ++lines;
  }
  return lines * lineHeight;
}

static String microphoneModeText() {
  return AUDIO_MIC_USES_PDM ? "PDM microphone" : "MIC & SPK";
}

static void drawSoftHeader(const String& title, const String& subtitle) {
  // One solid header, as in the stable pre-redesign renderer.
  gfx.fillRect(0, 0, SCREEN_WIDTH, 64, COLOR_PANEL);
  gfx.fillRect(0, 62, SCREEN_WIDTH, 2, COLOR_ACCENT_DARK);
  gfx.fillRect(20, 13, 4, 34, COLOR_ACCENT);

  useUiFont(UiFont::Hero);
  gfx.setTextColor(COLOR_TEXT, COLOR_PANEL);
  gfx.setCursor(38, 5);
  gfx.print(title);

  useUiFont(UiFont::Micro);
  gfx.setTextColor(COLOR_MUTED, COLOR_PANEL);
  gfx.setCursor(40, 45);
  gfx.print(subtitle);

  const uint16_t versionFill = COLOR_PANEL_2;
  const uint16_t versionEdge = blend565(COLOR_BORDER, COLOR_ACCENT, 52);
  gfx.fillRoundRect(701, 15, 76, 30, 15, versionFill);
  gfx.drawRoundRect(701, 15, 76, 30, 15, versionEdge);
  useUiFont(UiFont::Small);
  gfx.setTextColor(COLOR_ACCENT, versionFill);
  String version = String("v") + APP_VERSION;
  // The user-facing version is the release, never the source revision.
  // Also keep future, longer release names inside the capsule.
  if (gfx.textWidth(version) > 64) useUiFont(UiFont::Micro);
  while (version.length() > 3 && gfx.textWidth(version) > 64) {
    version.remove(version.length() - 1);
  }
  gfx.setCursor(739 - gfx.textWidth(version) / 2,
                15 + (30 - gfx.fontHeight()) / 2);
  gfx.print(version);
}

static void drawStatusPill(int16_t x, int16_t y, int16_t w, const String& label,
                           ServiceState state, const String& detail = "") {
  const uint16_t color = serviceColor(state);
  const uint16_t fill = blend565(COLOR_CARD_SOFT, color, 8);
  drawGlassPanel(x, y, w, 46, fill, color, 23, COLOR_BG);
  fillSmoothDot(x + 18, y + 15, 4, color, fill);

  useUiFont(UiFont::Small);
  gfx.setTextColor(COLOR_TEXT, fill);
  gfx.setCursor(x + 31, y + 5);
  gfx.print(label);

  useUiFont(UiFont::Micro);
  gfx.setTextColor(color, fill);
  const String stateText = serviceLabel(state);
  gfx.setCursor(x + w - 14 - gfx.textWidth(stateText), y + 7);
  gfx.print(stateText);

  if (detail.length() > 0) {
    gfx.setTextColor(COLOR_MUTED, fill);
    gfx.setCursor(x + 31, y + 25);
    gfx.print(trimToWidth(detail, 25));
  }
}

static void drawStatusCard(int16_t x, int16_t y, int16_t w, int16_t h,
                           const String& title, const String& detail, ServiceState state) {
  const uint16_t color = serviceColor(state);
  const uint16_t fill = blend565(COLOR_CARD, color, 7);
  drawGlassPanel(x, y, w, h, fill, color, 24, COLOR_BG);
  fillSmoothDot(x + 18, y + 22, 4, color, fill);

  useUiFont(UiFont::Small);
  gfx.setTextColor(COLOR_TEXT, fill);
  gfx.setCursor(x + 31, y + 13);
  gfx.print(title);

  useUiFont(UiFont::Micro);
  gfx.setTextColor(color, fill);
  gfx.setCursor(x + 16, y + 42);
  gfx.print(serviceLabel(state));
  gfx.setTextColor(COLOR_MUTED, fill);
  gfx.setCursor(x + 16, y + 61);
  gfx.print(trimToWidth(detail, 20));
}

static bool startupDashboardDrawn = false;
static uint16_t startupAnimationFrame = 0;
static uint8_t startupProgressValue = 0;
static bool startupReadyValue = false;
static int16_t startupPreviousDotX = -1;
static bool startupStatusCacheValid[4] = {false, false, false, false};
static ServiceState startupStatusCacheState[4] = {
    ServiceState::Unknown, ServiceState::Unknown,
    ServiceState::Unknown, ServiceState::Unknown};
static String startupStatusCacheDetail[4];
static String startupPhaseCache;
static String startupNoteCache;
static bool startupReadyCache = false;
static uint8_t startupProgressCache = 255;

static String publicWifiDetail() {
  if (bootWifiState == ServiceState::Ok) return "Local network connected";
  if (bootWifiState == ServiceState::Checking) return "Connecting securely";
  if (bootWifiState == ServiceState::Failed) return "Network unavailable";
  return "Waiting for network";
}

static String publicLocalAiDetail() {
  if (bootLocalAiState == ServiceState::Ok) return "Chat available";
  if (bootLocalAiState == ServiceState::Checking) return "Checking LocalAI";
  if (bootLocalAiState == ServiceState::Warning) {
    if (runtimeHealth.chatRequestFailed) return "API online, chat error";
    if (!runtimeHealth.modelsListed) return "API online, check models";
    return "Chat model not listed";
  }
  if (bootLocalAiState == ServiceState::Failed) return "No API response";
  return "Waiting for LocalAI";
}

static String publicVoiceDetail() {
  if (bootVoiceState == ServiceState::Ok) return "Speech model ready";
  if (bootVoiceState == ServiceState::Checking) return "Checking speech model";
  return "Optional: configure STT";
}

static void drawStartupStatusCards(bool force) {
  const int16_t xs[4] = {36, 222, 408, 594};
  const int16_t widths[4] = {176, 176, 176, 170};
  const char* titles[4] = {"Display", "Wi-Fi", "LocalAI", "Voice"};
  const ServiceState states[4] = {
      bootDisplayState, bootWifiState, bootLocalAiState, bootVoiceState};
  const String details[4] = {
      "Hardware baseline", publicWifiDetail(), publicLocalAiDetail(), publicVoiceDetail()};

  for (uint8_t i = 0; i < 4; ++i) {
    if (!force && startupStatusCacheValid[i] &&
        startupStatusCacheState[i] == states[i] &&
        startupStatusCacheDetail[i] == details[i]) {
      continue;
    }
    drawStatusCard(xs[i], 346, widths[i], 86, titles[i], details[i], states[i]);
    startupStatusCacheValid[i] = true;
    startupStatusCacheState[i] = states[i];
    startupStatusCacheDetail[i] = details[i];
  }
}

static void resetStartupRenderCache() {
  startupDashboardDrawn = false;
  startupPreviousDotX = -1;
  startupPhaseCache = "";
  startupNoteCache = "";
  startupReadyCache = false;
  startupProgressCache = 255;
  for (bool& valid : startupStatusCacheValid) valid = false;
}

static void drawStartupShell() {
  drawBackground();
  drawSoftHeader(APP_NAME, "Private local intelligence | by lepczynski-cloud");

  drawGlassPanel(52, 86, 696, 240, COLOR_CARD, COLOR_ACCENT, 30, COLOR_BG);

  useUiFont(UiFont::Hero);
  gfx.setTextColor(COLOR_TEXT, COLOR_CARD);
  gfx.setCursor(90, 106);
  gfx.print("Local Desk AI");

  useUiFont(UiFont::Micro);
  gfx.setTextColor(COLOR_ACCENT, COLOR_CARD);
  gfx.setCursor(92, 141);
  gfx.print("Private  /  Local network  /  No cloud API");

  gfx.setBaseColor(COLOR_CARD);
  drawFastSmoothLine(92, 159, 708, 159, blend565(COLOR_CARD, COLOR_ACCENT, 58));

  // Reserved animation lane: only this small region is refreshed during boot.
  fillSmoothRounded(144, 238, 512, 34, 17, blend565(COLOR_CARD, COLOR_HUD_BLUE, 6),
                    COLOR_CARD);
  gfx.fillRoundRect(174, 253, 452, 4, 2,
                    blend565(COLOR_CARD, COLOR_HUD_BLUE, 36));
  fillSmoothRounded(128, 286, 544, 12, 6, blend565(COLOR_CARD_SOFT, COLOR_BG, 40),
                    COLOR_CARD);

  drawStartupStatusCards(true);

  useUiFont(UiFont::Micro);
  gfx.setTextColor(COLOR_MUTED, COLOR_BG);
  gfx.setCursor(28, 454);
  gfx.print("Local-only assistant  |  Service addresses are hidden outside Settings");
}

static void drawStartupPulseFrame() {
  if (!startupDashboardDrawn) return;

  const int16_t x = 128;
  const int16_t y = 286;
  const int16_t w = 544;
  const int16_t h = 12;
  const uint16_t active = startupReadyValue ? COLOR_SUCCESS : COLOR_ACCENT;
  const uint16_t track = blend565(COLOR_CARD_SOFT, COLOR_BG, 40);
  const uint16_t edge = blend565(COLOR_BORDER, active, 38);

  gfx.fillRoundRect(x, y, w, h, h / 2, track);
  gfx.drawRoundRect(x, y, w, h, h / 2, edge);
  const int16_t progressW = static_cast<int16_t>(
      (static_cast<uint32_t>(w - 4) * startupProgressValue) / 100);
  if (progressW > 0) {
    gfx.fillRoundRect(x + 2, y + 2, progressW, h - 4, (h - 4) / 2, active);
  }
}

static void presentStartupFxFrame() {
  if (!startupDashboardDrawn) return;

  // Animate only two tiny circles on a pre-drawn track. This keeps boot alive
  // visually without copying or clearing a 512x34 sprite on every tick.
  constexpr int16_t trackX = 174;
  constexpr int16_t trackY = 255;
  constexpr int16_t trackW = 452;
  constexpr int16_t radius = 3;
  const uint16_t lane = blend565(COLOR_CARD, COLOR_HUD_BLUE, 6);
  const uint16_t track = blend565(COLOR_CARD, COLOR_HUD_BLUE, 36);
  const uint16_t active = startupReadyValue ? COLOR_SUCCESS : COLOR_ACCENT;
  const int16_t travel = trackW - radius * 2;
  const int16_t currentX = trackX + radius +
      static_cast<int16_t>((startupAnimationFrame % 48) * travel / 47);

  gfx.startWrite();
  if (startupPreviousDotX >= 0) {
    gfx.fillCircle(startupPreviousDotX, trackY, radius + 1, lane);
    gfx.fillRect(startupPreviousDotX - radius - 1, trackY - 1,
                 (radius + 1) * 2 + 1, 3, track);
  }
  gfx.fillCircle(currentX, trackY, radius + 1, active);
  gfx.endWrite();

  startupPreviousDotX = currentX;
  ++startupAnimationFrame;
}

static void animateStartupFor(uint32_t durationMs) {
  const uint32_t startedAt = millis();
  while (millis() - startedAt < durationMs) {
    presentStartupFxFrame();
    delay(120);
  }
}

static void drawStartupDashboard(const String& phase, const String& note,
                                 uint8_t progress, bool ready) {
  const uint8_t nextProgress = progress > 100 ? 100 : progress;

  gfx.startWrite();
  if (!startupDashboardDrawn) {
    drawStartupShell();
    startupDashboardDrawn = true;
  }

  if (startupPhaseCache != phase || startupNoteCache != note ||
      startupReadyCache != ready) {
    gfx.fillRect(126, 168, 558, 80, COLOR_CARD);
    useUiFont(UiFont::Title);
    gfx.setTextColor(ready ? COLOR_SUCCESS : COLOR_TEXT, COLOR_CARD);
    gfx.setCursor(132, 169);
    gfx.print(phase);
    drawWrappedText(trimToWidth(note, 104), 134, 211, 536, 2,
                    COLOR_MUTED, 1, COLOR_CARD);
    startupPhaseCache = phase;
    startupNoteCache = note;
    startupReadyCache = ready;
  }

  const bool progressNeedsDraw = startupProgressCache != nextProgress ||
                                 startupReadyValue != ready;
  startupProgressValue = nextProgress;
  startupReadyValue = ready;
  if (progressNeedsDraw) {
    drawStartupPulseFrame();
    startupProgressCache = nextProgress;
  }

  drawStartupStatusCards(false);
  gfx.endWrite();
  presentFrame();
}

static String localAddressText() {
  if (WiFi.status() != WL_CONNECTED) {
    return "Wi-Fi disconnected";
  }
  return WiFi.localIP().toString() + " / RSSI " + String(WiFi.RSSI()) + " dBm";
}

static String localAiBaseUrl() {
  return "http://" + settings.aiHost + ":" + String(settings.localAiPort);
}

static String localAiUrl(const char* path) {
  return localAiBaseUrl() + String(path);
}

static String normalizeHostInput(String host) {
  host.trim();
  host.replace(" ", "");
  if (host.startsWith("http://")) {
    host = host.substring(7);
  } else if (host.startsWith("https://")) {
    host = host.substring(8);
  }

  const int slash = host.indexOf('/');
  if (slash >= 0) {
    host = host.substring(0, slash);
  }

  // The UI stores the host and port separately. Strip a pasted :port value.
  const int colon = host.indexOf(':');
  if (colon > 0) {
    host = host.substring(0, colon);
  }

  host.trim();
  return host;
}

static String httpStatusText(int code) {
  if (code > 0) {
    return "HTTP " + String(code);
  }

  switch (code) {
    case HTTPC_ERROR_CONNECTION_REFUSED:
      return "-1 connection refused";
    case HTTPC_ERROR_SEND_HEADER_FAILED:
      return "-2 send header failed";
    case HTTPC_ERROR_SEND_PAYLOAD_FAILED:
      return "-3 send payload failed";
    case HTTPC_ERROR_NOT_CONNECTED:
      return "-4 not connected";
    case HTTPC_ERROR_CONNECTION_LOST:
      return "-5 connection lost";
    case HTTPC_ERROR_NO_STREAM:
      return "-6 no stream";
    case HTTPC_ERROR_NO_HTTP_SERVER:
      return "-7 no HTTP server";
    case HTTPC_ERROR_TOO_LESS_RAM:
      return "-8 too little RAM";
    case HTTPC_ERROR_ENCODING:
      return "-9 unsupported encoding";
    case HTTPC_ERROR_STREAM_WRITE:
      return "-10 stream write failed";
    case HTTPC_ERROR_READ_TIMEOUT:
      return "-11 read timeout";
    default:
      return String(code);
  }
}

static bool rawTcpConnect(const String& host, uint16_t port, uint32_t timeoutMs, String& detail) {
  if (host.length() == 0) {
    detail = "server not configured";
    return false;
  }
  if (WiFi.status() != WL_CONNECTED) {
    detail = "Wi-Fi disconnected";
    return false;
  }

  WiFiClient client;
  IPAddress ip;
  const uint32_t startedAt = millis();
  bool ok = false;
  if (ip.fromString(host)) {
    ok = client.connect(ip, port, static_cast<int32_t>(timeoutMs));
  } else {
    ok = client.connect(host.c_str(), port, static_cast<int32_t>(timeoutMs));
  }
  const uint32_t elapsed = millis() - startedAt;
  if (ok) {
    detail = "OK " + String(elapsed) + "ms";
    client.stop();
    return true;
  }

  detail = "failed " + String(elapsed) + "ms";
  client.stop();
  return false;
}

static int localAiGetCode(const String& url, uint32_t timeoutMs,
                          String& payload, String& error) {
  if (WiFi.status() != WL_CONNECTED) {
    error = "Wi-Fi disconnected";
    return HTTPC_ERROR_NOT_CONNECTED;
  }

  WiFiClient client;
  HTTPClient http;
  http.setConnectTimeout(timeoutMs);
  if (!http.begin(client, url)) {
    error = "begin failed";
    return HTTPC_ERROR_NO_HTTP_SERVER;
  }
  http.setTimeout(timeoutMs);
  http.setReuse(false);
  http.setFollowRedirects(HTTPC_DISABLE_FOLLOW_REDIRECTS);
  http.addHeader("Accept", "application/json");
  http.addHeader("Connection", "close");
  if (settings.apiKey.length() > 0) {
    http.addHeader("Authorization", "Bearer " + settings.apiKey);
  }

  const int code = http.GET();
  if (code > 0) {
    payload = http.getString();
    if (payload.length() > MAX_MODELS_RESPONSE_BYTES) {
      error = "response exceeded 64 KiB";
      payload = "";
      http.end();
      return HTTPC_ERROR_TOO_LESS_RAM;
    }
  } else {
    error = httpStatusText(code);
  }
  http.end();
  return code;
}

static void loadSettings() {
  preferences.begin("assistant", true);
  const bool hadWifiSsid = preferences.isKey("wifi_ssid");
  const bool hadWifiPassword = preferences.isKey("wifi_pw");
  const bool hadLanguage = preferences.isKey("language");
  const bool hadChatModel = preferences.isKey("chat_model");

  settings.wifiSsid = preferences.getString("wifi_ssid", WIFI_SSID);
  settings.wifiPassword = preferences.getString("wifi_pw", WIFI_PASSWORD);
  settings.aiHost = normalizeHostInput(preferences.getString("host", DEFAULT_AI_HOST));
  settings.localAiPort = preferences.getUShort("localai", DEFAULT_LOCALAI_PORT);
  settings.apiKey = preferences.getString("api_key", DEFAULT_LOCALAI_API_KEY);

  // v0.5.x stored an Ollama-specific model identifier under "model".
  // Do not migrate it automatically because LocalAI model IDs can differ.
  settings.chatModel = preferences.getString("chat_model", DEFAULT_CHAT_MODEL);
  settings.sttModel = preferences.getString("stt_model", DEFAULT_STT_MODEL);
  settings.ttsModel = preferences.getString("tts_model", DEFAULT_TTS_MODEL);
  settings.ttsVoice = preferences.getString("tts_voice", DEFAULT_TTS_VOICE);
  settings.responseLanguage = preferences.getString("language", DEFAULT_RESPONSE_LANGUAGE);
  settings.ttsEnabled = preferences.getBool("tts", false);
  preferences.end();

  if (settings.responseLanguage != "English" &&
      settings.responseLanguage != "Polish" &&
      settings.responseLanguage != "Auto") {
    settings.responseLanguage = DEFAULT_RESPONSE_LANGUAGE;
  }

  const bool hasCompileTimeWifi = settings.wifiSsid.length() > 0 &&
                                  settings.wifiSsid != "YOUR_WIFI_NAME";
  const bool hasCompileTimePassword = settings.wifiPassword != "YOUR_WIFI_PASSWORD";
  const bool shouldStoreWifiSsid = !hadWifiSsid && hasCompileTimeWifi;
  const bool shouldStoreWifiPassword = !hadWifiPassword && hasCompileTimeWifi &&
                                       hasCompileTimePassword;
  if (shouldStoreWifiSsid || shouldStoreWifiPassword || !hadLanguage ||
      !hadChatModel) {
    preferences.begin("assistant", false);
    if (shouldStoreWifiSsid) preferences.putString("wifi_ssid", settings.wifiSsid);
    if (shouldStoreWifiPassword) preferences.putString("wifi_pw", settings.wifiPassword);
    if (!hadLanguage) preferences.putString("language", settings.responseLanguage);
    if (!hadChatModel) preferences.putString("chat_model", settings.chatModel);
    preferences.end();
  }
}

static void saveSettings() {
  settings.aiHost = normalizeHostInput(settings.aiHost);
  preferences.begin("assistant", false);
  preferences.putString("wifi_ssid", settings.wifiSsid);
  preferences.putString("wifi_pw", settings.wifiPassword);
  preferences.putString("host", settings.aiHost);
  preferences.putUShort("localai", settings.localAiPort);
  preferences.putString("api_key", settings.apiKey);
  preferences.putString("chat_model", settings.chatModel);
  preferences.putString("stt_model", settings.sttModel);
  preferences.putString("tts_model", settings.ttsModel);
  preferences.putString("tts_voice", settings.ttsVoice);
  preferences.putString("language", settings.responseLanguage);
  preferences.putBool("tts", settings.ttsEnabled);
  preferences.end();
}

static ServiceState stateFromHealth(bool checked, bool ok, bool optional = false) {
  if (!checked) {
    return optional ? ServiceState::Optional : ServiceState::Unknown;
  }
  if (ok) {
    return ServiceState::Ok;
  }
  return optional ? ServiceState::Optional : ServiceState::Failed;
}

static bool coreReady() {
  return runtimeHealth.wifiOk && runtimeHealth.localAiHttpOk &&
         runtimeHealth.chatModelReady && !runtimeHealth.chatRequestFailed;
}

static ServiceState localAiServiceState() {
  if (!runtimeHealth.localAiChecked) return ServiceState::Unknown;
  if (!runtimeHealth.wifiOk || !runtimeHealth.localAiHttpOk) return ServiceState::Failed;
  if (!runtimeHealth.chatModelReady || runtimeHealth.chatRequestFailed) return ServiceState::Warning;
  return ServiceState::Ok;
}

static void updateBootFromHealth() {
  bootWifiState = stateFromHealth(runtimeHealth.wifiChecked, runtimeHealth.wifiOk);
  bootLocalAiState = localAiServiceState();
  bootVoiceState = stateFromHealth(runtimeHealth.voiceChecked,
                                   runtimeHealth.voiceHttpOk, true);
  bootWifiDetail = runtimeHealth.wifiDetail;
  bootLocalAiDetail = runtimeHealth.localAiDetail;
  bootVoiceDetail = runtimeHealth.voiceDetail;
}

static void updateServiceStatusFromHealth() {
  updateBootFromHealth();
  if (!runtimeHealth.wifiOk) {
    serviceStatus = "Wi-Fi is offline. Open Settings > Wi-Fi to review the saved network.";
  } else if (coreReady() && runtimeHealth.voiceHttpOk) {
    serviceStatus = "Ready. LocalAI chat and speech recognition models are available.";
  } else if (coreReady()) {
    serviceStatus = "Ready for Type and Quick. Configure an STT model for Voice.";
  } else if (!runtimeHealth.localAiChecked) {
    serviceStatus = "Wi-Fi is online. Run Health to check LocalAI.";
  } else if (!runtimeHealth.localAiHttpOk) {
    serviceStatus = "No API response. Check LocalAI, the network and server logs.";
  } else if (runtimeHealth.chatRequestFailed) {
    serviceStatus = "LocalAI API online. Last chat failed. Try Type or check the server logs.";
  } else if (!runtimeHealth.modelsListed) {
    serviceStatus = "LocalAI responded, but the model list is unavailable. Check the API key and server.";
  } else {
    serviceStatus = "LocalAI API online, but the configured chat model is not listed.";
  }
}


static void drawTopBar(const String& title) {
  drawSoftHeader(title, "Private local assistant");

  useUiFont(UiFont::Micro);
  if (gfx.textWidth(title) < 390) {
    gfx.setTextColor(COLOR_ACCENT, COLOR_PANEL);
    gfx.setCursor(526, 12);
    gfx.print("Local only");
    gfx.setTextColor(COLOR_MUTED, COLOR_PANEL);
    gfx.setCursor(526, 34);
    gfx.print(String("Audio  ") + microphoneModeText());
  }
}


static void drawVoiceModule(int16_t x, int16_t y, int16_t w, int16_t h,
                            ServiceState state, uint16_t baseColor) {
  const uint16_t accent = serviceColor(state);
  const uint16_t fill = blend565(COLOR_CARD_SOFT, accent, 7);
  drawGlassPanel(x, y, w, h, fill, accent, 28, baseColor);

  useUiFont(UiFont::Micro);
  gfx.setTextColor(accent, fill);
  const String title = state == ServiceState::Ok ? "Voice ready" : "Voice optional";
  gfx.setCursor(x + (w - gfx.textWidth(title)) / 2, y + 17);
  gfx.print(title);

  // The only circular motif is the functional microphone focus, contained in
  // its own card rather than repeated as decorative background bubbles.
  const int16_t cx = x + w / 2;
  const int16_t cy = y + 91;
  const uint16_t ringOuter = blend565(fill, accent, 52);
  const uint16_t ringInner = blend565(fill, accent, 88);
  fillSmoothDot(cx, cy, 42, ringOuter, fill);
  fillSmoothDot(cx, cy, 40, fill, ringOuter);
  fillSmoothDot(cx, cy, 34, ringInner, fill);
  fillSmoothDot(cx, cy, 32, fill, ringInner);
  drawUiIcon(UiIcon::Microphone, cx, cy - 3, accent, fill, 31);

  constexpr int16_t wave[] = {5, 10, 16, 10, 5};
  for (int i = 0; i < 5; ++i) {
    const int16_t wx = cx - 40 + i * 20;
    drawFastLine(wx, y + 147 - wave[i] / 2, wx, y + 147 + wave[i] / 2,
                     2.0f, blend565(fill, accent, 190));
  }

  useUiFont(UiFont::Micro);
  gfx.setTextColor(COLOR_MUTED, fill);
  const String hint = state == ServiceState::Ok ? "Tap Voice to speak" : "Select an STT model";
  gfx.setCursor(x + (w - gfx.textWidth(hint)) / 2, y + h - 25);
  gfx.print(hint);
}

static void drawHomeTtsButton() {
  drawButton(630, 410, 156, 54, settings.ttsEnabled ? "TTS on" : "TTS off",
             settings.ttsEnabled ? blend565(COLOR_PANEL_2, COLOR_ACCENT, 34) : COLOR_CARD_SOFT,
             settings.ttsEnabled ? COLOR_ACCENT : COLOR_BORDER,
             settings.ttsEnabled ? COLOR_ACCENT : COLOR_TEXT, 2, UiIcon::Speaker);
}

static void redrawHomeTtsButton() {
  if (currentScreen != Screen::Home) return;
  gfx.startWrite();
  drawHomeTtsButton();
  gfx.endWrite();
  presentFrame();
  needsRedraw = false;
}

static void drawHome() {
  gfx.startWrite();
  drawBackground();
  drawTopBar(APP_NAME);

  drawStatusPill(18, 74, 244, "Wi-Fi", bootWifiState, publicWifiDetail());
  drawStatusPill(278, 74, 244, "LocalAI", bootLocalAiState, publicLocalAiDetail());
  drawStatusPill(538, 74, 244, "Voice", bootVoiceState, publicVoiceDetail());

  const uint16_t mainAccent = coreReady() ? COLOR_SUCCESS : COLOR_WARNING;
  drawGlassPanel(18, 132, 764, 262, COLOR_CARD, mainAccent, 30, COLOR_BG);

  if (lastQuestion.length() == 0) {
    useUiFont(UiFont::Small);
    gfx.setTextColor(mainAccent, COLOR_CARD);
    gfx.setCursor(48, 154);
    gfx.print(coreReady() ? "System ready" : "Local service check");

    useUiFont(UiFont::Hero);
    gfx.setTextColor(COLOR_TEXT, COLOR_CARD);
    gfx.setCursor(48, 183);
    gfx.print(coreReady() ? "Good to see you." : "The interface is ready.");

    const String welcome = coreReady()
        ? "Your shared LocalAI backend is online. Ask by touch, choose a quick prompt, or use Voice when the configured STT model is available."
        : "The display is ready, but LocalAI or the configured chat model still needs attention. Open Settings and run Health.";
    drawWrappedText(welcome, 50, 230, 458, 4, COLOR_MUTED, 2, COLOR_CARD);

    drawVoiceModule(548, 154, 202, 216, bootVoiceState, COLOR_CARD);
  } else {
    useUiFont(UiFont::Small);
    gfx.setTextColor(COLOR_ACCENT, COLOR_CARD);
    gfx.setCursor(46, 154);
    gfx.print("You");
    drawWrappedText(lastQuestion, 46, 184, 700, 3, COLOR_TEXT, 2, COLOR_CARD);

    gfx.setBaseColor(COLOR_CARD);
    drawFastLine(46, 267, 746, 267, 0.85f,
                     blend565(COLOR_CARD, COLOR_ACCENT, 68));
    useUiFont(UiFont::Small);
    gfx.setTextColor(COLOR_AI, COLOR_CARD);
    gfx.setCursor(46, 282);
    gfx.print("Local assistant");
    if (lastAnswer.length() == 0) {
      drawWrappedText("Waiting for the local model...", 46, 313, 700, 3,
                      COLOR_MUTED, 2, COLOR_CARD);
    } else {
      drawWrappedText(lastAnswer, 46, 313, 700, 3, COLOR_AI, 2, COLOR_CARD);
    }
  }

  const int y = 410;
  drawButton(14, y, 140, 54, "Type", COLOR_CARD_SOFT, COLOR_ACCENT,
             COLOR_TEXT, 2, UiIcon::Keyboard);
  drawButton(168, y, 140, 54, "Voice", COLOR_CARD_SOFT,
             bootVoiceState == ServiceState::Ok ? COLOR_ACCENT : COLOR_WARNING,
             COLOR_TEXT, 2, UiIcon::Microphone);
  drawButton(322, y, 140, 54, "Quick", COLOR_CARD_SOFT, COLOR_BORDER,
             COLOR_TEXT, 2, UiIcon::Spark);
  drawButton(476, y, 140, 54, "Settings", COLOR_CARD_SOFT, COLOR_BORDER,
             COLOR_TEXT, 2, UiIcon::Settings);
  drawHomeTtsButton();

  gfx.endWrite();
  presentFrame();
}


static void showBlockingStatus(const String& title, const String& detail = "") {
  gfx.startWrite();
  drawBackground();
  drawTopBar(title);
  drawGlassPanel(70, 126, 660, 244, COLOR_CARD, COLOR_ACCENT, 32, COLOR_BG);

  useUiFont(UiFont::Title);
  gfx.setTextColor(COLOR_TEXT, COLOR_CARD);
  gfx.setCursor(106, 158);
  gfx.print(title);

  gfx.setBaseColor(COLOR_CARD);
  drawFastLine(106, 210, 694, 210, 0.85f,
                   blend565(COLOR_CARD, COLOR_ACCENT, 62));

  if (detail.length() > 0) {
    drawWrappedText(detail, 108, 234, 584, 4, COLOR_MUTED, 2, COLOR_CARD);
  }

  // Smooth activity waveform.  This reads as active processing without the
  // dense vertical barcode used by the previous renderer.
  constexpr int bars = 29;
  constexpr int spacing = 17;
  const int16_t startX = 160;
  const int16_t centerY = 334;
  for (int i = 0; i < bars; ++i) {
    const float envelope = std::sin((static_cast<float>(i) / (bars - 1)) * 3.1415926f);
    const int16_t half = static_cast<int16_t>(2.0f + envelope * (5 + (i % 4) * 2));
    const uint16_t color = blend565(COLOR_CARD, COLOR_ACCENT,
                                    static_cast<uint8_t>(55 + envelope * 150));
    drawFastLine(startX + i * spacing, centerY - half,
                     startX + i * spacing, centerY + half, 1.5f, color);
  }
  gfx.endWrite();
  presentFrame();
}




static constexpr int16_t SETTINGS_TAB_Y = 72;
static constexpr int16_t SETTINGS_TAB_H = 48;
static constexpr int16_t SETTINGS_TAB_X[] = {24, 214, 404, 594};
static constexpr int16_t SETTINGS_TAB_W = 182;
static constexpr int16_t SETTINGS_CONTENT_X = 24;
static constexpr int16_t SETTINGS_CONTENT_Y = 130;
static constexpr int16_t SETTINGS_CONTENT_W = 752;
static constexpr int16_t SETTINGS_CONTENT_H = 288;
static constexpr int16_t SETTINGS_ROW_Y[] = {154, 216, 278, 340};

static void drawSettingsRow(int16_t y, const String& label, const String& value,
                            const String& actionLabel = "Edit",
                            UiIcon actionIcon = UiIcon::Edit,
                            bool interactive = true) {
  useUiFont(UiFont::Small);
  gfx.setTextColor(COLOR_MUTED, COLOR_CARD);
  gfx.setCursor(42, y + 14);
  gfx.print(label);

  const int16_t valueX = 218;
  const int16_t valueW = interactive ? 394 : 550;
  drawGlassPanel(valueX, y, valueW, 48, COLOR_CARD_SOFT, COLOR_BORDER, 24, COLOR_CARD);
  useUiFont(UiFont::Body);
  gfx.setTextColor(COLOR_TEXT, COLOR_CARD_SOFT);
  gfx.setCursor(valueX + 20, y + 13);
  gfx.print(trimToWidth(value, interactive ? 32 : 45));

  if (interactive) {
    drawButton(628, y, 140, 48, actionLabel, COLOR_CARD_SOFT, COLOR_BORDER,
               COLOR_TEXT, 1, actionIcon, COLOR_CARD);
  }
}

static const char* settingsSectionLabel(SettingsSection section) {
  switch (section) {
    case SettingsSection::Wifi: return "Wi-Fi";
    case SettingsSection::Server: return "Server";
    case SettingsSection::Models: return "Models";
    case SettingsSection::Voice: return "Voice";
    default: return "Settings";
  }
}

static void drawSettingsTab(uint8_t index, SettingsSection section) {
  const bool active = settingsSection == section;
  const int16_t x = SETTINGS_TAB_X[index];
  const uint16_t fill = active
      ? blend565(COLOR_CARD_SOFT, COLOR_ACCENT, 34)
      : blend565(COLOR_CARD_SOFT, COLOR_BG, 10);
  const uint16_t edge = active ? COLOR_ACCENT : COLOR_BORDER;
  drawGlassPanel(x, SETTINGS_TAB_Y, SETTINGS_TAB_W, SETTINGS_TAB_H,
                 fill, edge, SETTINGS_TAB_H / 2, COLOR_BG);

  useUiFont(UiFont::Small);
  const String label = settingsSectionLabel(section);
  gfx.setTextColor(active ? COLOR_ACCENT : COLOR_MUTED, fill);
  gfx.setCursor(x + (SETTINGS_TAB_W - gfx.textWidth(label)) / 2,
                SETTINGS_TAB_Y + 13);
  gfx.print(label);
}

static void drawSettingsTabs() {
  drawSettingsTab(0, SettingsSection::Wifi);
  drawSettingsTab(1, SettingsSection::Server);
  drawSettingsTab(2, SettingsSection::Models);
  drawSettingsTab(3, SettingsSection::Voice);
}

static void drawLanguageSelector(int16_t y) {
  useUiFont(UiFont::Small);
  gfx.setTextColor(COLOR_MUTED, COLOR_CARD);
  gfx.setCursor(42, y + 14);
  gfx.print("Reply language");

  constexpr int16_t selectorX = 218;
  constexpr int16_t selectorW = 550;
  constexpr int16_t selectorH = 48;
  constexpr int16_t segmentW = selectorW / 3;
  const uint16_t railEdge = blend565(COLOR_BORDER, COLOR_ACCENT, 28);
  const uint16_t railFill = COLOR_CARD_SOFT;
  gfx.fillRoundRect(selectorX, y, selectorW, selectorH, selectorH / 2, railFill);
  gfx.drawRoundRect(selectorX, y, selectorW, selectorH, selectorH / 2, railEdge);

  const char* languages[] = {"English", "Polish", "Auto"};
  for (uint8_t i = 0; i < 3; ++i) {
    const int16_t x = selectorX + i * segmentW;
    const int16_t w = i == 2 ? selectorW - segmentW * 2 : segmentW;
    const bool active = settings.responseLanguage == languages[i];
    const uint16_t segmentFill = active
        ? blend565(railFill, COLOR_ACCENT, 44)
        : railFill;
    if (active) {
      gfx.fillRoundRect(x + 4, y + 4, w - 8, selectorH - 8,
                        (selectorH - 8) / 2, segmentFill);
    }
    useUiFont(UiFont::Small);
    gfx.setTextColor(active ? COLOR_ACCENT : COLOR_MUTED, segmentFill);
    const String label = languages[i];
    gfx.setCursor(x + (w - gfx.textWidth(label)) / 2,
                  y + (selectorH - gfx.fontHeight()) / 2);
    gfx.print(label);
  }
}

static void drawToggleSwitch(int16_t x, int16_t y, bool enabled,
                             uint16_t baseColor) {
  (void)baseColor;
  constexpr int16_t w = 82;
  constexpr int16_t h = 38;
  const uint16_t edge = enabled ? COLOR_ACCENT : COLOR_BORDER;
  const uint16_t track = enabled
      ? blend565(COLOR_CARD_SOFT, COLOR_ACCENT, 48)
      : blend565(COLOR_CARD_SOFT, COLOR_BG, 26);
  gfx.fillRoundRect(x, y, w, h, h / 2, track);
  gfx.drawRoundRect(x, y, w, h, h / 2, edge);
  const int16_t knobX = enabled ? x + w - h / 2 - 2 : x + h / 2 + 2;
  gfx.fillCircle(knobX, y + h / 2, 13,
                 enabled ? COLOR_ACCENT : COLOR_MUTED);
}

static void drawSpokenReplySelector(int16_t y) {
  useUiFont(UiFont::Small);
  gfx.setTextColor(COLOR_MUTED, COLOR_CARD);
  gfx.setCursor(42, y + 14);
  gfx.print("Spoken reply");

  drawGlassPanel(218, y, 550, 48, COLOR_CARD_SOFT, COLOR_BORDER, 24, COLOR_CARD);
  useUiFont(UiFont::Body);
  gfx.setTextColor(COLOR_TEXT, COLOR_CARD_SOFT);
  gfx.setCursor(238, y + 13);
  gfx.print(settings.ttsEnabled ? "Enabled" : "Disabled");
  drawToggleSwitch(666, y + 5, settings.ttsEnabled, COLOR_CARD_SOFT);
}

static String localServicesSummary() {
  const String api = runtimeHealth.localAiHttpOk ? "API online" : "API check";
  const String chat = runtimeHealth.chatRequestFailed ? "chat error" :
      (runtimeHealth.chatModelReady ? "chat available" :
       (runtimeHealth.modelsListed ? "chat missing" : "chat check"));
  return api + " / " + chat;
}

static String modelServicesSummary() {
  return String("Chat ") + (runtimeHealth.chatRequestFailed ? "error" :
          (runtimeHealth.chatModelReady ? "OK" : (runtimeHealth.modelsListed ? "missing" : "check"))) +
         " / STT " + (runtimeHealth.voiceHttpOk ? "OK" : "missing") +
         " / TTS " + (runtimeHealth.voiceTtsOk ? "OK" : "optional");
}

static void drawSettingsContent() {
  drawGlassPanel(SETTINGS_CONTENT_X, SETTINGS_CONTENT_Y,
                 SETTINGS_CONTENT_W, SETTINGS_CONTENT_H,
                 COLOR_CARD, COLOR_HUD_BLUE, 26, COLOR_BG);

  if (settingsSection == SettingsSection::Wifi) {
    drawSettingsRow(SETTINGS_ROW_Y[0], "Wi-Fi name",
                    settings.wifiSsid.length() > 0 ? settings.wifiSsid : String("Not set"));
    drawSettingsRow(SETTINGS_ROW_Y[1], "Wi-Fi password", maskedPassword(settings.wifiPassword));
    drawSettingsRow(SETTINGS_ROW_Y[2], "Wi-Fi connection",
                    WiFi.status() == WL_CONNECTED ? "Online" : "Offline",
                    "Reconnect", UiIcon::Health);
    drawSettingsRow(SETTINGS_ROW_Y[3], "Panel address", localAddressText(),
                    "", UiIcon::Info, false);
  } else if (settingsSection == SettingsSection::Server) {
    drawSettingsRow(SETTINGS_ROW_Y[0], "LocalAI host",
                    settings.aiHost.length() ? settings.aiHost : String("Not set"));
    drawSettingsRow(SETTINGS_ROW_Y[1], "LocalAI port", String(settings.localAiPort));
    drawSettingsRow(SETTINGS_ROW_Y[2], "API key", maskedPassword(settings.apiKey));
    drawSettingsRow(SETTINGS_ROW_Y[3], "Service state", localServicesSummary(),
                    "", UiIcon::Info, false);
  } else if (settingsSection == SettingsSection::Models) {
    drawSettingsRow(SETTINGS_ROW_Y[0], "Chat model", settings.chatModel);
    drawSettingsRow(SETTINGS_ROW_Y[1], "STT model", settings.sttModel);
    drawSettingsRow(SETTINGS_ROW_Y[2], "TTS model", settings.ttsModel);
    drawSettingsRow(SETTINGS_ROW_Y[3], "Model state", modelServicesSummary(),
                    "", UiIcon::Info, false);
  } else {
    drawSettingsRow(SETTINGS_ROW_Y[0], "TTS voice (optional)",
                    settings.ttsVoice.length() ? settings.ttsVoice : String("Model default"));
    drawLanguageSelector(SETTINGS_ROW_Y[1]);
    drawSpokenReplySelector(SETTINGS_ROW_Y[2]);
    drawSettingsRow(SETTINGS_ROW_Y[3], "Microphone profile", microphoneModeText(),
                    "", UiIcon::Info, false);
  }
}

static void drawSettingsFooter() {
  drawButton(20, 430, 238, 42, "Health", COLOR_CARD_SOFT, COLOR_ACCENT,
             COLOR_TEXT, 2, UiIcon::Health);
  drawButton(281, 430, 238, 42, "About", COLOR_CARD_SOFT, COLOR_BORDER,
             COLOR_TEXT, 2, UiIcon::Info);
  drawButton(542, 430, 238, 42, "Back", COLOR_CARD_SOFT, COLOR_BORDER,
             COLOR_TEXT, 2, UiIcon::Back);
}

static void redrawSettingsWorkspace() {
  if (currentScreen != Screen::Settings) return;
  gfx.startWrite();
  drawSettingsTabs();
  drawSettingsContent();
  gfx.endWrite();
  presentFrame();
  needsRedraw = false;
}

static void redrawLanguageChoice() {
  if (currentScreen != Screen::Settings ||
      settingsSection != SettingsSection::Voice) return;
  gfx.startWrite();
  drawLanguageSelector(SETTINGS_ROW_Y[1]);
  gfx.endWrite();
  presentFrame();
  needsRedraw = false;
}

static void redrawSpokenReplyChoice() {
  if (currentScreen != Screen::Settings ||
      settingsSection != SettingsSection::Voice) return;
  gfx.startWrite();
  drawSpokenReplySelector(SETTINGS_ROW_Y[2]);
  gfx.endWrite();
  presentFrame();
  needsRedraw = false;
}

static void drawSettings() {
  gfx.startWrite();
  drawBackground();
  drawTopBar("Settings");
  drawSettingsTabs();
  drawSettingsContent();
  drawSettingsFooter();
  gfx.endWrite();
  presentFrame();
}

static void drawQuickPrompts() {
  gfx.startWrite();
  drawBackground();
  drawTopBar("Quick prompts");

  useUiFont(UiFont::Small);
  gfx.setTextColor(COLOR_ACCENT, COLOR_BG);
  gfx.setCursor(34, 79);
  gfx.print("One-touch local prompts");

  drawButton(30, 106, 350, 62, "Short local joke", COLOR_CARD_SOFT,
             COLOR_BORDER, COLOR_TEXT, 2, UiIcon::Spark);
  drawButton(420, 106, 350, 62, "Productivity tip", COLOR_CARD_SOFT,
             COLOR_BORDER, COLOR_TEXT, 2, UiIcon::Spark);
  drawButton(30, 190, 350, 62, "Explain ESP32", COLOR_CARD_SOFT,
             COLOR_BORDER, COLOR_TEXT, 2, UiIcon::Spark);
  drawButton(420, 190, 350, 62, "Smart desk idea", COLOR_CARD_SOFT,
             COLOR_BORDER, COLOR_TEXT, 2, UiIcon::Spark);
  drawButton(30, 274, 350, 62, "Debug checklist", COLOR_CARD_SOFT,
             COLOR_BORDER, COLOR_TEXT, 2, UiIcon::Spark);
  drawButton(420, 274, 350, 62, "Local privacy", COLOR_CARD_SOFT,
             COLOR_BORDER, COLOR_TEXT, 2, UiIcon::Spark);

  drawGlassPanel(30, 356, 520, 82, COLOR_CARD, COLOR_HUD_BLUE, 28, COLOR_BG);
  drawWrappedText("Each prompt stays on your LAN and is sent to the configured model through LocalAI.",
                  52, 379, 476, 2, COLOR_MUTED, 1, COLOR_CARD);
  drawButton(590, 402, 178, 54, "Back", COLOR_CARD_SOFT, COLOR_BORDER,
             COLOR_TEXT, 2, UiIcon::Back);
  gfx.endWrite();
  presentFrame();
}

static bool isNumericTarget() {
  return keyboardTarget == KeyboardTarget::LocalAiPort;
}

static bool isPasswordTarget() {
  return keyboardTarget == KeyboardTarget::WifiPassword ||
         keyboardTarget == KeyboardTarget::ApiKey;
}

static String keyboardRow(uint8_t row) {
  if (isNumericTarget()) {
    return row == 0 ? "1234567890" : "";
  }

  if (keyboardSymbols) {
    switch (row) {
      case 0: return "1234567890";
      case 1: return "!@#$%^&*()";
      case 2: return "[]{}<>+=?";
      default: return "\\|;:'\",`~";
    }
  }

  String value;
  switch (row) {
    case 0: value = "1234567890"; break;
    case 1: value = "qwertyuiop"; break;
    case 2: value = "asdfghjkl"; break;
    default: value = "zxcvbnm.-_/"; break;
  }
  if (keyboardShift) value.toUpperCase();
  return value;
}

static constexpr int16_t KEYBOARD_TEXT_X = 34;
static constexpr int16_t KEYBOARD_TEXT_WIDTH = 610;
static constexpr int16_t KEYBOARD_LEFT_X = 654;
static constexpr int16_t KEYBOARD_RIGHT_X = 714;
static constexpr int16_t KEYBOARD_ARROW_W = 52;

// Keep the insertion point visible. Measure in pixels rather than cutting
// after a fixed character count; never split a UTF-8 sequence.
static void keyboardUpdateViewport() {
  if (keyboardCaret > keyboardValue.length()) keyboardCaret = keyboardValue.length();
  if (keyboardViewStart > keyboardCaret) keyboardViewStart = keyboardCaret;
  while (keyboardViewStart < keyboardCaret &&
         gfx.textWidth(keyboardDisplayRange(keyboardViewStart, keyboardCaret)) > KEYBOARD_TEXT_WIDTH - 4) {
    keyboardViewStart = keyboardNext(keyboardViewStart);
  }
  // When moving left or deleting, use any available room before the caret.
  while (keyboardViewStart > 0) {
    const size_t previous = keyboardPrevious(keyboardViewStart);
    if (gfx.textWidth(keyboardDisplayRange(previous, keyboardCaret)) > KEYBOARD_TEXT_WIDTH - 4) break;
    keyboardViewStart = previous;
  }
  keyboardViewEnd = keyboardCaret;
  while (keyboardViewEnd < keyboardValue.length()) {
    const size_t next = keyboardNext(keyboardViewEnd);
    if (gfx.textWidth(keyboardDisplayRange(keyboardViewStart, next)) > KEYBOARD_TEXT_WIDTH - 4) break;
    keyboardViewEnd = next;
  }
}

static void drawKeyboardInputField() {
  drawGlassPanel(18, 70, 764, 54, COLOR_CARD, COLOR_ACCENT, 27, COLOR_BG);
  useUiFont(UiFont::Body);
  keyboardUpdateViewport();
  const int16_t textY = 70 + (54 - gfx.fontHeight()) / 2;
  const int16_t caretX = KEYBOARD_TEXT_X + gfx.textWidth(keyboardDisplayRange(keyboardViewStart, keyboardCaret));
  gfx.setTextColor(COLOR_TEXT, COLOR_CARD);
  gfx.setCursor(KEYBOARD_TEXT_X, textY);
  gfx.print(keyboardDisplayRange(keyboardViewStart, keyboardViewEnd));
  // A steady 2px caret avoids timer-driven screen flicker on the RGB panel.
  gfx.fillRect(caretX, textY - 2, 2, gfx.fontHeight() + 4, COLOR_TEXT);
  drawButton(KEYBOARD_LEFT_X, 79, KEYBOARD_ARROW_W, 36, "<",
             COLOR_CARD_SOFT, COLOR_BORDER, keyboardCaret > 0 ? COLOR_TEXT : COLOR_MUTED,
             2, UiIcon::None, COLOR_CARD);
  drawButton(KEYBOARD_RIGHT_X, 79, KEYBOARD_ARROW_W, 36, ">",
             COLOR_CARD_SOFT, COLOR_BORDER, keyboardCaret < keyboardValue.length() ? COLOR_TEXT : COLOR_MUTED,
             2, UiIcon::None, COLOR_CARD);
}

static void keyboardPlaceCaret(uint16_t x) {
  useUiFont(UiFont::Body);
  const int16_t target = static_cast<int16_t>(x) - KEYBOARD_TEXT_X;
  size_t position = keyboardViewStart;
  int16_t previousWidth = 0;
  while (position < keyboardViewEnd) {
    const size_t next = keyboardNext(position);
    const int16_t width = gfx.textWidth(keyboardDisplayRange(keyboardViewStart, next));
    if (target < (previousWidth + width) / 2) break;
    position = next;
    previousWidth = width;
  }
  keyboardCaret = position;
}

static void drawKeyboardKeyPanel() {
  constexpr int16_t panelX = 12;
  constexpr int16_t panelY = 128;
  constexpr int16_t panelW = 776;
  constexpr int16_t panelH = 266;
  drawGlassPanel(panelX, panelY, panelW, panelH,
                 COLOR_CARD, COLOR_HUD_BLUE, 28, COLOR_BG);

  const int rowY[] = {140, 188, 236, 284};
  for (uint8_t r = 0; r < 4; ++r) {
    const String row = keyboardRow(r);
    if (row.length() == 0) continue;
    const uint8_t keys = row.length();
    const int gap = 5;
    const int keyW = (SCREEN_WIDTH - 40 - gap * (keys - 1)) / keys;
    const int x0 = 20 + (SCREEN_WIDTH - 40 - (keyW * keys + gap * (keys - 1))) / 2;
    for (uint8_t i = 0; i < keys; ++i) {
      drawButton(x0 + i * (keyW + gap), rowY[r], keyW, 40, String(row[i]),
                 COLOR_CARD_SOFT, COLOR_HUD_GRID, COLOR_TEXT, 1,
                 UiIcon::None, COLOR_CARD);
    }
  }

  if (!isNumericTarget()) {
    drawButton(20, 342, 150, 44, keyboardShift ? "Lowercase" : "Uppercase",
               COLOR_CARD_SOFT, keyboardShift ? COLOR_ACCENT : COLOR_BORDER,
               COLOR_TEXT, 1, UiIcon::None, COLOR_CARD);
    drawButton(182, 342, 150, 44, keyboardSymbols ? "Letters" : "Symbols",
               COLOR_CARD_SOFT, keyboardSymbols ? COLOR_ACCENT : COLOR_BORDER,
               COLOR_TEXT, 1, UiIcon::None, COLOR_CARD);
    drawButton(344, 342, 150, 44,
               isPasswordTarget() ? (keyboardShowPassword ? "Hide" : "Show") : "Clear",
               COLOR_CARD_SOFT, COLOR_BORDER, COLOR_TEXT, 1,
               UiIcon::None, COLOR_CARD);
    drawButton(506, 342, 274, 44, "Space", COLOR_CARD_SOFT, COLOR_BORDER,
               COLOR_TEXT, 2, UiIcon::Keyboard, COLOR_CARD);
  }
}

static void drawKeyboardFooter() {
  drawButton(20, 408, 230, 52, "Backspace", COLOR_CARD_SOFT, COLOR_BORDER,
             COLOR_TEXT, 1, UiIcon::DeleteKey);
  drawButton(262, 408, 150, 52, "Cancel", COLOR_CARD_SOFT, COLOR_BORDER,
             COLOR_TEXT, 2, UiIcon::Back);
  drawButton(424, 408, 150, 52, "Clear", COLOR_CARD_SOFT, COLOR_BORDER,
             COLOR_TEXT, 2);
  drawButton(586, 408, 194, 52,
             keyboardTarget == KeyboardTarget::Prompt ? "Ask" : "Save",
             COLOR_CARD_SOFT, COLOR_ACCENT, COLOR_TEXT, 2, UiIcon::Confirm);
}

static void redrawKeyboardInputField() {
  if (currentScreen != Screen::Keyboard) return;
  gfx.startWrite();
  drawKeyboardInputField();
  gfx.endWrite();
  presentFrame();
  needsRedraw = false;
}

static void redrawKeyboardKeyPanel() {
  if (currentScreen != Screen::Keyboard) return;
  gfx.startWrite();
  drawKeyboardKeyPanel();
  gfx.endWrite();
  presentFrame();
  needsRedraw = false;
}

static void redrawKeyboardInputAndKeys() {
  if (currentScreen != Screen::Keyboard) return;
  gfx.startWrite();
  drawKeyboardInputField();
  drawKeyboardKeyPanel();
  gfx.endWrite();
  presentFrame();
  needsRedraw = false;
}

static void drawKeyboard() {
  gfx.startWrite();
  drawBackground();
  drawTopBar(keyboardTitle);
  drawKeyboardInputField();
  drawKeyboardKeyPanel();
  drawKeyboardFooter();
  gfx.endWrite();
  presentFrame();
}

static void drawAbout() {
  gfx.startWrite();
  drawBackground();
  drawTopBar("About");

  drawGlassPanel(34, 78, 732, 318, COLOR_CARD, COLOR_ACCENT, 30, COLOR_BG);

  useUiFont(UiFont::Hero);
  gfx.setTextColor(COLOR_TEXT, COLOR_CARD);
  gfx.setCursor(66, 101);
  gfx.print("Local intelligence, privately owned.");

  useUiFont(UiFont::Small);
  gfx.setTextColor(COLOR_ACCENT, COLOR_CARD);
  gfx.setCursor(68, 142);
  gfx.print(String("Version ") + APP_VERSION + "  /  Created by " + PROJECT_OWNER);

  drawWrappedText(
      "A fully local desk assistant: touch, speech recognition and optional spoken replies use one LocalAI API on your own network. The models run on the server, not on this ESP32.",
      68, 178, 662, 4, COLOR_TEXT, 1, COLOR_CARD);

  drawGlassPanel(68, 286, 316, 74, COLOR_CARD_SOFT, COLOR_SUCCESS, 28, COLOR_CARD);
  useUiFont(UiFont::Small);
  gfx.setTextColor(COLOR_SUCCESS, COLOR_CARD_SOFT);
  gfx.setCursor(88, 302);
  gfx.print("Local by design");
  useUiFont(UiFont::Micro);
  gfx.setTextColor(COLOR_MUTED, COLOR_CARD_SOFT);
  gfx.setCursor(88, 330);
  gfx.print("No cloud AI API or telemetry required.");

  drawGlassPanel(404, 286, 326, 74, COLOR_CARD_SOFT, COLOR_ACCENT, 28, COLOR_CARD);
  useUiFont(UiFont::Small);
  gfx.setTextColor(COLOR_ACCENT, COLOR_CARD_SOFT);
  gfx.setCursor(424, 302);
  gfx.print("Source project");
  useUiFont(UiFont::Micro);
  gfx.setTextColor(COLOR_MUTED, COLOR_CARD_SOFT);
  gfx.setCursor(424, 330);
  gfx.print(PROJECT_URL);

  drawButton(590, 402, 178, 54, "Back", COLOR_CARD_SOFT, COLOR_BORDER,
             COLOR_TEXT, 2, UiIcon::Back);
  gfx.endWrite();
  presentFrame();
}

static void redraw() {
  const uint32_t startedUs = micros();
  switch (currentScreen) {
    case Screen::Home:
      drawHome();
      break;
    case Screen::Settings:
      drawSettings();
      break;
    case Screen::Keyboard:
      drawKeyboard();
      break;
    case Screen::QuickPrompts:
      drawQuickPrompts();
      break;
    case Screen::About:
      drawAbout();
      break;
  }
  const uint32_t elapsedUs = static_cast<uint32_t>(micros() - startedUs);
  Serial.printf("UI render %s: %lu us\n", screenName(currentScreen),
                static_cast<unsigned long>(elapsedUs));
  needsRedraw = false;
}

static void openKeyboard(KeyboardTarget target, const String& title, const String& initialValue) {
  keyboardTarget = target;
  keyboardTitle = title;
  keyboardValue = initialValue;
  keyboardCaret = keyboardValue.length();
  keyboardViewStart = keyboardViewEnd = 0;
  keyboardShift = false;
  keyboardSymbols = false;
  keyboardShowPassword = false;
  currentScreen = Screen::Keyboard;
  needsRedraw = true;
}

static void writeLe16(uint8_t* dst, uint16_t value) {
  dst[0] = static_cast<uint8_t>(value & 0xFF);
  dst[1] = static_cast<uint8_t>((value >> 8) & 0xFF);
}

static void writeLe32(uint8_t* dst, uint32_t value) {
  dst[0] = static_cast<uint8_t>(value & 0xFF);
  dst[1] = static_cast<uint8_t>((value >> 8) & 0xFF);
  dst[2] = static_cast<uint8_t>((value >> 16) & 0xFF);
  dst[3] = static_cast<uint8_t>((value >> 24) & 0xFF);
}

static uint16_t readLe16(const uint8_t* src) {
  return static_cast<uint16_t>(src[0]) | (static_cast<uint16_t>(src[1]) << 8);
}

static uint32_t readLe32(const uint8_t* src) {
  return static_cast<uint32_t>(src[0]) |
         (static_cast<uint32_t>(src[1]) << 8) |
         (static_cast<uint32_t>(src[2]) << 16) |
         (static_cast<uint32_t>(src[3]) << 24);
}

static void writeWavHeader(uint8_t* header, uint32_t pcmBytes, uint32_t sampleRate, uint16_t bitsPerSample, uint16_t channels) {
  memcpy(header + 0, "RIFF", 4);
  writeLe32(header + 4, 36 + pcmBytes);
  memcpy(header + 8, "WAVE", 4);
  memcpy(header + 12, "fmt ", 4);
  writeLe32(header + 16, 16);
  writeLe16(header + 20, 1);
  writeLe16(header + 22, channels);
  writeLe32(header + 24, sampleRate);
  writeLe32(header + 28, sampleRate * channels * bitsPerSample / 8);
  writeLe16(header + 32, channels * bitsPerSample / 8);
  writeLe16(header + 34, bitsPerSample);
  memcpy(header + 36, "data", 4);
  writeLe32(header + 40, pcmBytes);
}

static AudioStats analyzePcm16Mono(const AudioBuffer& audio) {
  AudioStats stats;
  if (audio.data == nullptr || audio.size <= WAV_HEADER_BYTES) {
    return stats;
  }

  const uint8_t* pcm = audio.data + WAV_HEADER_BYTES;
  const size_t pcmBytes = audio.size - WAV_HEADER_BYTES;
  stats.samples = pcmBytes / 2;
  if (stats.samples == 0) {
    return stats;
  }

  int16_t minValue = 32767;
  int16_t maxValue = -32768;
  uint32_t peak = 0;
  uint64_t sumAbs = 0;

  for (uint32_t i = 0; i < stats.samples; ++i) {
    const int16_t sample = static_cast<int16_t>(static_cast<uint16_t>(pcm[i * 2]) | (static_cast<uint16_t>(pcm[i * 2 + 1]) << 8));
    if (sample < minValue) minValue = sample;
    if (sample > maxValue) maxValue = sample;
    const uint32_t absSample = sample < 0 ? static_cast<uint32_t>(-static_cast<int32_t>(sample)) : static_cast<uint32_t>(sample);
    if (absSample > peak) peak = absSample;
    sumAbs += absSample;
  }

  stats.minSample = minValue;
  stats.maxSample = maxValue;
  stats.peak = static_cast<uint16_t>(peak > 32767 ? 32767 : peak);
  stats.meanAbs = static_cast<uint32_t>(sumAbs / stats.samples);
  return stats;
}

static String audioStatsText(const AudioStats& stats) {
  return "samples=" + String(stats.samples) +
         " peak=" + String(stats.peak) +
         " mean=" + String(stats.meanAbs) +
         " min=" + String(stats.minSample) +
         " max=" + String(stats.maxSample);
}

static bool installMicI2S(String& error) {
  i2s_driver_uninstall(MIC_I2S_PORT);

  i2s_config_t config = {};
  config.mode = static_cast<i2s_mode_t>(I2S_MODE_MASTER | I2S_MODE_RX | (AUDIO_MIC_USES_PDM ? I2S_MODE_PDM : 0));
  config.sample_rate = AUDIO_SAMPLE_RATE;
  config.bits_per_sample = I2S_BITS_PER_SAMPLE_16BIT;
  config.channel_format = I2S_CHANNEL_FMT_ONLY_LEFT;
#ifdef I2S_COMM_FORMAT_STAND_I2S
  config.communication_format = I2S_COMM_FORMAT_STAND_I2S;
#else
  config.communication_format = I2S_COMM_FORMAT_I2S;
#endif
  config.intr_alloc_flags = ESP_INTR_FLAG_LEVEL1;
  config.dma_buf_count = 8;
  config.dma_buf_len = 512;
  config.use_apll = false;
  config.tx_desc_auto_clear = false;
  config.fixed_mclk = 0;

  Serial.printf("Installing microphone I2S: mode=%s, rate=%lu, sd=%d, ws=%d, clk=%d\n",
                AUDIO_MIC_USES_PDM ? "PDM" : "standard-I2S",
                static_cast<unsigned long>(AUDIO_SAMPLE_RATE),
                PIN_MIC_DATA, PIN_MIC_WS, PIN_MIC_CLK);

  esp_err_t result = i2s_driver_install(MIC_I2S_PORT, &config, 0, nullptr);
  if (result != ESP_OK) {
    error = "Mic I2S driver install failed: " + String(static_cast<int>(result));
    return false;
  }

  i2s_pin_config_t pins = {};
  pins.bck_io_num = AUDIO_MIC_USES_PDM ? I2S_PIN_NO_CHANGE : PIN_MIC_CLK;
  pins.ws_io_num = AUDIO_MIC_USES_PDM ? PIN_MIC_CLK : PIN_MIC_WS;
  pins.data_out_num = I2S_PIN_NO_CHANGE;
  pins.data_in_num = PIN_MIC_DATA;
#if ESP_IDF_VERSION >= ESP_IDF_VERSION_VAL(4, 4, 0)
  pins.mck_io_num = I2S_PIN_NO_CHANGE;
#endif

  result = i2s_set_pin(MIC_I2S_PORT, &pins);
  if (result != ESP_OK) {
    error = "Mic I2S pin setup failed: " + String(static_cast<int>(result));
    i2s_driver_uninstall(MIC_I2S_PORT);
    return false;
  }

  i2s_zero_dma_buffer(MIC_I2S_PORT);
  return true;
}

static bool recordWav(AudioBuffer& output, String& error) {
  const uint32_t pcmBytes = AUDIO_SAMPLE_RATE * VOICE_RECORD_SECONDS * AUDIO_CHANNELS * (AUDIO_BITS_PER_SAMPLE / 8);
  const size_t totalBytes = WAV_HEADER_BYTES + pcmBytes;
  output.release();

  output.data = static_cast<uint8_t*>(heap_caps_malloc(totalBytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
  if (output.data == nullptr) {
    output.data = static_cast<uint8_t*>(heap_caps_malloc(totalBytes, MALLOC_CAP_8BIT));
  }
  if (output.data == nullptr) {
    error = "Not enough memory for audio buffer";
    return false;
  }
  output.size = totalBytes;

  writeWavHeader(output.data, pcmBytes, AUDIO_SAMPLE_RATE, AUDIO_BITS_PER_SAMPLE, AUDIO_CHANNELS);

  if (!installMicI2S(error)) {
    output.release();
    return false;
  }

  // Let the digital microphone clock and DMA path settle before the audible
  // start cue. This removes startup transients without discarding the user's
  // first word after the tone.
  uint8_t warmupBuffer[512];
  const uint32_t warmupStartedAt = millis();
  while (millis() - warmupStartedAt < MIC_WARMUP_MS) {
    size_t warmupBytes = 0;
    const esp_err_t warmupResult = i2s_read(
        MIC_I2S_PORT, warmupBuffer, sizeof(warmupBuffer), &warmupBytes,
        pdMS_TO_TICKS(120));
    if (warmupResult != ESP_OK) {
      error = "Mic warm-up failed: " + String(static_cast<int>(warmupResult));
      i2s_driver_uninstall(MIC_I2S_PORT);
      output.release();
      return false;
    }
    yield();
  }

  boardBeep(true);
  delay(70);
  boardBeep(false);
  delay(MIC_POST_TONE_SETTLE_MS);
  i2s_zero_dma_buffer(MIC_I2S_PORT);

  uint8_t* cursor = output.data + WAV_HEADER_BYTES;
  size_t remaining = pcmBytes;
  uint32_t startedAt = millis();

  while (remaining > 0) {
    size_t bytesRead = 0;
    const size_t toRead = remaining > 1024 ? 1024 : remaining;
    esp_err_t result = i2s_read(MIC_I2S_PORT, cursor, toRead, &bytesRead, pdMS_TO_TICKS(1000));
    if (result != ESP_OK) {
      error = "Mic I2S read failed: " + String(static_cast<int>(result));
      i2s_driver_uninstall(MIC_I2S_PORT);
      output.release();
      return false;
    }
    cursor += bytesRead;
    remaining -= bytesRead;
    yield();

    if (millis() - startedAt > (VOICE_RECORD_SECONDS + 3) * 1000UL) {
      error = "Recording timeout";
      i2s_driver_uninstall(MIC_I2S_PORT);
      output.release();
      return false;
    }
  }

  i2s_driver_uninstall(MIC_I2S_PORT);
  lastAudioStats = analyzePcm16Mono(output);
  Serial.println("Recorded WAV audio stats: " + audioStatsText(lastAudioStats));
  return true;
}

static bool installSpeakerI2S(const WavInfo& wav, String& error) {
  i2s_driver_uninstall(SPEAKER_I2S_PORT);

  i2s_config_t config = {};
  config.mode = static_cast<i2s_mode_t>(I2S_MODE_MASTER | I2S_MODE_TX);
  config.sample_rate = wav.sampleRate;
  config.bits_per_sample = I2S_BITS_PER_SAMPLE_16BIT;
  config.channel_format = wav.channels == 1 ? I2S_CHANNEL_FMT_ONLY_LEFT : I2S_CHANNEL_FMT_RIGHT_LEFT;
#ifdef I2S_COMM_FORMAT_STAND_I2S
  config.communication_format = I2S_COMM_FORMAT_STAND_I2S;
#else
  config.communication_format = I2S_COMM_FORMAT_I2S;
#endif
  config.intr_alloc_flags = ESP_INTR_FLAG_LEVEL1;
  config.dma_buf_count = 8;
  config.dma_buf_len = 512;
  config.use_apll = false;
  config.tx_desc_auto_clear = true;
  config.fixed_mclk = 0;

  esp_err_t result = i2s_driver_install(SPEAKER_I2S_PORT, &config, 0, nullptr);
  if (result != ESP_OK) {
    error = "Speaker I2S driver install failed: " + String(static_cast<int>(result));
    return false;
  }

  i2s_pin_config_t pins = {};
  pins.bck_io_num = PIN_SPK_BCLK;
  pins.ws_io_num = PIN_SPK_LRCLK;
  pins.data_out_num = PIN_SPK_DATA;
  pins.data_in_num = I2S_PIN_NO_CHANGE;
#if ESP_IDF_VERSION >= ESP_IDF_VERSION_VAL(4, 4, 0)
  pins.mck_io_num = I2S_PIN_NO_CHANGE;
#endif

  result = i2s_set_pin(SPEAKER_I2S_PORT, &pins);
  if (result != ESP_OK) {
    error = "Speaker I2S pin setup failed: " + String(static_cast<int>(result));
    i2s_driver_uninstall(SPEAKER_I2S_PORT);
    return false;
  }

  i2s_set_clk(SPEAKER_I2S_PORT, wav.sampleRate, I2S_BITS_PER_SAMPLE_16BIT, wav.channels == 1 ? I2S_CHANNEL_MONO : I2S_CHANNEL_STEREO);
  i2s_zero_dma_buffer(SPEAKER_I2S_PORT);
  return true;
}

static bool readExact(Stream& stream, uint8_t* buffer, size_t length, uint32_t timeoutMs) {
  size_t offset = 0;
  const uint32_t startedAt = millis();
  while (offset < length && millis() - startedAt < timeoutMs) {
    if (stream.available() > 0) {
      offset += stream.readBytes(buffer + offset, length - offset);
    } else {
      delay(5);
    }
    yield();
  }
  return offset == length;
}

static bool skipBytes(Stream& stream, uint32_t length, uint32_t timeoutMs) {
  uint8_t scratch[64];
  uint32_t remaining = length;
  while (remaining > 0) {
    const size_t chunk = remaining > sizeof(scratch) ? sizeof(scratch) : remaining;
    if (!readExact(stream, scratch, chunk, timeoutMs)) {
      return false;
    }
    remaining -= chunk;
  }
  return true;
}

static bool parseWavHeader(Stream& stream, WavInfo& wav, String& error) {
  uint8_t riff[12];
  if (!readExact(stream, riff, sizeof(riff), 5000)) {
    error = "TTS stream did not send a WAV header";
    return false;
  }
  if (memcmp(riff, "RIFF", 4) != 0 || memcmp(riff + 8, "WAVE", 4) != 0) {
    error = "TTS response is not a WAV file";
    return false;
  }

  bool gotFormat = false;
  const uint32_t startedAt = millis();
  while (millis() - startedAt < 5000) {
    uint8_t chunkHeader[8];
    if (!readExact(stream, chunkHeader, sizeof(chunkHeader), 5000)) {
      error = "WAV chunk header timeout";
      return false;
    }
    const uint32_t chunkSize = readLe32(chunkHeader + 4);

    if (memcmp(chunkHeader, "fmt ", 4) == 0) {
      uint8_t fmt[32] = {};
      const uint32_t readSize = chunkSize > sizeof(fmt) ? sizeof(fmt) : chunkSize;
      if (!readExact(stream, fmt, readSize, 5000)) {
        error = "WAV fmt chunk timeout";
        return false;
      }
      if (chunkSize > readSize && !skipBytes(stream, chunkSize - readSize, 5000)) {
        error = "WAV fmt skip timeout";
        return false;
      }
      const uint16_t audioFormat = readLe16(fmt + 0);
      wav.channels = readLe16(fmt + 2);
      wav.sampleRate = readLe32(fmt + 4);
      wav.bitsPerSample = readLe16(fmt + 14);
      if (audioFormat != 1 || wav.bitsPerSample != 16 || (wav.channels != 1 && wav.channels != 2)) {
        error = "Only 16-bit PCM mono/stereo WAV is supported";
        return false;
      }
      gotFormat = true;
    } else if (memcmp(chunkHeader, "data", 4) == 0) {
      if (!gotFormat) {
        error = "WAV data chunk arrived before format chunk";
        return false;
      }
      wav.dataBytes = chunkSize;
      return true;
    } else {
      if (!skipBytes(stream, chunkSize, 5000)) {
        error = "WAV chunk skip timeout";
        return false;
      }
    }

    if (chunkSize % 2 == 1) {
      if (!skipBytes(stream, 1, 5000)) {
        error = "WAV padding skip timeout";
        return false;
      }
    }
  }

  error = "WAV data chunk not found";
  return false;
}

static bool playWavStream(Stream& stream, String& error) {
  WavInfo wav;
  if (!parseWavHeader(stream, wav, error)) {
    return false;
  }

  if (!installSpeakerI2S(wav, error)) {
    return false;
  }

  uint8_t buffer[1024];
  uint32_t remaining = wav.dataBytes;
  while (remaining > 0) {
    const size_t toRead = remaining > sizeof(buffer) ? sizeof(buffer) : remaining;
    if (!readExact(stream, buffer, toRead, 3000)) {
      error = "TTS audio stream timeout";
      i2s_driver_uninstall(SPEAKER_I2S_PORT);
      return false;
    }
    size_t written = 0;
    esp_err_t result = i2s_write(SPEAKER_I2S_PORT, buffer, toRead, &written, pdMS_TO_TICKS(1000));
    if (result != ESP_OK || written == 0) {
      error = "Speaker I2S write failed";
      i2s_driver_uninstall(SPEAKER_I2S_PORT);
      return false;
    }
    remaining -= toRead;
    yield();
  }

  delay(80);
  i2s_zero_dma_buffer(SPEAKER_I2S_PORT);
  i2s_driver_uninstall(SPEAKER_I2S_PORT);
  return true;
}

static uint8_t* allocateRequestBuffer(size_t size) {
  uint8_t* data = static_cast<uint8_t*>(
      heap_caps_malloc(size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
  if (data == nullptr) {
    data = static_cast<uint8_t*>(heap_caps_malloc(size, MALLOC_CAP_8BIT));
  }
  return data;
}

class BoundedBufferSink final : public Stream {
 public:
  BoundedBufferSink(uint8_t* data, size_t capacity)
      : data_(data), capacity_(capacity) {}

  size_t write(uint8_t value) override {
    if (size_ >= capacity_) {
      overflowed_ = true;
      return 0;
    }
    data_[size_++] = value;
    return 1;
  }

  size_t write(const uint8_t* buffer, size_t length) override {
    if (buffer == nullptr || length == 0) return 0;
    const size_t remaining = capacity_ - size_;
    const size_t accepted = length < remaining ? length : remaining;
    if (accepted > 0) memcpy(data_ + size_, buffer, accepted);
    size_ += accepted;
    if (accepted != length) overflowed_ = true;
    return accepted;
  }

  int available() override { return 0; }
  int read() override { return -1; }
  int peek() override { return -1; }
  void flush() override {}

  size_t size() const { return size_; }
  bool overflowed() const { return overflowed_; }

 private:
  uint8_t* data_;
  size_t capacity_;
  size_t size_ = 0;
  bool overflowed_ = false;
};

class ReadOnlyBufferStream final : public Stream {
 public:
  ReadOnlyBufferStream(const uint8_t* data, size_t size)
      : data_(data), size_(size) {}

  int available() override {
    return static_cast<int>(size_ - offset_);
  }

  int read() override {
    return offset_ < size_ ? data_[offset_++] : -1;
  }

  int peek() override {
    return offset_ < size_ ? data_[offset_] : -1;
  }

  void flush() override {}
  size_t write(uint8_t) override { return 0; }

 private:
  const uint8_t* data_;
  size_t size_;
  size_t offset_ = 0;
};

// Only use visible assistant content, never reasoning_content as an answer.
// A reasoning-only response may be valid JSON but contain no final answer.
static bool parseChatPayload(char* payload, size_t length, String& answer,
                             String& error, bool& retryWithMoreTokens) {
  retryWithMoreTokens = false;
  answer = "";
  StaticJsonDocument<512> filter;
  filter["choices"][0]["message"]["content"] = true;
  filter["choices"][0]["message"]["reasoning_content"] = true;
  filter["choices"][0]["message"]["reasoning"] = true;
  filter["choices"][0]["finish_reason"] = true;
  filter["usage"]["completion_tokens"] = true;
  filter["usage"]["completion_tokens_details"]["reasoning_tokens"] = true;
  filter["error"] = true;
  DynamicJsonDocument response(8192);
  const DeserializationError jsonError = deserializeJson(
      response, payload, length, DeserializationOption::Filter(filter));
  if (jsonError) {
    error = "Invalid LocalAI chat JSON: " + String(jsonError.c_str());
    return false;
  }
  if (!response["error"].isNull()) {
    error = "LocalAI returned an API error. Check server logs.";
    return false;
  }
  JsonObjectConst choice = response["choices"][0].as<JsonObjectConst>();
  if (choice.isNull()) {
    error = "LocalAI response has no chat choice. Check server logs.";
    return false;
  }
  JsonVariantConst content = choice["message"]["content"];
  if (content.is<const char*>()) {
    answer = String(content.as<const char*>());
  } else if (content.is<JsonArrayConst>()) {
    for (JsonVariantConst part : content.as<JsonArrayConst>()) {
      const char* text = part.is<const char*>() ? part.as<const char*>() : (part["text"] | "");
      if (text != nullptr && text[0] != '\0') {
        if (answer.length() > 0) answer += "\n";
        answer += text;
      }
    }
  }
  answer.trim();
  const String finishReason = choice["finish_reason"] | "";
  const bool hitLimit = finishReason == "length";
  const char* reasoningContent = choice["message"]["reasoning_content"] | "";
  const char* reasoning = choice["message"]["reasoning"] | "";
  const unsigned completionTokens = response["usage"]["completion_tokens"] | 0U;
  const unsigned reasoningTokens = response["usage"]["completion_tokens_details"]["reasoning_tokens"] | 0U;
  const bool hadReasoning = reasoningContent[0] != '\0' || reasoning[0] != '\0' || reasoningTokens > 0;
  // Log only diagnostics, not the prompt, response, reasoning or API key.
  Serial.printf("LocalAI chat: finish=%s, content_bytes=%u, reasoning=%s, completion_tokens=%u, reasoning_tokens=%u\n",
                hitLimit ? "length" : (finishReason == "stop" ? "stop" : "other"),
                static_cast<unsigned>(answer.length()), hadReasoning ? "yes" : "no",
                completionTokens, reasoningTokens);
  if (answer.length() > 0) return true;
  retryWithMoreTokens = hitLimit || hadReasoning;
  if (hitLimit) {
    error = "Chat token limit reached without an answer. Disable model thinking in LocalAI.";
  } else if (hadReasoning) {
    error = "LocalAI returned reasoning only. Disable model thinking in LocalAI.";
  } else {
    error = "LocalAI returned no answer (HTTP 200). Check the model and server logs.";
  }
  return false;
}

static bool localAiChatAttempt(const String& prompt, uint16_t maxTokens,
                               String& answer, String& error, int& httpCode,
                               bool& retryWithMoreTokens) {
  retryWithMoreTokens = false;
  httpCode = 0;
  WiFiClient client;
  HTTPClient http;
  if (!http.begin(client, localAiUrl("/v1/chat/completions"))) {
    error = "Cannot prepare the LocalAI chat request";
    return false;
  }
  http.setConnectTimeout(7000);
  http.setTimeout(AI_TIMEOUT_MS);
  http.setReuse(false);
  http.setFollowRedirects(HTTPC_DISABLE_FOLLOW_REDIRECTS);
  http.addHeader("Content-Type", "application/json");
  http.addHeader("Accept", "application/json");
  http.addHeader("Connection", "close");
  if (settings.apiKey.length() > 0) {
    http.addHeader("Authorization", "Bearer " + settings.apiKey);
  }

  String body;
  {
    DynamicJsonDocument request(2560 + prompt.length() + settings.chatModel.length());
    request["model"] = settings.chatModel;
    request["stream"] = false;
    request["temperature"] = 0.6;
    request["max_tokens"] = maxTokens;
    // LocalAI supports per-request metadata. This does not change settings
    // for other clients sharing the same server. Older backends may ignore it.
    request.createNestedObject("metadata")["enable_thinking"] = "false";
    JsonArray messages = request.createNestedArray("messages");
    JsonObject systemMessage = messages.createNestedObject();
    systemMessage["role"] = "system";
    systemMessage["content"] = responseSystemPrompt();
    JsonObject userMessage = messages.createNestedObject();
    userMessage["role"] = "user";
    userMessage["content"] = prompt;
    if (request.overflowed() || serializeJson(request, body) == 0) {
      http.end();
      error = "Not enough memory to prepare the request";
      return false;
    }
  }
  httpCode = http.POST(body);
  Serial.printf("LocalAI chat HTTP: %d (max_tokens=%u)\n", httpCode,
                static_cast<unsigned>(maxTokens));
  if (httpCode <= 0) {
    error = "LocalAI chat request failed: " + httpStatusText(httpCode);
    http.end();
    return false;
  }
  if (httpCode < 200 || httpCode >= 300) {
    error = "LocalAI chat HTTP " + String(httpCode);
    if (httpCode == 401 || httpCode == 403) error += ": check API key";
    else if (httpCode == 404) error += ": check model ID and endpoint";
    else if (httpCode == 400) error += ": check model configuration";
    else error += ": check server logs";
    http.end();
    return false;
  }

  const int declaredSize = http.getSize();
  if (declaredSize > static_cast<int>(MAX_CHAT_RESPONSE_BYTES)) {
    http.end();
    error = "LocalAI chat response exceeds 64 KiB";
    return false;
  }
  const size_t capacity = declaredSize >= 0 ? static_cast<size_t>(declaredSize) : MAX_CHAT_RESPONSE_BYTES;
  uint8_t* data = allocateRequestBuffer(capacity + 1U);
  if (data == nullptr) {
    http.end();
    error = "Not enough memory to receive the chat response";
    return false;
  }
  BoundedBufferSink sink(data, capacity);
  const int copied = http.writeToStream(&sink);
  http.end();
  const size_t received = sink.size();
  bool ok = false;
  if (sink.overflowed()) {
    error = "LocalAI chat response exceeds its size limit";
  } else if (copied < 0 || (declaredSize >= 0 && received != capacity)) {
    error = "Incomplete LocalAI chat response. Check server logs.";
  } else if (received == 0) {
    error = "LocalAI returned an empty HTTP body";
  } else {
    data[received] = 0;
    ok = parseChatPayload(reinterpret_cast<char*>(data), received, answer, error, retryWithMoreTokens);
  }
  free(data);
  return ok;
}

static bool localAiGenerate(const String& prompt, String& answer, String& error,
                            int& httpCode) {
  httpCode = 0;
  if (WiFi.status() != WL_CONNECTED) {
    error = "Wi-Fi is not connected";
    return false;
  }
  if (settings.aiHost.length() == 0) {
    error = "Configure the LocalAI host in Settings";
    return false;
  }
  if (settings.chatModel.length() == 0) {
    error = "Configure a chat model in Settings";
    return false;
  }
  bool retryWithMoreTokens = false;
  if (localAiChatAttempt(prompt, CHAT_MAX_TOKENS, answer, error, httpCode, retryWithMoreTokens)) {
    return true;
  }
  if (!retryWithMoreTokens || WiFi.status() != WL_CONNECTED) return false;
  // One bounded retry only for a valid, empty completion with evidence of a
  // token limit or reasoning. Do not retry HTTP or transport errors blindly.
  showBlockingStatus("Retrying local chat", "The model returned no final answer. Trying once with a larger token budget.");
  return localAiChatAttempt(prompt, CHAT_RETRY_MAX_TOKENS, answer, error, httpCode, retryWithMoreTokens);
}

static bool speechToText(const AudioBuffer& audio, String& transcript,
                         String& error, bool& serviceReachable) {
  serviceReachable = false;
  if (WiFi.status() != WL_CONNECTED) {
    error = "Wi-Fi is not connected";
    return false;
  }
  if (settings.sttModel.length() == 0) {
    error = "Configure an STT model in Settings";
    return false;
  }

  const String boundary = String("----LocalDeskAI") +
                          String(esp_random(), HEX) +
                          String(esp_random(), HEX);
  const String fileHeader =
      "--" + boundary +
      "\r\nContent-Disposition: form-data; name=\"file\"; filename=\"panel.wav\"\r\n"
      "Content-Type: audio/wav\r\n\r\n";

  String fields =
      "\r\n--" + boundary +
      "\r\nContent-Disposition: form-data; name=\"model\"\r\n\r\n" +
      settings.sttModel;
  const String language = sttLanguageCode();
  if (language != "auto") {
    fields += "\r\n--" + boundary +
              "\r\nContent-Disposition: form-data; name=\"language\"\r\n\r\n" +
              language;
  }
  fields += "\r\n--" + boundary +
            "\r\nContent-Disposition: form-data; name=\"response_format\"\r\n\r\njson" +
            "\r\n--" + boundary + "--\r\n";

  const size_t bodySize = fileHeader.length() + audio.size + fields.length();
  uint8_t* body = allocateRequestBuffer(bodySize);
  if (body == nullptr) {
    error = "Not enough memory to prepare the LocalAI transcription request";
    return false;
  }
  size_t offset = 0;
  memcpy(body + offset, fileHeader.c_str(), fileHeader.length());
  offset += fileHeader.length();
  memcpy(body + offset, audio.data, audio.size);
  offset += audio.size;
  memcpy(body + offset, fields.c_str(), fields.length());

  const String contentType = "multipart/form-data; boundary=" + boundary;
  String payload;
  int finalCode = 0;
  for (uint8_t attempt = 0; attempt < 2; ++attempt) {
    WiFiClient client;
    HTTPClient http;
    http.setConnectTimeout(7000);
    http.setTimeout(60000);
    http.setReuse(false);
    http.setFollowRedirects(HTTPC_DISABLE_FOLLOW_REDIRECTS);
    if (!http.begin(client, localAiUrl("/v1/audio/transcriptions"))) {
      free(body);
      error = "Cannot prepare the LocalAI transcription request";
      return false;
    }
    http.addHeader("Content-Type", contentType);
    http.addHeader("Accept", "application/json");
    http.addHeader("Connection", "close");
    if (settings.apiKey.length() > 0) {
      http.addHeader("Authorization", "Bearer " + settings.apiKey);
    }

    finalCode = http.sendRequest("POST", body, bodySize);
    payload = finalCode > 0 ? http.getString() : "";
    http.end();
    if (finalCode >= 200 && finalCode < 300) break;
    const bool temporary = finalCode <= 0 || finalCode == 500 ||
                           finalCode == 502 || finalCode == 503;
    if (!temporary || attempt == 1) break;
    showBlockingStatus("Speech model is warming up",
                       "LocalAI is loading the configured STT model. Retrying automatically.");
    delay(1300);
  }
  free(body);

  if (finalCode <= 0) {
    error = "STT request failed: " + httpStatusText(finalCode);
    return false;
  }
  if (finalCode < 200 || finalCode >= 300) {
    error = "LocalAI STT HTTP " + String(finalCode) + ": " +
            trimToWidth(payload, 150);
    return false;
  }
  serviceReachable = true;

  DynamicJsonDocument response(4096);
  const DeserializationError jsonError = deserializeJson(response, payload);
  if (jsonError) {
    error = "Cannot parse LocalAI transcription JSON: " +
            String(jsonError.c_str());
    return false;
  }
  transcript = response["text"].as<String>();
  if (transcript.length() == 0) transcript = response["transcript"].as<String>();
  transcript.trim();
  if (transcript.length() == 0) {
    if (lastAudioStats.peak < 250 || lastAudioStats.meanAbs < 20) {
      error = "No speech was recognized because the recording was nearly silent. Keep S1=0/S0=0, speak after the start tone and stay close to the microphone. " +
              audioStatsText(lastAudioStats);
    } else {
      error = "No clear speech was recognized. Try speaking for a little longer after the start tone. " +
              audioStatsText(lastAudioStats);
    }
    return false;
  }
  return true;
}

static bool speakText(const String& text, String& error) {
  if (!settings.ttsEnabled) return true;
  if (WiFi.status() != WL_CONNECTED) {
    error = "Wi-Fi is not connected";
    return false;
  }
  if (settings.ttsModel.length() == 0) {
    error = "Configure a TTS model in Settings";
    return false;
  }

  WiFiClient client;
  HTTPClient http;
  http.setConnectTimeout(7000);
  http.setTimeout(60000);
  http.setReuse(false);
  http.setFollowRedirects(HTTPC_DISABLE_FOLLOW_REDIRECTS);
  if (!http.begin(client, localAiUrl("/v1/audio/speech"))) {
    error = "Cannot prepare the LocalAI speech request";
    return false;
  }
  http.addHeader("Content-Type", "application/json");
  http.addHeader("Accept", "audio/wav");
  http.addHeader("Connection", "close");
  if (settings.apiKey.length() > 0) {
    http.addHeader("Authorization", "Bearer " + settings.apiKey);
  }

  DynamicJsonDocument request(1536);
  request["model"] = settings.ttsModel;
  request["input"] = trimToWidth(text, 480);
  if (settings.ttsVoice.length() > 0) {
    request["voice"] = settings.ttsVoice;
  }
  const String language = sttLanguageCode();
  if (language != "auto") {
    request["language"] = language;
  }
  request["response_format"] = "wav";
  String body;
  serializeJson(request, body);

  const int code = http.POST(body);
  if (code <= 0) {
    error = "TTS request failed: " + httpStatusText(code);
    http.end();
    return false;
  }
  if (code < 200 || code >= 300) {
    const String payload = http.getString();
    error = "LocalAI TTS HTTP " + String(code) + ": " +
            trimToWidth(payload, 120);
    http.end();
    return false;
  }

  const int declaredSize = http.getSize();
  if (declaredSize == 0 ||
      declaredSize > static_cast<int>(MAX_TTS_WAV_BYTES)) {
    error = "LocalAI returned an invalid or oversized TTS response";
    http.end();
    return false;
  }

  const size_t capacity = declaredSize > 0
      ? static_cast<size_t>(declaredSize)
      : MAX_TTS_WAV_BYTES;
  uint8_t* wavData = allocateRequestBuffer(capacity);
  if (wavData == nullptr) {
    error = "Not enough memory for the LocalAI TTS response";
    http.end();
    return false;
  }

  BoundedBufferSink sink(wavData, capacity);
  const int copied = http.writeToStream(&sink);
  const size_t received = sink.size();
  http.end();
  if (copied < 0 || sink.overflowed() || received <= WAV_HEADER_BYTES ||
      (declaredSize >= 0 && received != static_cast<size_t>(declaredSize))) {
    free(wavData);
    error = "The LocalAI TTS response is incomplete";
    return false;
  }

  ReadOnlyBufferStream wavStream(wavData, received);
  const bool ok = playWavStream(wavStream, error);
  free(wavData);
  return ok;
}

static bool modelListContains(JsonArrayConst data, const String& requested) {
  if (requested.length() == 0) return false;
  for (JsonVariantConst item : data) {
    if (String(item["id"] | "") == requested) return true;
  }
  return false;
}

static bool parseLocalAiModels(int code, const String& payload,
                               const String& transportError) {
  runtimeHealth.localAiChecked = true;
  runtimeHealth.localAiHttpOk = code > 0;
  runtimeHealth.modelsListed = false;
  runtimeHealth.chatModelReady = false;
  // A model-list check does not prove that the previous generation issue is fixed.
  runtimeHealth.voiceChecked = true;
  runtimeHealth.voiceHttpOk = false;
  runtimeHealth.voiceTtsChecked = true;
  runtimeHealth.voiceTtsOk = false;

  if (code != HTTP_CODE_OK) {
    runtimeHealth.localAiDetail = code > 0 ? httpStatusText(code) : transportError;
    runtimeHealth.voiceDetail = code > 0 ? "model list unavailable" : "LocalAI unavailable";
    updateServiceStatusFromHealth();
    return false;
  }

  StaticJsonDocument<64> filter;
  filter["data"][0]["id"] = true;
  DynamicJsonDocument models(32768);
  const DeserializationError parseError = deserializeJson(
      models, payload, DeserializationOption::Filter(filter));
  if (parseError || !models["data"].is<JsonArray>()) {
    runtimeHealth.localAiDetail = "invalid /v1/models response";
    runtimeHealth.voiceDetail = "model list unavailable";
    updateServiceStatusFromHealth();
    return false;
  }

  const JsonArrayConst data = models["data"].as<JsonArrayConst>();
  runtimeHealth.localAiHttpOk = true;
  runtimeHealth.modelsListed = true;
  runtimeHealth.chatModelReady = modelListContains(data, settings.chatModel);
  runtimeHealth.voiceHttpOk = modelListContains(data, settings.sttModel);
  runtimeHealth.voiceTtsOk = modelListContains(data, settings.ttsModel);
  runtimeHealth.localAiDetail = runtimeHealth.chatModelReady
      ? settings.aiHost + ":" + String(settings.localAiPort) + " / chat ready"
      : "API online, chat model not listed";
  runtimeHealth.voiceDetail = runtimeHealth.voiceHttpOk
      ? (runtimeHealth.voiceTtsOk ? "STT and TTS models listed"
                                  : "STT ready, TTS optional")
      : "STT model not listed";
  updateServiceStatusFromHealth();
  return runtimeHealth.chatModelReady;
}

static bool ensureVoiceServiceReady(bool showFailure) {
  if (WiFi.status() != WL_CONNECTED) {
    runtimeHealth.voiceChecked = true;
    runtimeHealth.voiceHttpOk = false;
    runtimeHealth.voiceDetail = "no Wi-Fi";
    updateServiceStatusFromHealth();
    if (showFailure) {
      showBlockingStatus("Voice is unavailable",
                         "Connect Wi-Fi and start the LocalAI container first.");
      delay(1800);
    }
    return false;
  }
  if (settings.aiHost.length() == 0) {
    runtimeHealth.voiceChecked = true;
    runtimeHealth.voiceHttpOk = false;
    runtimeHealth.voiceDetail = "server not configured";
    updateServiceStatusFromHealth();
    if (showFailure) {
      showBlockingStatus("LocalAI is not configured",
                         "Set the LocalAI host in Settings > Server.");
      delay(1800);
      currentScreen = Screen::Home;
      needsRedraw = true;
    }
    return false;
  }

  showBlockingStatus("Checking LocalAI voice",
                     "Checking whether the configured STT model is available.");
  String payload;
  String error;
  const int code = localAiGetCode(localAiUrl("/v1/models"),
                                  HEALTH_LOCALAI_TIMEOUT_MS, payload, error);
  parseLocalAiModels(code, payload, error);
  updateBootFromHealth();
  if (runtimeHealth.voiceHttpOk) return true;

  if (showFailure) {
    if (!runtimeHealth.localAiHttpOk || !runtimeHealth.modelsListed) {
      showBlockingStatus("Cannot check STT model", "Check LocalAI, the API key and network in Settings > Health.");
    } else {
      showBlockingStatus("STT model is not ready",
                         "Install the configured STT model in LocalAI or change it in Settings > Models, then tap Voice again.");
    }
    delay(2600);
    currentScreen = Screen::Home;
    needsRedraw = true;
  }
  return false;
}

static void checkLocalServices(bool showScreen) {
  if (showScreen) {
    bootWifiState = ServiceState::Checking;
    bootLocalAiState = ServiceState::Checking;
    bootVoiceState = ServiceState::Optional;
    drawStartupDashboard("Checking local services",
                         "Testing Wi-Fi, the LocalAI API and configured model identifiers.",
                         72, false);
    animateStartupFor(240);
  }

  runtimeHealth.wifiChecked = true;
  runtimeHealth.localAiChecked = false;
  runtimeHealth.voiceChecked = false;

  if (WiFi.status() != WL_CONNECTED) {
    runtimeHealth.wifiOk = false;
    runtimeHealth.wifiDetail = "not connected";
    runtimeHealth.localAiChecked = true;
    runtimeHealth.localAiHttpOk = false;
    runtimeHealth.modelsListed = false;
    runtimeHealth.chatModelReady = false;
    runtimeHealth.localAiDetail = "no Wi-Fi";
    runtimeHealth.voiceChecked = true;
    runtimeHealth.voiceHttpOk = false;
    runtimeHealth.voiceTtsChecked = true;
    runtimeHealth.voiceTtsOk = false;
    runtimeHealth.voiceDetail = "no Wi-Fi";
    updateServiceStatusFromHealth();
    if (showScreen) {
      drawStartupDashboard("Network unavailable",
                           "The interface is ready, but local AI requires the configured LAN.",
                           80, false);
    }
    return;
  }

  runtimeHealth.wifiOk = true;
  runtimeHealth.wifiDetail = WiFi.localIP().toString() +
                             " RSSI " + String(WiFi.RSSI()) + " dBm";
  updateServiceStatusFromHealth();
  if (showScreen) {
    drawStartupDashboard("Private network online",
                         "The panel is connected. Checking LocalAI now.",
                         80, false);
    animateStartupFor(180);
  }

  String tcpDetail;
  const bool tcpOk = rawTcpConnect(settings.aiHost, settings.localAiPort,
                                   HEALTH_LOCALAI_TIMEOUT_MS / 2, tcpDetail);
  String modelsPayload;
  String modelsError;
  const int modelsCode = tcpOk
      ? localAiGetCode(localAiUrl("/v1/models"), HEALTH_LOCALAI_TIMEOUT_MS,
                       modelsPayload, modelsError)
      : HTTPC_ERROR_CONNECTION_REFUSED;
  parseLocalAiModels(modelsCode, modelsPayload,
                     tcpOk ? modelsError : tcpDetail);
  updateBootFromHealth();

  if (showScreen) {
    drawStartupDashboard(coreReady() ? "LocalAI ready" : "LocalAI needs attention",
                         coreReady()
                             ? (runtimeHealth.voiceHttpOk
                                    ? "Chat and speech recognition models are available."
                                    : "Chat is ready. Voice remains optional until an STT model is available.")
                             : serviceStatus,
                         95, false);
    animateStartupFor(180);
  }

  Serial.println("--- LocalAI diagnostics ---");
#ifdef CROWPANEL_ENABLE_PRIVATE_SERIAL_DIAGNOSTICS
  Serial.println("SSID: " + settings.wifiSsid);
  Serial.println("Panel IP: " + WiFi.localIP().toString());
  Serial.println("LocalAI URL: " + localAiUrl("/v1/models"));
#endif
  Serial.println("RSSI: " + String(WiFi.RSSI()) + " dBm");
  Serial.println("LocalAI TCP: " + tcpDetail);
  Serial.println("LocalAI models: " + httpStatusText(modelsCode));
  if (modelsError.length() > 0) {
    Serial.println("LocalAI HTTP detail: " + modelsError);
  }
#ifdef CROWPANEL_ENABLE_PRIVATE_SERIAL_DIAGNOSTICS
  if (modelsPayload.length() > 0) {
    Serial.println("LocalAI payload preview: " + trimToWidth(modelsPayload, 180));
  }
#endif
  Serial.println("Chat model listed: " +
                 String(runtimeHealth.chatModelReady ? "yes" : "no"));
  Serial.println("STT model listed: " +
                 String(runtimeHealth.voiceHttpOk ? "yes" : "no"));
  Serial.println("TTS model listed: " +
                 String(runtimeHealth.voiceTtsOk ? "yes" : "no"));
  Serial.println("---------------------------");

  if (showScreen) {
    drawStartupDashboard(coreReady() ? "Ready" : "Ready with warnings",
                         serviceStatus, 100, coreReady());
  }
}

static void runHealthCheck() {
  showBlockingStatus("Network diagnostics", "Testing Wi-Fi, LocalAI and the configured models.");
  checkLocalServices(false);
  showBlockingStatus(coreReady() ? "Ready" : "Check settings", serviceStatus);
  delay(5200);
  currentScreen = Screen::Settings;
  needsRedraw = true;
}

static void submitPrompt(const String& prompt) {
  String cleanPrompt = prompt;
  cleanPrompt.trim();
  if (cleanPrompt.length() == 0) {
    return;
  }

  lastQuestion = cleanPrompt;
  lastAnswer = "";
  currentScreen = Screen::Home;
  drawHome();

  showBlockingStatus("Thinking locally", trimToWidth(cleanPrompt, 160));

  String answer;
  String error;
  int chatHttpCode = 0;
  if (localAiGenerate(cleanPrompt, answer, error, chatHttpCode)) {
    lastAnswer = answer;
    runtimeHealth.wifiChecked = true;
    runtimeHealth.wifiOk = true;
    runtimeHealth.localAiChecked = true;
    runtimeHealth.localAiHttpOk = true;
    runtimeHealth.chatModelReady = true;
    runtimeHealth.chatRequestFailed = false;
    runtimeHealth.localAiDetail = "chat generated OK";
    updateServiceStatusFromHealth();
    drawHome();

    if (settings.ttsEnabled) {
      showBlockingStatus("Speaking locally", "Playing the answer through the I2S speaker output.");
      String ttsError;
      if (!speakText(answer, ttsError)) {
        runtimeHealth.voiceTtsChecked = true;
        runtimeHealth.voiceTtsOk = false;
        runtimeHealth.voiceDetail = runtimeHealth.voiceHttpOk
            ? "STT ready, TTS unavailable"
            : "speech service optional";
        updateServiceStatusFromHealth();
        serviceStatus = "Text answer is ready. Spoken playback is unavailable: " + trimToWidth(ttsError, 72);
      } else {
        runtimeHealth.voiceTtsChecked = true;
        runtimeHealth.voiceTtsOk = true;
        if (runtimeHealth.voiceHttpOk) runtimeHealth.voiceDetail = "STT and TTS ready";
        updateServiceStatusFromHealth();
        serviceStatus = "Local spoken playback finished";
      }
      drawHome();
    }
  } else {
    lastAnswer = "Error: " + error;
    runtimeHealth.chatRequestFailed = true;
    runtimeHealth.wifiChecked = true;
    runtimeHealth.wifiOk = WiFi.status() == WL_CONNECTED;
    if (!runtimeHealth.wifiOk) {
      runtimeHealth.wifiDetail = "not connected";
      runtimeHealth.localAiChecked = true;
      runtimeHealth.localAiHttpOk = false;
    } else if (chatHttpCode > 0) {
      // Even an HTTP error or a reasoning-only completion proves that the
      // server responded. Do not turn the API offline or invalidate STT.
      runtimeHealth.localAiChecked = true;
      runtimeHealth.localAiHttpOk = true;
    } else if (chatHttpCode < 0) {
      // A model can time out while the shared API remains reachable.
      // Independently check the model-list endpoint before declaring offline.
      String payload;
      String healthError;
      const int code = localAiGetCode(localAiUrl("/v1/models"),
                                       HEALTH_LOCALAI_TIMEOUT_MS, payload, healthError);
      parseLocalAiModels(code, payload, healthError);
    } else if (settings.aiHost.length() == 0) {
      runtimeHealth.localAiChecked = true;
      runtimeHealth.localAiHttpOk = false;
    }
    runtimeHealth.localAiDetail = "chat request failed";
    updateServiceStatusFromHealth();
    serviceStatus = "AI request failed: " + trimToWidth(error, 80);
    drawHome();
  }
}

static void submitVoicePrompt() {
  if (!ensureVoiceServiceReady(true)) {
    return;
  }

  showBlockingStatus("Recording locally",
                     "The microphone will warm up first. Speak after the tone; recording lasts " +
                         String(VOICE_RECORD_SECONDS) + " seconds.");

  AudioBuffer audio;
  String error;
  if (!recordWav(audio, error)) {
    lastQuestion = "Voice input";
    lastAnswer = "Recording error: " + error;
    serviceStatus = "Microphone recording failed";
    currentScreen = Screen::Home;
    needsRedraw = true;
    return;
  }

  boardBeep(true);
  delay(70);
  boardBeep(false);
  showBlockingStatus("Transcribing locally", "Sending the WAV to LocalAI for transcription. " + audioStatsText(lastAudioStats));

  String transcript;
  bool sttServiceReachable = false;
  if (!speechToText(audio, transcript, error, sttServiceReachable)) {
    audio.release();
    lastQuestion = "Voice input";
    lastAnswer = "Speech-to-text error: " + error;
    runtimeHealth.voiceChecked = true;
    runtimeHealth.voiceHttpOk = sttServiceReachable;
    runtimeHealth.voiceDetail = sttServiceReachable
        ? "STT ready, no speech detected"
        : "STT request failed";
    updateServiceStatusFromHealth();
    serviceStatus = sttServiceReachable
        ? "LocalAI STT is reachable, but this recording was not recognized."
        : "STT failed: " + trimToWidth(error, 80);
    currentScreen = Screen::Home;
    needsRedraw = true;
    return;
  }
  audio.release();
  // A successful transcription is also evidence that the shared API is online.
  runtimeHealth.wifiChecked = true;
  runtimeHealth.wifiOk = true;
  runtimeHealth.localAiChecked = true;
  runtimeHealth.localAiHttpOk = true;
  runtimeHealth.voiceChecked = true;
  runtimeHealth.voiceHttpOk = true;
  runtimeHealth.voiceDetail = runtimeHealth.voiceTtsOk
      ? "STT and TTS ready"
      : "STT ready, TTS optional";
  updateServiceStatusFromHealth();

  submitPrompt(transcript);
}

static void acceptKeyboard() {
  if (keyboardTarget != KeyboardTarget::WifiPassword &&
      keyboardTarget != KeyboardTarget::ApiKey) {
    keyboardValue.trim();
  }
  if (keyboardTarget == KeyboardTarget::Prompt) {
    const String prompt = keyboardValue;
    keyboardClear();
    currentScreen = Screen::Home;
    needsRedraw = true;
    submitPrompt(prompt);
    return;
  }

  const bool allowsEmptyValue =
      keyboardTarget == KeyboardTarget::WifiPassword ||
      keyboardTarget == KeyboardTarget::ApiKey ||
      keyboardTarget == KeyboardTarget::SttModel ||
      keyboardTarget == KeyboardTarget::TtsModel ||
      keyboardTarget == KeyboardTarget::TtsVoice;
  if (keyboardValue.length() == 0 && !allowsEmptyValue) {
    currentScreen = Screen::Settings;
    needsRedraw = true;
    return;
  }

  const bool wifiChanged = keyboardTarget == KeyboardTarget::WifiSsid ||
                           keyboardTarget == KeyboardTarget::WifiPassword;
  switch (keyboardTarget) {
    case KeyboardTarget::WifiSsid:
      settings.wifiSsid = keyboardValue;
      break;
    case KeyboardTarget::WifiPassword:
      settings.wifiPassword = keyboardValue;
      break;
    case KeyboardTarget::Host:
      settings.aiHost = keyboardValue;
      break;
    case KeyboardTarget::LocalAiPort: {
      const long value = keyboardValue.toInt();
      if (value > 0 && value < 65536) {
        settings.localAiPort = static_cast<uint16_t>(value);
      }
      break;
    }
    case KeyboardTarget::ApiKey:
      settings.apiKey = keyboardValue;
      break;
    case KeyboardTarget::ChatModel:
      settings.chatModel = keyboardValue;
      break;
    case KeyboardTarget::SttModel:
      settings.sttModel = keyboardValue;
      break;
    case KeyboardTarget::TtsModel:
      settings.ttsModel = keyboardValue;
      break;
    case KeyboardTarget::TtsVoice:
      settings.ttsVoice = keyboardValue;
      break;
    case KeyboardTarget::Prompt:
      break;
  }

  saveSettings();
  keyboardClear();
  keyboardShowPassword = false;
  if (wifiChanged) {
    runtimeHealth.wifiChecked = false;
    runtimeHealth.wifiOk = false;
    runtimeHealth.wifiDetail = "tap Reconnect";
  }
  runtimeHealth.localAiChecked = false;
  runtimeHealth.localAiHttpOk = false;
  runtimeHealth.modelsListed = false;
  runtimeHealth.chatModelReady = false;
  runtimeHealth.chatRequestFailed = false;
  runtimeHealth.localAiDetail = "run Health";
  runtimeHealth.voiceChecked = false;
  runtimeHealth.voiceHttpOk = false;
  runtimeHealth.voiceTtsChecked = false;
  runtimeHealth.voiceTtsOk = false;
  runtimeHealth.voiceDetail = "run Health";
  updateServiceStatusFromHealth();
  serviceStatus = wifiChanged
      ? "Wi-Fi credentials saved locally. Tap Reconnect to apply them."
      : "Settings saved locally. Run Health to test the new configuration.";
  currentScreen = Screen::Settings;
  needsRedraw = true;
}

static void connectWiFi();

static void handleKeyboardTouch(uint16_t x, uint16_t y) {
  if (inRect(x, y, KEYBOARD_LEFT_X, 79, KEYBOARD_ARROW_W, 36)) {
    keyboardCaret = keyboardPrevious(keyboardCaret);
    redrawKeyboardInputField();
    return;
  }
  if (inRect(x, y, KEYBOARD_RIGHT_X, 79, KEYBOARD_ARROW_W, 36)) {
    keyboardCaret = keyboardNext(keyboardCaret);
    redrawKeyboardInputField();
    return;
  }
  if (inRect(x, y, 18, 70, KEYBOARD_LEFT_X - 18, 54)) {
    keyboardPlaceCaret(x);
    redrawKeyboardInputField();
    return;
  }
  const int rowY[] = {140, 188, 236, 284};
  for (uint8_t r = 0; r < 4; ++r) {
    const String row = keyboardRow(r);
    if (row.length() == 0) continue;
    const uint8_t keys = row.length();
    const int gap = 5;
    const int keyW = (SCREEN_WIDTH - 40 - gap * (keys - 1)) / keys;
    const int x0 = 20 + (SCREEN_WIDTH - 40 - (keyW * keys + gap * (keys - 1))) / 2;
    for (uint8_t i = 0; i < keys; ++i) {
      const int keyX = x0 + i * (keyW + gap);
      if (inRect(x, y, keyX, rowY[r], keyW, 40)) {
        keyboardInsert(row[i]);
        redrawKeyboardInputField();
        return;
      }
    }
  }

  if (!isNumericTarget() && inRect(x, y, 20, 342, 150, 44)) {
    keyboardShift = !keyboardShift;
    keyboardSymbols = false;
    redrawKeyboardKeyPanel();
  } else if (!isNumericTarget() && inRect(x, y, 182, 342, 150, 44)) {
    keyboardSymbols = !keyboardSymbols;
    redrawKeyboardKeyPanel();
  } else if (!isNumericTarget() && inRect(x, y, 344, 342, 150, 44)) {
    if (isPasswordTarget()) {
      keyboardShowPassword = !keyboardShowPassword;
      redrawKeyboardInputAndKeys();
    } else {
      keyboardClear();
      redrawKeyboardInputField();
    }
  } else if (!isNumericTarget() && inRect(x, y, 506, 342, 274, 44)) {
    keyboardInsert(' ');
    redrawKeyboardInputField();
  } else if (inRect(x, y, 20, 408, 230, 52)) {
    keyboardEraseBeforeCaret();
    redrawKeyboardInputField();
  } else if (inRect(x, y, 262, 408, 150, 52)) {
    keyboardClear();
    keyboardShowPassword = false;
    currentScreen = keyboardTarget == KeyboardTarget::Prompt ? Screen::Home : Screen::Settings;
    needsRedraw = true;
  } else if (inRect(x, y, 424, 408, 150, 52)) {
    keyboardClear();
    redrawKeyboardInputField();
  } else if (inRect(x, y, 586, 408, 194, 52)) {
    acceptKeyboard();
  }
}

static void handleHomeTouch(uint16_t x, uint16_t y) {
  if (inRect(x, y, 14, 410, 140, 54)) {
    openKeyboard(KeyboardTarget::Prompt, "Type a question", "");
  } else if (inRect(x, y, 168, 410, 140, 54)) {
    submitVoicePrompt();
  } else if (inRect(x, y, 322, 410, 140, 54)) {
    currentScreen = Screen::QuickPrompts;
    needsRedraw = true;
  } else if (inRect(x, y, 476, 410, 140, 54)) {
    currentScreen = Screen::Settings;
    needsRedraw = true;
  } else if (inRect(x, y, 630, 410, 156, 54)) {
    settings.ttsEnabled = !settings.ttsEnabled;
    saveSettings();
    serviceStatus = settings.ttsEnabled ? "TTS enabled" : "TTS disabled";
    redrawHomeTtsButton();
  }
}

static void handleSettingsTouch(uint16_t x, uint16_t y) {
  if (inRect(x, y, SETTINGS_TAB_X[0], SETTINGS_TAB_Y, SETTINGS_TAB_W, SETTINGS_TAB_H)) {
    if (settingsSection != SettingsSection::Wifi) {
      settingsSection = SettingsSection::Wifi;
      redrawSettingsWorkspace();
    }
    return;
  }
  if (inRect(x, y, SETTINGS_TAB_X[1], SETTINGS_TAB_Y, SETTINGS_TAB_W, SETTINGS_TAB_H)) {
    if (settingsSection != SettingsSection::Server) {
      settingsSection = SettingsSection::Server;
      redrawSettingsWorkspace();
    }
    return;
  }
  if (inRect(x, y, SETTINGS_TAB_X[2], SETTINGS_TAB_Y, SETTINGS_TAB_W, SETTINGS_TAB_H)) {
    if (settingsSection != SettingsSection::Models) {
      settingsSection = SettingsSection::Models;
      redrawSettingsWorkspace();
    }
    return;
  }
  if (inRect(x, y, SETTINGS_TAB_X[3], SETTINGS_TAB_Y, SETTINGS_TAB_W, SETTINGS_TAB_H)) {
    if (settingsSection != SettingsSection::Voice) {
      settingsSection = SettingsSection::Voice;
      redrawSettingsWorkspace();
    }
    return;
  }

  if (settingsSection == SettingsSection::Wifi) {
    if (inRect(x, y, 628, SETTINGS_ROW_Y[0], 140, 48)) {
      openKeyboard(KeyboardTarget::WifiSsid, "Wi-Fi network name", settings.wifiSsid);
      return;
    }
    if (inRect(x, y, 628, SETTINGS_ROW_Y[1], 140, 48)) {
      openKeyboard(KeyboardTarget::WifiPassword, "Wi-Fi password", settings.wifiPassword);
      return;
    }
    if (inRect(x, y, 628, SETTINGS_ROW_Y[2], 140, 48)) {
      connectWiFi();
      checkLocalServices(false);
      currentScreen = Screen::Settings;
      needsRedraw = true;
      return;
    }
  } else if (settingsSection == SettingsSection::Server) {
    if (inRect(x, y, 628, SETTINGS_ROW_Y[0], 140, 48)) {
      openKeyboard(KeyboardTarget::Host, "LocalAI host/IP", settings.aiHost);
      return;
    }
    if (inRect(x, y, 628, SETTINGS_ROW_Y[1], 140, 48)) {
      openKeyboard(KeyboardTarget::LocalAiPort, "LocalAI API port",
                   String(settings.localAiPort));
      return;
    }
    if (inRect(x, y, 628, SETTINGS_ROW_Y[2], 140, 48)) {
      openKeyboard(KeyboardTarget::ApiKey, "LocalAI API key", settings.apiKey);
      return;
    }
  } else if (settingsSection == SettingsSection::Models) {
    if (inRect(x, y, 628, SETTINGS_ROW_Y[0], 140, 48)) {
      openKeyboard(KeyboardTarget::ChatModel, "LocalAI chat model", settings.chatModel);
      return;
    }
    if (inRect(x, y, 628, SETTINGS_ROW_Y[1], 140, 48)) {
      openKeyboard(KeyboardTarget::SttModel, "LocalAI STT model", settings.sttModel);
      return;
    }
    if (inRect(x, y, 628, SETTINGS_ROW_Y[2], 140, 48)) {
      openKeyboard(KeyboardTarget::TtsModel, "LocalAI TTS model", settings.ttsModel);
      return;
    }
  } else {
    if (inRect(x, y, 628, SETTINGS_ROW_Y[0], 140, 48)) {
      openKeyboard(KeyboardTarget::TtsVoice, "TTS voice (optional)", settings.ttsVoice);
      return;
    }
    if (inRect(x, y, 218, SETTINGS_ROW_Y[1], 550, 48)) {
      const int16_t segment = (x - 218) / (550 / 3);
      if (segment <= 0) settings.responseLanguage = "English";
      else if (segment == 1) settings.responseLanguage = "Polish";
      else settings.responseLanguage = "Auto";
      saveSettings();
      serviceStatus = "Reply language set to " + settings.responseLanguage + ".";
      redrawLanguageChoice();
      return;
    }
    if (inRect(x, y, 218, SETTINGS_ROW_Y[2], 550, 48)) {
      settings.ttsEnabled = !settings.ttsEnabled;
      saveSettings();
      serviceStatus = settings.ttsEnabled
          ? "Spoken replies enabled"
          : "Spoken replies disabled";
      redrawSpokenReplyChoice();
      return;
    }
  }

  if (inRect(x, y, 20, 430, 238, 42)) {
    runHealthCheck();
  } else if (inRect(x, y, 281, 430, 238, 42)) {
    currentScreen = Screen::About;
    needsRedraw = true;
  } else if (inRect(x, y, 542, 430, 238, 42)) {
    currentScreen = Screen::Home;
    needsRedraw = true;
  }
}

static void handleQuickTouch(uint16_t x, uint16_t y) {
  if (inRect(x, y, 30, 106, 350, 62)) {
    submitPrompt("Tell me one short, clean, funny joke. Keep it under 60 words.");
  } else if (inRect(x, y, 420, 106, 350, 62)) {
    submitPrompt("Give me one practical productivity tip for the next 30 minutes at my desk.");
  } else if (inRect(x, y, 30, 190, 350, 62)) {
    submitPrompt("Explain what an ESP32-S3 is in simple terms, in under 100 words.");
  } else if (inRect(x, y, 420, 190, 350, 62)) {
    submitPrompt("Suggest one useful local-first smart desk feature for this touchscreen AI assistant.");
  } else if (inRect(x, y, 30, 274, 350, 62)) {
    submitPrompt("Give me a short checklist for debugging an ESP32 Wi-Fi HTTP issue.");
  } else if (inRect(x, y, 420, 274, 350, 62)) {
    submitPrompt("Summarize the privacy and reliability benefits of running an AI assistant fully on a local network.");
  } else if (inRect(x, y, 590, 402, 178, 54)) {
    currentScreen = Screen::Home;
    needsRedraw = true;
  }
}

static void handleAboutTouch(uint16_t x, uint16_t y) {
  if (inRect(x, y, 590, 402, 178, 54)) {
    currentScreen = Screen::Settings;
    needsRedraw = true;
  }
}

static void handleTouch(uint16_t x, uint16_t y) {
  switch (currentScreen) {
    case Screen::Home:
      handleHomeTouch(x, y);
      break;
    case Screen::Settings:
      handleSettingsTouch(x, y);
      break;
    case Screen::Keyboard:
      handleKeyboardTouch(x, y);
      break;
    case Screen::QuickPrompts:
      handleQuickTouch(x, y);
      break;
    case Screen::About:
      handleAboutTouch(x, y);
      break;
  }
}

static void connectWiFi() {
  resetStartupRenderCache();
  WiFi.mode(WIFI_STA);
  WiFi.setSleep(false);
  WiFi.disconnect(false, false);
  delay(120);
  runtimeHealth.wifiChecked = true;

  if (settings.wifiSsid.length() == 0 || settings.wifiSsid == "YOUR_WIFI_NAME") {
    runtimeHealth.wifiOk = false;
    runtimeHealth.wifiDetail = "network not configured";
    updateServiceStatusFromHealth();
    serviceStatus = "Open Settings > Wi-Fi and enter the Wi-Fi name and password.";
    drawStartupDashboard("Wi-Fi not configured",
                         "Open Settings after startup to enter the private Wi-Fi network name and password.",
                         38, false);
    return;
  }

  runtimeHealth.wifiOk = false;
  runtimeHealth.wifiDetail = "connecting";
  bootWifiState = ServiceState::Checking;
  bootWifiDetail = "connecting";
  drawStartupDashboard("Connecting to Wi-Fi",
                       "Joining the saved local network. The network name and addresses remain hidden here.",
                       44, false);
  WiFi.begin(settings.wifiSsid.c_str(), settings.wifiPassword.c_str());

  const uint32_t startedAt = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - startedAt < 25000) {
    delay(95);
    Serial.print('.');

    // Keep the complete 800x480 startup frame static while the radio connects.
    // Only the small 512x34 activity lane is transferred during this wait;
    // repeated full-frame copies were the largest source of visible shaking.
    presentStartupFxFrame();
  }

  if (WiFi.status() == WL_CONNECTED) {
    runtimeHealth.wifiOk = true;
    runtimeHealth.wifiDetail = WiFi.localIP().toString() + " RSSI " + String(WiFi.RSSI()) + " dBm";
    updateServiceStatusFromHealth();
    serviceStatus = "Private Wi-Fi connection established.";

    Serial.println();
    Serial.println("Wi-Fi connected");
#ifdef CROWPANEL_ENABLE_PRIVATE_SERIAL_DIAGNOSTICS
    Serial.println("SSID: " + settings.wifiSsid);
#endif
#ifdef CROWPANEL_ENABLE_PRIVATE_SERIAL_DIAGNOSTICS
    Serial.println("Panel IP: " + WiFi.localIP().toString());
#endif
#ifdef CROWPANEL_ENABLE_PRIVATE_SERIAL_DIAGNOSTICS
    Serial.println("Gateway: " + WiFi.gatewayIP().toString());
#endif
#ifdef CROWPANEL_ENABLE_PRIVATE_SERIAL_DIAGNOSTICS
    Serial.println("Subnet: " + WiFi.subnetMask().toString());
#endif
    Serial.println("RSSI: " + String(WiFi.RSSI()) + " dBm");

    drawStartupDashboard("Private network connected",
                         "The local network is ready. Service addresses are available only in Settings.",
                         70, false);
    animateStartupFor(260);
  } else {
    runtimeHealth.wifiOk = false;
    runtimeHealth.wifiDetail = "connection failed";
    updateServiceStatusFromHealth();
    serviceStatus = "Wi-Fi connection failed. Review Settings > Wi-Fi.";
    drawStartupDashboard("Wi-Fi connection failed",
                         "The interface can start. Open Settings > Wi-Fi to edit credentials and reconnect.",
                         70, false);
  }
}

static void printBootInfo() {
  Serial.println();
  Serial.println("=== Local Desk AI Assistant boot ===");
  Serial.printf("CPU frequency: %u MHz\n", getCpuFrequencyMhz());
  Serial.printf("Flash size: %u bytes\n", static_cast<unsigned>(ESP.getFlashChipSize()));
  Serial.printf("PSRAM detected: %s\n", psramFound() ? "yes" : "no");
  Serial.printf("PSRAM size: %u bytes\n", static_cast<unsigned>(ESP.getPsramSize()));
  Serial.printf("Free heap: %u bytes\n", static_cast<unsigned>(ESP.getFreeHeap()));
}

static void scanBoardI2C(const char* phase) {
  Serial.printf("I2C scan (%s): MCU 0x30=%s, GT911 0x5D=%s, GT911 0x14=%s\n",
                phase,
                boardProbeI2CAddress(BOARD_MCU_I2C_ADDR) ? "yes" : "no",
                boardProbeI2CAddress(TOUCH_GT911_ADDR_PRIMARY) ? "yes" : "no",
                boardProbeI2CAddress(TOUCH_GT911_ADDR_SECONDARY) ? "yes" : "no");
}

static void drawBootMessage(const String& detail) {
  drawStartupDashboard("Display initialized", detail, 24, false);
}

static void initializeDisplayHardware() {
  // Keep the hardware startup order and proven RGB timing unchanged.
  boardI2CBegin();
  delay(100);

#ifdef CROWPANEL_ENABLE_I2C_SCAN
  scanBoardI2C("before display init");
#endif

  Serial.println("Applying known-working V1.2-compatible backlight sequence...");
  boardForceBacklightOn();
  Serial.println("Backlight command 0x10 sent five times.");

  boardResetTouch();
  Serial.println("GT911 reset waveform applied.");

  Serial.println("Initializing RGB display with original repository timings...");
  panel.init();
  panel.setRotation(0);
  panel.setTextDatum(TL_DATUM);
  panel.setTextWrap(false);
  panel.fillScreen(COLOR_BG);

  Serial.println("Using baseline-cost renderer (v0.3.0 drawing model, modern flat UI)...");
  gfx.setRotation(0);
  gfx.setTextDatum(TL_DATUM);
  gfx.setTextWrap(false);
  useUiFont(UiFont::Body);
  gfx.fillScreen(COLOR_BG);

  drawBootMessage("Display baseline loaded. Starting local service checks.");
  Serial.println("Display initialization sequence finished.");
}

void setup() {
  Serial.begin(115200);
  delay(500);
  printBootInfo();

  initializeDisplayHardware();
  loadSettings();

  drawStartupDashboard("Starting",
                       "Loading private configuration and preparing the touch interface.",
                       30, false);
  animateStartupFor(420);
  connectWiFi();
  checkLocalServices(true);
  animateStartupFor(1050);

  currentScreen = Screen::Home;
  needsRedraw = true;
}

void loop() {
  if (needsRedraw) {
    redraw();
  }

  uint16_t x = 0;
  uint16_t y = 0;
  const bool down = panel.getTouch(&x, &y);
  const uint32_t now = millis();
  if (down && !touchWasDown && now - lastTouchMs > TOUCH_DEBOUNCE_MS) {
    lastTouchMs = now;
    handleTouch(x, y);
  }
  touchWasDown = down;

  delay(25);
}
