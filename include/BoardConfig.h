#pragma once

#include <Arduino.h>
#include <Wire.h>

#define SCREEN_WIDTH 800
#define SCREEN_HEIGHT 480

// The repository version known to work identifies its startup path as
// CrowPanel 7-inch V1.2 and uses the V1.2 backlight command. Keep that proven
// hardware behavior as the default until the physical board revision is
// confirmed from its label.
#ifndef CROWPANEL_HW_REVISION
  #define CROWPANEL_HW_REVISION 12
#endif

#ifndef CROWPANEL_TOUCH_I2C_ADDR
  #define CROWPANEL_TOUCH_I2C_ADDR 0x5D
#endif

static constexpr int PIN_I2C_SDA = 15;
static constexpr int PIN_I2C_SCL = 16;
static constexpr uint8_t BOARD_MCU_I2C_ADDR = 0x30;
static constexpr uint8_t TOUCH_GT911_ADDR_PRIMARY = 0x5D;
static constexpr uint8_t TOUCH_GT911_ADDR_SECONDARY = 0x14;
static constexpr int PIN_GT911_RST = 1;

// I2S speaker output pins.
static constexpr int PIN_SPK_LRCLK = 6;
static constexpr int PIN_SPK_BCLK = 5;
static constexpr int PIN_SPK_DATA = 4;

// Microphone pins.
// V1.2 path: standard I2S MIC with SD=20, WS=2 and CLK=19.
// V1.3+ path: two-wire/PDM microphone with SD=20 and CLK=19.
static constexpr int PIN_MIC_DATA = 20;
static constexpr int PIN_MIC_WS = 2;
static constexpr int PIN_MIC_CLK = 19;

// Microphone mode can be selected independently from the display baseline.
// 0 = auto from hardware revision, 1 = standard I2S (SD/WS/CLK), 2 = two-wire PDM (SD/CLK).
#ifndef CROWPANEL_MIC_MODE
  #define CROWPANEL_MIC_MODE 0
#endif

#if CROWPANEL_MIC_MODE == 2
  static constexpr bool AUDIO_MIC_USES_PDM = true;
#elif CROWPANEL_MIC_MODE == 1
  static constexpr bool AUDIO_MIC_USES_PDM = false;
#elif CROWPANEL_HW_REVISION >= 13
  static constexpr bool AUDIO_MIC_USES_PDM = true;
#else
  static constexpr bool AUDIO_MIC_USES_PDM = false;
#endif

static constexpr uint32_t AUDIO_SAMPLE_RATE = 16000;
static constexpr uint16_t AUDIO_BITS_PER_SAMPLE = 16;
static constexpr uint16_t AUDIO_CHANNELS = 1;
static constexpr uint8_t VOICE_RECORD_SECONDS = 6;

inline void boardEarlyPinSetup() {
  // Intentionally empty. The known-working display sketch does not repurpose
  // GPIO19 before the LCD is initialized.
}

inline void boardI2CBegin() {
  // Match the working sketch exactly. Do not force 400 kHz here; the board
  // management MCU is initialized using Arduino Wire's default clock.
  Wire.begin(PIN_I2C_SDA, PIN_I2C_SCL);
}

inline bool boardProbeI2CAddress(uint8_t address) {
  Wire.beginTransmission(address);
  return Wire.endTransmission() == 0;
}

inline bool boardSendManagementCommand(uint8_t command) {
  Wire.beginTransmission(BOARD_MCU_I2C_ADDR);
  Wire.write(command);
  return Wire.endTransmission() == 0;
}

inline void boardWakeTouchController() {
#if CROWPANEL_HW_REVISION >= 13
  // Retained only for explicitly selected V1.3+ profiles. It is not sent on
  // the default V1.2-compatible boot path.
  boardSendManagementCommand(250);
#endif
}

inline void boardForceBacklightOn() {
#if CROWPANEL_HW_REVISION >= 13
  // V1.3+ board-management mapping: 0 means maximum brightness.
  boardSendManagementCommand(0);
  delay(100);
#else
  // Exact sequence from the known-working GitHub sketch: command 0x10 sent
  // five times. Do not follow it with command 0 on this hardware profile.
  for (uint8_t i = 0; i < 5; ++i) {
    boardSendManagementCommand(0x10);
    delay(100);
  }
#endif
}

inline void boardSetBacklight(uint8_t brightness) {
#if CROWPANEL_HW_REVISION >= 13
  const uint8_t command = (brightness == 0)
      ? 245
      : static_cast<uint8_t>(244 - map(brightness, 1, 255, 0, 244));
  boardSendManagementCommand(command);
#else
  const uint8_t command = (brightness == 0)
      ? 0x05
      : static_cast<uint8_t>(map(brightness, 1, 255, 0x06, 0x10));
  boardSendManagementCommand(command);
#endif
}

inline void boardBeep(bool enabled) {
#if CROWPANEL_HW_REVISION >= 13
  boardSendManagementCommand(enabled ? 246 : 247);
#else
  pinMode(8, OUTPUT);
  digitalWrite(8, enabled ? HIGH : LOW);
#endif
}

inline void boardResetTouch() {
  // Exact reset waveform from the known-working GitHub sketch.
  pinMode(PIN_GT911_RST, OUTPUT);
  digitalWrite(PIN_GT911_RST, LOW);
  delay(20);
  digitalWrite(PIN_GT911_RST, HIGH);
  delay(100);
  pinMode(PIN_GT911_RST, INPUT);
}
