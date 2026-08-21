#include <Arduino.h>
#include <Wire.h>
#include "BoardConfig.h"
#include "CrowPanelDisplay.h"

static CrowPanelDisplay gfx;
static uint32_t lastUpdate = 0;
static bool markerState = false;

static void initializeKnownWorkingDisplayPath() {
  // This order intentionally matches AIassistant_CrowPanel_ESP32_Advance.ino
  // from the known-working repository.
  Wire.begin(PIN_I2C_SDA, PIN_I2C_SCL);
  delay(100);

  for (uint8_t i = 0; i < 5; ++i) {
    Wire.beginTransmission(BOARD_MCU_I2C_ADDR);
    Wire.write(0x10);
    const uint8_t error = Wire.endTransmission();
    Serial.printf("Backlight command %u result: %u\n", i + 1, error);
    delay(100);
  }

  pinMode(PIN_GT911_RST, OUTPUT);
  digitalWrite(PIN_GT911_RST, LOW);
  delay(20);
  digitalWrite(PIN_GT911_RST, HIGH);
  delay(100);
  pinMode(PIN_GT911_RST, INPUT);

  gfx.init();
  gfx.setRotation(0);
  gfx.fillScreen(TFT_BLACK);
}

static void drawTestPattern() {
  gfx.startWrite();
  gfx.fillScreen(TFT_BLACK);
  gfx.fillRect(0, 0, 200, 100, TFT_RED);
  gfx.fillRect(200, 0, 200, 100, TFT_GREEN);
  gfx.fillRect(400, 0, 200, 100, TFT_BLUE);
  gfx.fillRect(600, 0, 200, 100, TFT_WHITE);

  gfx.setTextColor(TFT_WHITE, TFT_BLACK);
  gfx.setTextSize(3);
  gfx.setCursor(110, 175);
  gfx.print("DISPLAY BASELINE OK");
  gfx.setTextSize(2);
  gfx.setCursor(110, 230);
  gfx.print("16 MHz | H 40/48/13 | V 1/31/13");
  gfx.setCursor(110, 270);
  gfx.print("Backlight: 0x10 x5 | GT911 reset restored");
  gfx.setCursor(110, 325);
  gfx.print("Touch the screen to test GT911.");
  gfx.setCursor(110, 370);
  gfx.print("Touch: waiting");
  gfx.endWrite();
}

void setup() {
  Serial.begin(115200);
  delay(500);
  Serial.println();
  Serial.println("=== Local Desk AI display smoke test v0.5.7 ===");
  Serial.printf("PSRAM detected: %s\n", psramFound() ? "yes" : "no");

  initializeKnownWorkingDisplayPath();
  drawTestPattern();
  Serial.println("Display test pattern drawn.");
}

void loop() {
  uint16_t x = 0;
  uint16_t y = 0;
  if (gfx.getTouch(&x, &y)) {
    Serial.printf("Touch: x=%u y=%u\n", x, y);
    gfx.fillRect(100, 360, 500, 34, TFT_BLACK);
    gfx.setTextColor(TFT_CYAN, TFT_BLACK);
    gfx.setTextSize(2);
    gfx.setCursor(110, 370);
    gfx.printf("Touch: x=%u y=%u", x, y);
    delay(120);
  }

  if (millis() - lastUpdate >= 1000) {
    lastUpdate = millis();
    markerState = !markerState;
    gfx.fillCircle(760, 440, 12, markerState ? TFT_YELLOW : TFT_DARKGREY);
    Serial.println("Heartbeat");
  }

  delay(20);
}
