#pragma once
#include "ui_system.h"
#include "wifi_manager.h"

// ============================================================
//  HOME SCREEN - Portrait Dashboard (320×~400 content area)
// ============================================================

class HomeScreen : public Screen {
public:
  void draw(TFT_eSPI &tft, SDManager &sd) override {
    int y = Theme::CONTENT_Y + 4;
    int mx = Theme::CARD_MARGIN;
    int cardW = Theme::SCREEN_W - mx * 2;  // ~308px

    // ---- Card 1: Welcome / Last Test ----
    int c1H = 72;
    Theme::drawAccentCard(tft, mx, y, cardW, c1H, Theme::ACCENT_BLUE);

    tft.setTextDatum(TL_DATUM);
    tft.setTextColor(Theme::TEXT_PRIMARY, Theme::BG_CARD);
    tft.drawString("Water Quality Monitor", mx + 14, y + 8, 2);

    tft.setTextColor(Theme::TEXT_SECONDARY, Theme::BG_CARD);
    tft.drawString("Last Test: No tests yet", mx + 14, y + 30, 2);
    tft.setTextColor(Theme::TEXT_DISABLED, Theme::BG_CARD);
    tft.drawString("Insert strip & tap 'Test' to begin", mx + 14, y + 52, 1);

    y += c1H + 6;

    // ---- Card 2: Device Status ----
    int c2H = 96;
    Theme::drawAccentCard(tft, mx, y, cardW, c2H, Theme::ACCENT_TEAL);

    tft.setTextDatum(TL_DATUM);
    tft.setTextColor(Theme::ACCENT_TEAL, Theme::BG_CARD);
    tft.drawString("DEVICE STATUS", mx + 14, y + 6, 1);

    tft.setTextColor(Theme::TEXT_PRIMARY, Theme::BG_CARD);
    tft.drawString("ESP32-S3 N16R8", mx + 14, y + 22, 2);

    tft.setTextColor(Theme::TEXT_SECONDARY, Theme::BG_CARD);

    uint32_t freeHeap = ESP.getFreeHeap() / 1024;
    uint32_t freePSRAM = ESP.getFreePsram() / 1024;
    uint32_t uptimeSec = millis() / 1000;

    char line1[48], line2[48], line3[48];
    snprintf(line1, sizeof(line1), "Heap: %luKB free", (unsigned long)freeHeap);
    snprintf(line2, sizeof(line2), "PSRAM: %luKB free", (unsigned long)freePSRAM);
    snprintf(line3, sizeof(line3), "Uptime: %lum %lus",
             (unsigned long)(uptimeSec / 60), (unsigned long)(uptimeSec % 60));

    tft.drawString(line1, mx + 14, y + 42, 1);
    tft.drawString(line2, mx + 14, y + 56, 1);
    tft.drawString(line3, mx + 14, y + 70, 1);

    // CPU freq on right side
    char cpuStr[24];
    snprintf(cpuStr, sizeof(cpuStr), "%dMHz", (int)ESP.getCpuFreqMHz());
    tft.setTextDatum(TR_DATUM);
    tft.setTextColor(Theme::ACCENT_TEAL, Theme::BG_CARD);
    tft.drawString(cpuStr, mx + cardW - 10, y + 22, 2);
    tft.setTextDatum(TL_DATUM);

    y += c2H + 6;

    // ---- Card 3: SD Card Status ----
    int c3H = 90;
    Theme::drawAccentCard(tft, mx, y, cardW, c3H,
                           sd.mounted ? Theme::ACCENT_GREEN : Theme::ACCENT_RED);

    tft.setTextDatum(TL_DATUM);
    tft.setTextColor(sd.mounted ? Theme::ACCENT_GREEN : Theme::ACCENT_RED, Theme::BG_CARD);
    tft.drawString("SD CARD", mx + 14, y + 6, 1);

    if (sd.mounted) {
      tft.setTextColor(Theme::TEXT_PRIMARY, Theme::BG_CARD);
      tft.drawString("Mounted", mx + 14, y + 22, 2);

      tft.setTextColor(Theme::TEXT_SECONDARY, Theme::BG_CARD);
      String totalStr = "Total: " + SDManager::formatBytes(sd.totalBytes);
      String usedStr  = "Used:  " + SDManager::formatBytes(sd.usedBytes);
      tft.drawString(totalStr.c_str(), mx + 14, y + 42, 1);
      tft.drawString(usedStr.c_str(), mx + 14, y + 56, 1);

      char filesStr[40];
      snprintf(filesStr, sizeof(filesStr), "Files: %d images, %d results",
               sd.imageCount(), sd.resultCount());
      tft.drawString(filesStr, mx + 14, y + 70, 1);
    } else {
      tft.setTextColor(Theme::TEXT_SECONDARY, Theme::BG_CARD);
      tft.drawString("Not Detected", mx + 14, y + 22, 2);
      tft.setTextColor(Theme::TEXT_DISABLED, Theme::BG_CARD);
      tft.drawString("Insert a FAT32 MicroSD card", mx + 14, y + 44, 1);
      tft.drawString("Check serial monitor for tips", mx + 14, y + 58, 1);
    }

    y += c3H + 6;

    // ---- Card 4: WiFi Status ----
    int c4H = 52;
    bool wifiUp = _wifi && _wifi->isConnected();
    Theme::drawAccentCard(tft, mx, y, cardW, c4H,
                          wifiUp ? Theme::ACCENT_GREEN : Theme::ACCENT_ORANGE);

    tft.setTextDatum(TL_DATUM);
    tft.setTextColor(wifiUp ? Theme::ACCENT_GREEN : Theme::ACCENT_ORANGE, Theme::BG_CARD);
    tft.drawString("WIFI", mx + 14, y + 6, 1);

    if (wifiUp) {
      tft.setTextColor(Theme::TEXT_PRIMARY, Theme::BG_CARD);
      tft.drawString(_wifi->getSSID(), mx + 14, y + 20, 2);
      tft.setTextColor(Theme::TEXT_DISABLED, Theme::BG_CARD);
      tft.drawString(("IP: " + _wifi->getIP()).c_str(), mx + 14, y + 38, 1);
      // Disconnect button (right side)
      _dcBtnX = mx + cardW - 90;
      _dcBtnY = y + 20;
      _dcBtnW = 80;
      _dcBtnH = 22;
      Theme::drawButton(tft, _dcBtnX, _dcBtnY, _dcBtnW, _dcBtnH,
                        "Disconnect", Theme::ACCENT_RED, Theme::BG_CARD, true);
    } else {
      _wifiBtnX = mx + 10;
      _wifiBtnY = y + 22;
      _wifiBtnW = 160;
      _wifiBtnH = 24;
      Theme::drawButton(tft, _wifiBtnX, _wifiBtnY, _wifiBtnW, _wifiBtnH,
                        "Connect to WiFi", Theme::ACCENT_ORANGE, Theme::BG_DARK, true);
    }

    y += c4H + 6;

    // ---- Card 5: Quick Actions ----
    int c5H = 48;
    Theme::drawCard(tft, mx, y, cardW, c5H, Theme::BG_CARD);

    int btnW = (cardW - 36) / 2;
    int btnH = 32;
    int btnY = y + 8;

    Theme::drawButton(tft, mx + 10, btnY, btnW, btnH, "New Test", Theme::ACCENT_TEAL);
    Theme::drawButton(tft, mx + 10 + btnW + 8, btnY, btnW, btnH, "Results", Theme::ACCENT_BLUE);

    _btnW = btnW; _btnH = btnH; _btnY = btnY; _mx = mx;
  }

  void handleTouch(TFT_eSPI &tft, SDManager &sd, int x, int y) override {
    // WiFi connect button
    if (_wifi && !_wifi->isConnected() &&
        TouchDriver::inRect(x, y, _wifiBtnX, _wifiBtnY, _wifiBtnW, _wifiBtnH)) {
      _wifi->showWiFiUI(tft, _touch);
      tft.fillRect(0, Theme::CONTENT_Y, Theme::SCREEN_W,
                   Theme::SCREEN_H - Theme::CONTENT_Y - Theme::NAV_BAR_H, Theme::BG_DARK);
      draw(tft, sd);
      return;
    }
    // WiFi disconnect button
    if (_wifi && _wifi->isConnected() &&
        TouchDriver::inRect(x, y, _dcBtnX, _dcBtnY, _dcBtnW, _dcBtnH)) {
      _wifi->disconnect();
      tft.fillRect(0, Theme::CONTENT_Y, Theme::SCREEN_W,
                   Theme::SCREEN_H - Theme::CONTENT_Y - Theme::NAV_BAR_H, Theme::BG_DARK);
      draw(tft, sd);
      return;
    }
    if (TouchDriver::inRect(x, y, _mx + 10, _btnY, _btnW, _btnH)) {
      _pendingNav = SCREEN_TEST;
    }
    if (TouchDriver::inRect(x, y, _mx + 10 + _btnW + 8, _btnY, _btnW, _btnH)) {
      _pendingNav = SCREEN_RESULTS;
    }
  }

  int consumePendingNav() {
    int nav = _pendingNav;
    _pendingNav = -1;
    return nav;
  }

private:
  int _btnW = 0, _btnH = 0, _btnY = 0, _mx = 0;
  int _wifiBtnX = 0, _wifiBtnY = 0, _wifiBtnW = 0, _wifiBtnH = 0;
  int _dcBtnX = 0, _dcBtnY = 0, _dcBtnW = 0, _dcBtnH = 0;
  int _pendingNav = -1;
  WifiManager *_wifi = nullptr;
  TouchDriver *_touch = nullptr;

public:
  void setWifiManager(WifiManager *w) { _wifi = w; }
  void setTouchDriver(TouchDriver *t) { _touch = t; }
};
