#include <Arduino.h>
#include <TFT_eSPI.h>

#define WQM_VERSION "1.0.0"

// --- WQM Modules ---
#include "theme.h"
#include "touch_driver.h"
#include "sd_manager.h"
#include "camera_driver.h"
#include "ui_system.h"
#include "screens/home_screen.h"
#include "screens/test_screen.h"
#include "screens/results_screen.h"
#include "screens/settings_screen.h"
#include "ota_manager.h"
#include "wifi_manager.h"

// ============================================================
//  WQM - Water Quality Monitor
//  Interactive OS for ESP32-S3 + 3.5" ILI9488 TFT (Portrait)
// ============================================================

TFT_eSPI tft = TFT_eSPI();
TouchDriver touch;
SDManager sdCard;
CameraDriver camera;

ScreenManager screenMgr;
HomeScreen homeScreen;
TestScreen testScreen;
ResultsScreen resultsScreen;
SettingsScreen settingsScreen;
OTAManager otaManager;
WifiManager wifiMgr;

// --- Boot Animation (Portrait) ---
void drawBootScreen() {
  tft.fillScreen(Theme::BG_DARK);

  int cx = Theme::SCREEN_W / 2;   // 160
  int cy = Theme::SCREEN_H / 2 - 40;  // Higher center for portrait

  // Animated concentric rings
  for (int r = 50; r > 8; r -= 6) {
    uint16_t color = Theme::rgb(0, 80 + (50 - r) * 3, 180 + (50 - r) * 1);
    tft.drawCircle(cx, cy, r, color);
    delay(30);
  }

  // Logo
  tft.setTextDatum(MC_DATUM);
  tft.setTextColor(Theme::ACCENT_BLUE, Theme::BG_DARK);
  tft.drawString("WQM", cx, cy - 6, 4);

  tft.setTextColor(Theme::TEXT_SECONDARY, Theme::BG_DARK);
  tft.drawString("Water Quality", cx, cy + 22, 2);
  tft.drawString("Monitor", cx, cy + 40, 2);

  tft.setTextColor(Theme::TEXT_DISABLED, Theme::BG_DARK);
  tft.drawString(WQM_VERSION, cx, cy + 60, 1);

  // Progress bar
  int barW = 180;
  int barX = cx - barW / 2;
  int barY = cy + 84;

  for (int i = 0; i <= 100; i += 5) {
    Theme::drawProgressBar(tft, barX, barY, barW, 6, i / 100.0f, Theme::ACCENT_BLUE);
    delay(15);
  }

  // Status messages
  tft.setTextDatum(TC_DATUM);
  tft.setTextColor(Theme::TEXT_DISABLED, Theme::BG_DARK);

  tft.drawString("Initializing display...", cx, barY + 18, 1);
  delay(200);

  tft.fillRect(cx - 90, barY + 14, 180, 14, Theme::BG_DARK);
  tft.drawString("Checking SD card...", cx, barY + 18, 1);
  delay(200);

  tft.fillRect(cx - 90, barY + 14, 180, 14, Theme::BG_DARK);
  if (sdCard.mounted) {
    tft.setTextColor(Theme::ACCENT_GREEN, Theme::BG_DARK);
    tft.drawString("SD Card OK", cx, barY + 18, 1);
  } else {
    tft.setTextColor(Theme::ACCENT_ORANGE, Theme::BG_DARK);
    tft.drawString("SD Card not found", cx, barY + 18, 1);
  }
  delay(400);

  tft.fillRect(cx - 90, barY + 14, 180, 14, Theme::BG_DARK);
  tft.setTextColor(Theme::ACCENT_BLUE, Theme::BG_DARK);
  tft.drawString("Init camera...", cx, barY + 18, 1);
  if (camera.begin()) {
    tft.fillRect(cx - 90, barY + 14, 180, 14, Theme::BG_DARK);
    tft.setTextColor(Theme::ACCENT_GREEN, Theme::BG_DARK);
    tft.drawString("Camera OK", cx, barY + 18, 1);
    Serial.println("[OK] Camera initialized");
  } else {
    tft.fillRect(cx - 90, barY + 14, 180, 14, Theme::BG_DARK);
    tft.setTextColor(Theme::ACCENT_ORANGE, Theme::BG_DARK);
    tft.drawString("Camera not found", cx, barY + 18, 1);
    Serial.println("[!!] Camera init failed");
  }
  delay(300);

  tft.fillRect(cx - 90, barY + 14, 180, 14, Theme::BG_DARK);
  tft.setTextColor(Theme::ACCENT_BLUE, Theme::BG_DARK);
  tft.drawString("Starting OS...", cx, barY + 18, 1);
  delay(300);
}

// ============================================================
//  SETUP
// ============================================================
void setup() {
  Serial.begin(115200);
  delay(500);
  Serial.printf("\n=== WQM v%s (Portrait Mode) ===\n", WQM_VERSION);

  // Validate firmware (cancel any pending OTA rollback)
  OTAManager::markBootValid();

  // Try auto-connect to saved WiFi
  wifiMgr.autoConnect();

  // Initialize Touch (bit-banged, no SPI conflict)
  touch.begin();
  Serial.println("[OK] Touch initialized");

  // Initialize TFT
  tft.init();
  tft.setRotation(0);  // PORTRAIT: 320x480
  tft.fillScreen(Theme::BG_DARK);
  Serial.println("[OK] TFT initialized (portrait 320x480)");

  // Initialize SD card (uses SoftSPI on its own pins - no bus conflict)
  Serial.println("[..] Initializing SD card...");
  if (sdCard.begin()) {
    Serial.println("[OK] SD card ready!");
  } else {
    Serial.println("[!!] SD card failed - continuing without it");
  }

  // Boot animation
  drawBootScreen();

  // Connect camera and touch to gallery and settings
  testScreen.setCameraDriver(&camera);
  testScreen.setTouchDriver(&touch);
  settingsScreen.setCameraDriver(&camera);
  settingsScreen.setTouchDriver(&touch);
  settingsScreen.setOTAManager(&otaManager);
  settingsScreen.setWifiManager(&wifiMgr);
  homeScreen.setWifiManager(&wifiMgr);
  homeScreen.setTouchDriver(&touch);

  // Register screens
  screenMgr.registerScreen(SCREEN_HOME, &homeScreen);
  screenMgr.registerScreen(SCREEN_TEST, &testScreen);
  screenMgr.registerScreen(SCREEN_RESULTS, &resultsScreen);
  screenMgr.registerScreen(SCREEN_SETTINGS, &settingsScreen);

  // Show home screen
  screenMgr.switchTo(SCREEN_HOME, tft, sdCard);
  Serial.println("[OK] UI ready - touch to navigate");
}

// ============================================================
//  MAIN LOOP
// ============================================================
void loop() {
  int tx, ty;

  if (touch.getTap(&tx, &ty, 200)) {
    Serial.printf("[Touch] x=%d y=%d\n", tx, ty);

    // When viewing fullscreen image, all touches go to test screen
    if (screenMgr.activeScreen() == SCREEN_TEST && testScreen.isViewingImage()) {
      testScreen.handleTouch(tft, sdCard, tx, ty);
      // After closing image, redraw the full UI
      if (!testScreen.isViewingImage()) {
        screenMgr.drawFull(tft, sdCard);
      }
    }
    // Handle HomeScreen quick action buttons
    else if (screenMgr.activeScreen() == SCREEN_HOME) {
      screenMgr.handleTouch(tft, sdCard, tx, ty);
      int nav = homeScreen.consumePendingNav();
      if (nav >= 0) {
        screenMgr.switchTo((ScreenID)nav, tft, sdCard);
      }
    } else {
      screenMgr.handleTouch(tft, sdCard, tx, ty);
    }
  }

  // Periodic updates (every 5s)
  static unsigned long lastUpdate = 0;
  if (millis() - lastUpdate > 5000) {
    lastUpdate = millis();
    screenMgr.update(tft, sdCard);
  }

  delay(10);
}