#pragma once
#include "ui_system.h"
#include "camera_driver.h"
#include "ota_manager.h"

// ============================================================
//  SETTINGS SCREEN - Device info, Touch test, Camera controls
// ============================================================

class SettingsScreen : public Screen {
public:
  void setCameraDriver(CameraDriver *cam) { _camera = cam; }
  void setOTAManager(OTAManager *ota) { _ota = ota; }
  void setWifiManager(WifiManager *w) { _wifi = w; }

  void draw(TFT_eSPI &tft, SDManager &sd) override {
    int mx = Theme::CARD_MARGIN;
    int y  = Theme::CONTENT_Y + 4;
    int cardW = Theme::SCREEN_W - mx * 2;

    // ---- Card 1: Device Info ----
    int c1H = 106;
    Theme::drawAccentCard(tft, mx, y, cardW, c1H, Theme::ACCENT_PURPLE);

    tft.setTextDatum(TL_DATUM);
    tft.setTextColor(Theme::ACCENT_PURPLE, Theme::BG_CARD);
    tft.drawString("DEVICE INFO", mx + 14, y + 6, 1);

    tft.setTextColor(Theme::TEXT_PRIMARY, Theme::BG_CARD);
    tft.drawString("ESP32-S3 N16R8", mx + 14, y + 22, 2);

    tft.setTextColor(Theme::TEXT_SECONDARY, Theme::BG_CARD);

    char chipStr[48], cpuStr[32], flashStr[32], psramStr[32];
    snprintf(chipStr,  sizeof(chipStr),  "Rev: %d   Cores: %d",
             (int)ESP.getChipRevision(), (int)ESP.getChipCores());
    snprintf(cpuStr,   sizeof(cpuStr),   "CPU: %dMHz", (int)ESP.getCpuFreqMHz());
    snprintf(flashStr, sizeof(flashStr), "Flash: %luKB",
             (unsigned long)(ESP.getFlashChipSize() / 1024));
    snprintf(psramStr, sizeof(psramStr), "PSRAM: %luKB",
             (unsigned long)(ESP.getPsramSize() / 1024));

    tft.drawString(chipStr,  mx + 14, y + 42, 1);
    tft.drawString(cpuStr,   mx + 14, y + 56, 1);
    tft.drawString(flashStr, mx + 14, y + 70, 1);
    tft.drawString(psramStr, mx + 14, y + 84, 1);

    y += c1H + 6;

    // ---- Card 2: Memory Usage ----
    int c2H = 94;
    Theme::drawAccentCard(tft, mx, y, cardW, c2H, Theme::ACCENT_TEAL);

    tft.setTextDatum(TL_DATUM);
    tft.setTextColor(Theme::ACCENT_TEAL, Theme::BG_CARD);
    tft.drawString("MEMORY USAGE", mx + 14, y + 6, 1);

    uint32_t totalHeap = ESP.getHeapSize();
    uint32_t freeHeap  = ESP.getFreeHeap();
    float heapUsed = 1.0f - ((float)freeHeap / (float)totalHeap);

    tft.setTextColor(Theme::TEXT_SECONDARY, Theme::BG_CARD);
    tft.drawString("Heap:", mx + 14, y + 22, 1);
    Theme::drawProgressBar(tft, mx + 14, y + 34, cardW - 28, 8, heapUsed, Theme::ACCENT_TEAL);

    char heapStr[40];
    snprintf(heapStr, sizeof(heapStr), "%luKB / %luKB",
             (unsigned long)((totalHeap - freeHeap) / 1024),
             (unsigned long)(totalHeap / 1024));
    tft.drawString(heapStr, mx + 14, y + 46, 1);

    uint32_t totalPSRAM = ESP.getPsramSize();
    uint32_t freePSRAM  = ESP.getFreePsram();
    float psramUsed = totalPSRAM > 0 ? (1.0f - (float)freePSRAM / (float)totalPSRAM) : 0;

    tft.drawString("PSRAM:", mx + 14, y + 62, 1);
    Theme::drawProgressBar(tft, mx + 14, y + 74, cardW - 28, 8, psramUsed, Theme::ACCENT_BLUE);

    char psramUseStr[40];
    snprintf(psramUseStr, sizeof(psramUseStr), "%luKB / %luKB",
             (unsigned long)((totalPSRAM - freePSRAM) / 1024),
             (unsigned long)(totalPSRAM / 1024));
    tft.drawString(psramUseStr, mx + 14, y + 86, 1);

    y += c2H + 6;

    // ---- Card 3: Camera Stream ----
    int c3H = 48;
    Theme::drawAccentCard(tft, mx, y, cardW, c3H, Theme::ACCENT_GREEN);

    tft.setTextDatum(TL_DATUM);
    tft.setTextColor(Theme::ACCENT_GREEN, Theme::BG_CARD);
    tft.drawString("CAMERA", mx + 14, y + 6, 1);

    _streamBtnX = mx + 10;
    _streamBtnY = y + 22;
    _streamBtnW = 130;
    _streamBtnH = 22;

    bool camReady = _camera && _camera->initialized;
    Theme::drawButton(tft, _streamBtnX, _streamBtnY, _streamBtnW, _streamBtnH,
                      "Live Stream", Theme::ACCENT_GREEN, Theme::BG_DARK, camReady);

    if (!camReady) {
      tft.setTextDatum(ML_DATUM);
      tft.setTextColor(Theme::TEXT_DISABLED, Theme::BG_CARD);
      tft.drawString("No camera", mx + _streamBtnW + 20, _streamBtnY + 11, 1);
    }

    y += c3H + 6;

    // ---- Card 4: OTA Update ----
    int c4H = 48;
    Theme::drawAccentCard(tft, mx, y, cardW, c4H, Theme::ACCENT_ORANGE);

    tft.setTextDatum(TL_DATUM);
    tft.setTextColor(Theme::ACCENT_ORANGE, Theme::BG_CARD);
    tft.drawString("FIRMWARE", mx + 14, y + 6, 1);

    _otaBtnX = mx + 10;
    _otaBtnY = y + 22;
    _otaBtnW = 130;
    _otaBtnH = 22;
    Theme::drawButton(tft, _otaBtnX, _otaBtnY, _otaBtnW, _otaBtnH,
                      "OTA Update", Theme::ACCENT_ORANGE, Theme::BG_DARK, true);

    tft.setTextDatum(ML_DATUM);
    tft.setTextColor(Theme::TEXT_DISABLED, Theme::BG_CARD);
    tft.drawString("WiFi upload", mx + _otaBtnW + 20, _otaBtnY + 11, 1);

    y += c4H + 6;

    // ---- Card 5: SD Card Retry ----
    int c5H = 42;
    Theme::drawCard(tft, mx, y, cardW, c5H, Theme::BG_CARD);
    
    int retryBtnW = 120;
    Theme::drawButton(tft, mx + 10, y + 6, retryBtnW, 30, "Retry SD", Theme::ACCENT_GREEN);
    
    tft.setTextDatum(ML_DATUM);
    tft.setTextColor(Theme::TEXT_DISABLED, Theme::BG_CARD);
    tft.drawString("Re-detect SD card", mx + retryBtnW + 20, y + 21, 1);

    _retryBtnX = mx + 10;
    _retryBtnY = y + 6;
    _retryBtnW = retryBtnW;
    _retryBtnH = 30;

    y += c5H + 6;

    // ---- About ----
    tft.setTextDatum(TL_DATUM);
    tft.setTextColor(Theme::TEXT_DISABLED, Theme::BG_DARK);
    char verStr[48];
    snprintf(verStr, sizeof(verStr), "WQM v%s | Water Quality Monitor", WQM_VERSION);
    tft.drawString(verStr, mx + 4, y, 1);
    tft.drawString("ESP32-S3 N16R8 + OV3660 + ILI9488", mx + 4, y + 14, 1);
  }

  void handleTouch(TFT_eSPI &tft, SDManager &sd, int x, int y) override {
    // Camera Stream button
    if (_camera && _camera->initialized &&
        TouchDriver::inRect(x, y, _streamBtnX, _streamBtnY, _streamBtnW, _streamBtnH)) {
      _startStream(tft);
      draw(tft, sd);  // Redraw settings after stream ends
      return;
    }

    // OTA Update button
    if (_ota && TouchDriver::inRect(x, y, _otaBtnX, _otaBtnY, _otaBtnW, _otaBtnH)) {
      Serial.println("[Settings] Starting OTA update mode...");
      _ota->startOTA(tft, _touch, _wifi);
      draw(tft, sd);  // Redraw after OTA cancelled
      return;
    }

    // SD Retry button
    if (TouchDriver::inRect(x, y, _retryBtnX, _retryBtnY, _retryBtnW, _retryBtnH)) {
      Serial.println("[Settings] Retrying SD card...");
      sd.retry();
      draw(tft, sd);
    }
  }

private:
  CameraDriver *_camera = nullptr;
  OTAManager *_ota = nullptr;
  WifiManager *_wifi = nullptr;
  int _retryBtnX = 0, _retryBtnY = 0, _retryBtnW = 0, _retryBtnH = 0;
  int _streamBtnX = 0, _streamBtnY = 0, _streamBtnW = 0, _streamBtnH = 0;
  int _otaBtnX = 0, _otaBtnY = 0, _otaBtnW = 0, _otaBtnH = 0;
  TouchDriver *_touch = nullptr;

public:
  void setTouchDriver(TouchDriver *t) { _touch = t; }

private:
  void _startStream(TFT_eSPI &tft) {
    if (!_camera) return;

    // --- Resolution Picker Popup ---
    framesize_t selectedRes = FRAMESIZE_XGA;
    int popW = 260, popH = 310;
    int popX = (Theme::SCREEN_W - popW) / 2;
    int popY = (Theme::SCREEN_H - popH) / 2;
    int rowH = 26;
    int listY = popY + 36;

    auto drawPicker = [&]() {
      tft.fillRect(popX, popY, popW, popH, Theme::BG_CARD);
      tft.drawRect(popX, popY, popW, popH, Theme::ACCENT_GREEN);
      tft.setTextDatum(MC_DATUM);
      tft.setTextColor(Theme::ACCENT_GREEN, Theme::BG_CARD);
      tft.drawString("Stream Resolution", popX + popW/2, popY + 16, 2);

      for (int i = 0; i < STREAM_RES_COUNT; i++) {
        int ry = listY + i * rowH;
        uint16_t bg = (i % 2 == 0) ? Theme::BG_CARD : Theme::BG_CARD_ALT;
        tft.fillRect(popX + 4, ry, popW - 8, rowH - 2, bg);
        tft.setTextDatum(ML_DATUM);
        tft.setTextColor(Theme::TEXT_PRIMARY, bg);
        tft.drawString(STREAM_RESOLUTIONS[i].label, popX + 12, ry + rowH/2 - 1, 2);
      }

      int cbY = popY + popH - 32;
      tft.fillRoundRect(popX + popW/2 - 50, cbY, 100, 26, 4, Theme::ACCENT_RED);
      tft.setTextDatum(MC_DATUM);
      tft.setTextColor(Theme::TEXT_PRIMARY, Theme::ACCENT_RED);
      tft.drawString("Cancel", popX + popW/2, cbY + 13, 2);
    };

    drawPicker();

    bool picked = false;
    unsigned long startTime = millis();
    while (!picked && millis() - startTime < 60000) {
      int tx, ty;
      if (_touch && _touch->getTap(&tx, &ty, 200)) {
        int cbY = popY + popH - 32;
        if (TouchDriver::inRect(tx, ty, popX + popW/2 - 50, cbY, 100, 26)) return;
        for (int i = 0; i < STREAM_RES_COUNT; i++) {
          int ry = listY + i * rowH;
          if (TouchDriver::inRect(tx, ty, popX + 4, ry, popW - 8, rowH)) {
            selectedRes = STREAM_RESOLUTIONS[i].framesize;
            picked = true;
            break;
          }
        }
      }
      delay(30);
    }
    if (!picked) return;

    Serial.println("[Stream] Starting fullscreen portrait stream...");
    if (!_camera->switchToStream(selectedRes)) {
      Serial.println("[Stream] Failed to switch to stream mode");
      return;
    }

    tft.fillScreen(TFT_BLACK);
    uint16_t lineBuffer[320];

    unsigned long lastFpsTime = millis();
    int frameCount = 0;

    while (true) {
      camera_fb_t *fb = _camera->getStreamFrame();
      if (fb) {
        uint16_t *pixels = (uint16_t*)fb->buf;
        int fbW = fb->width;
        int fbH = fb->height;
        for (int dy = 0; dy < 480; dy++) {
          int sy = dy * fbH / 480;
          uint16_t *row = pixels + sy * fbW;
          for (int dx = 0; dx < 320; dx++) {
            lineBuffer[dx] = row[dx * fbW / 320];
          }
          tft.pushImage(0, dy, 320, 1, lineBuffer);
        }
        _camera->returnFrame(fb);
        frameCount++;
      }

      unsigned long now = millis();
      if (now - lastFpsTime >= 1000) {
        float fps = (float)frameCount * 1000.0f / (float)(now - lastFpsTime);
        frameCount = 0;
        lastFpsTime = now;
        tft.fillRect(0, 0, 70, 14, TFT_BLACK);
        tft.setTextDatum(TL_DATUM);
        tft.setTextColor(TFT_GREEN, TFT_BLACK);
        char fpsStr[16];
        snprintf(fpsStr, sizeof(fpsStr), "%.1f fps", fps);
        tft.drawString(fpsStr, 2, 2, 1);
      }

      if (_touch) {
        int tx, ty;
        if (_touch->getTouch(&tx, &ty)) {
          Serial.printf("[Stream] Stopped by touch at %d,%d\n", tx, ty);
          break;
        }
      }
      delay(1);
    }

    Serial.println("[Stream] Stopped, switching back to capture mode");
    _camera->switchToCapture();
  }
};
