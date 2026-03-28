#pragma once
#include <Arduino.h>
#include <TFT_eSPI.h>
#include <WiFi.h>
#include "theme.h"
#include "touch_driver.h"
#include "sd_manager.h"

// ============================================================
//  UI SYSTEM - Screen Manager, NavBar, StatusBar (Portrait)
// ============================================================

class ScreenManager;

enum ScreenID {
  SCREEN_HOME = 0,
  SCREEN_TEST,
  SCREEN_RESULTS,
  SCREEN_SETTINGS,
  SCREEN_COUNT
};

// --- Base Screen Class ---
class Screen {
public:
  virtual ~Screen() {}
  virtual void draw(TFT_eSPI &tft, SDManager &sd) = 0;
  virtual void handleTouch(TFT_eSPI &tft, SDManager &sd, int x, int y) = 0;
  virtual void update(TFT_eSPI &tft, SDManager &sd) {}
};

// --- Status Bar ---
class StatusBar {
public:
  static void draw(TFT_eSPI &tft, const char* title, bool sdMounted) {
    tft.fillRect(0, 0, Theme::SCREEN_W, Theme::STATUS_BAR_H, Theme::BG_STATUS);

    // Left: Title
    tft.setTextDatum(ML_DATUM);
    tft.setTextColor(Theme::TEXT_PRIMARY, Theme::BG_STATUS);
    tft.drawString(title, 10, Theme::STATUS_BAR_H / 2, 2);

    // Right side indicators
    int rx = Theme::SCREEN_W - 8;

    // WiFi indicator (M1)
    bool wifiUp = (WiFi.status() == WL_CONNECTED);
    rx -= 28;
    tft.fillCircle(rx + 4, Theme::STATUS_BAR_H / 2, 4,
                   wifiUp ? Theme::ACCENT_GREEN : Theme::TEXT_DISABLED);
    tft.setTextDatum(ML_DATUM);
    tft.setTextColor(wifiUp ? Theme::ACCENT_GREEN : Theme::TEXT_DISABLED, Theme::BG_STATUS);
    tft.drawString("W", rx + 11, Theme::STATUS_BAR_H / 2, 1);
    rx -= 6;

    // SD card indicator
    int sdX = rx - 30;
    int sdY = 5;
    if (sdMounted) {
      tft.fillRoundRect(sdX, sdY, 14, 12, 2, Theme::ACCENT_GREEN);
      tft.fillRect(sdX + 2, sdY, 3, 3, Theme::BG_STATUS);
      tft.setTextDatum(ML_DATUM);
      tft.setTextColor(Theme::ACCENT_GREEN, Theme::BG_STATUS);
      tft.drawString("SD", sdX + 17, Theme::STATUS_BAR_H / 2, 1);
    } else {
      tft.fillRoundRect(sdX, sdY, 14, 12, 2, Theme::TEXT_DISABLED);
      tft.drawLine(sdX, sdY, sdX + 14, sdY + 12, Theme::ACCENT_RED);
      tft.setTextDatum(ML_DATUM);
      tft.setTextColor(Theme::TEXT_DISABLED, Theme::BG_STATUS);
      tft.drawString("--", sdX + 17, Theme::STATUS_BAR_H / 2, 1);
    }

    // Bottom border
    tft.drawFastHLine(0, Theme::STATUS_BAR_H - 1, Theme::SCREEN_W, Theme::BG_CARD);
  }
};

// --- Navigation Bar (Portrait: 320px wide, 4 items) ---
class NavBar {
public:
  static const int ITEM_COUNT = 4;
  static const int BAR_Y = Theme::SCREEN_H - Theme::NAV_BAR_H;

  struct NavItem {
    const char* label;
    const char* icon;
    uint16_t activeColor;
  };

  static NavItem items[ITEM_COUNT];

  static void draw(TFT_eSPI &tft, ScreenID activeScreen) {
    tft.fillRect(0, BAR_Y, Theme::SCREEN_W, Theme::NAV_BAR_H, Theme::BG_NAV);
    tft.drawFastHLine(0, BAR_Y, Theme::SCREEN_W, Theme::BG_CARD);

    int itemW = Theme::SCREEN_W / ITEM_COUNT;  // 80px each

    for (int i = 0; i < ITEM_COUNT; i++) {
      int x = i * itemW;
      bool isActive = (i == (int)activeScreen);
      uint16_t color = isActive ? items[i].activeColor : Theme::NAV_INACTIVE;

      // Active indicator bar
      if (isActive) {
        tft.fillRect(x + 8, BAR_Y + 1, itemW - 16, 3, items[i].activeColor);
      }

      // Icon circle
      int cx = x + itemW / 2;
      int iconY = BAR_Y + 20;
      tft.fillCircle(cx, iconY, 10, isActive ? items[i].activeColor : Theme::BG_CARD_ALT);
      tft.setTextDatum(MC_DATUM);
      tft.setTextColor(isActive ? Theme::TEXT_PRIMARY : Theme::TEXT_DISABLED,
                       isActive ? items[i].activeColor : Theme::BG_CARD_ALT);
      tft.drawString(items[i].icon, cx, iconY, 1);

      // Label
      tft.setTextDatum(TC_DATUM);
      tft.setTextColor(color, Theme::BG_NAV);
      tft.drawString(items[i].label, cx, BAR_Y + 35, 1);
    }
  }

  static int handleTouch(int x, int y) {
    if (y < BAR_Y) return -1;
    int itemW = Theme::SCREEN_W / ITEM_COUNT;
    int idx = x / itemW;
    if (idx >= 0 && idx < ITEM_COUNT) return idx;
    return -1;
  }
};

NavBar::NavItem NavBar::items[NavBar::ITEM_COUNT] = {
  {"Home",   "H", Theme::ACCENT_BLUE},
  {"Test",   "T", Theme::ACCENT_TEAL},
  {"Result", "R", Theme::ACCENT_GREEN},
  {"Setup",  "S", Theme::ACCENT_PURPLE}
};

// --- Screen Manager ---
class ScreenManager {
public:
  void registerScreen(ScreenID id, Screen* screen) {
    if (id < SCREEN_COUNT) _screens[id] = screen;
  }

  void switchTo(ScreenID id, TFT_eSPI &tft, SDManager &sd) {
    if (id >= SCREEN_COUNT || !_screens[id]) return;
    _activeScreen = id;
    drawFull(tft, sd);
  }

  void drawFull(TFT_eSPI &tft, SDManager &sd) {
    tft.fillRect(0, Theme::STATUS_BAR_H, Theme::SCREEN_W,
                 Theme::SCREEN_H - Theme::STATUS_BAR_H, Theme::BG_DARK);

    const char* titles[] = {"WQM Home", "Water Test", "Results", "Settings"};
    StatusBar::draw(tft, titles[_activeScreen], sd.mounted);
    NavBar::draw(tft, _activeScreen);

    if (_screens[_activeScreen]) {
      _screens[_activeScreen]->draw(tft, sd);
    }
  }

  void handleTouch(TFT_eSPI &tft, SDManager &sd, int x, int y) {
    int navIdx = NavBar::handleTouch(x, y);
    if (navIdx >= 0 && navIdx != (int)_activeScreen) {
      switchTo((ScreenID)navIdx, tft, sd);
      return;
    }

    if (y > Theme::STATUS_BAR_H && y < NavBar::BAR_Y) {
      if (_screens[_activeScreen]) {
        _screens[_activeScreen]->handleTouch(tft, sd, x, y);
      }
    }
  }

  void update(TFT_eSPI &tft, SDManager &sd) {
    if (_screens[_activeScreen]) {
      _screens[_activeScreen]->update(tft, sd);
    }
  }

  ScreenID activeScreen() const { return _activeScreen; }

private:
  Screen* _screens[SCREEN_COUNT] = {nullptr};
  ScreenID _activeScreen = SCREEN_HOME;
};
