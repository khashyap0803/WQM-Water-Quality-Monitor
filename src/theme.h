#pragma once
#include <TFT_eSPI.h>

// ============================================================
//  WQM THEME - Dark Modern UI (Portrait 320×480)
// ============================================================

namespace Theme {

  // --- Screen Dimensions (Portrait) ---
  constexpr int SCREEN_W = 320;
  constexpr int SCREEN_H = 480;

  // --- Layout ---
  constexpr int STATUS_BAR_H  = 26;
  constexpr int NAV_BAR_H     = 52;
  constexpr int CONTENT_Y     = STATUS_BAR_H + 2;
  constexpr int CONTENT_H     = SCREEN_H - STATUS_BAR_H - NAV_BAR_H - 4;
  constexpr int CARD_MARGIN   = 6;
  constexpr int CARD_RADIUS   = 8;
  constexpr int BTN_RADIUS    = 6;

  // --- Color Palette (RGB565) ---
  constexpr uint16_t BG_DARK       = 0x0841;
  constexpr uint16_t BG_CARD       = 0x18E3;
  constexpr uint16_t BG_CARD_ALT   = 0x2124;
  constexpr uint16_t BG_NAV        = 0x1082;
  constexpr uint16_t BG_STATUS     = 0x1082;

  constexpr uint16_t ACCENT_BLUE   = 0x2D7F;
  constexpr uint16_t ACCENT_GREEN  = 0x07E0;
  constexpr uint16_t ACCENT_TEAL   = 0x0675;
  constexpr uint16_t ACCENT_ORANGE = 0xFC00;
  constexpr uint16_t ACCENT_RED    = 0xF800;
  constexpr uint16_t ACCENT_PURPLE = 0x881F;

  constexpr uint16_t TEXT_PRIMARY   = 0xFFFF;
  constexpr uint16_t TEXT_SECONDARY = 0xB596;
  constexpr uint16_t TEXT_DISABLED  = 0x6B4D;
  constexpr uint16_t TEXT_DARK      = 0x0000;

  constexpr uint16_t NAV_ACTIVE    = ACCENT_BLUE;
  constexpr uint16_t NAV_INACTIVE  = TEXT_SECONDARY;

  // --- Drawing Helpers ---

  inline void drawCard(TFT_eSPI &tft, int x, int y, int w, int h,
                        uint16_t color = BG_CARD, int r = CARD_RADIUS) {
    tft.fillRoundRect(x, y, w, h, r, color);
  }

  inline void drawAccentCard(TFT_eSPI &tft, int x, int y, int w, int h,
                              uint16_t accentColor, uint16_t bgColor = BG_CARD) {
    tft.fillRoundRect(x, y, w, h, CARD_RADIUS, bgColor);
    tft.fillRoundRect(x, y, 4, h, 2, accentColor);
  }

  inline void drawButton(TFT_eSPI &tft, int x, int y, int w, int h,
                          const char* label, uint16_t bgColor = ACCENT_BLUE,
                          uint16_t textColor = TEXT_PRIMARY, bool enabled = true) {
    uint16_t bg = enabled ? bgColor : BG_CARD_ALT;
    uint16_t fg = enabled ? textColor : TEXT_DISABLED;
    tft.fillRoundRect(x, y, w, h, BTN_RADIUS, bg);
    tft.setTextColor(fg, bg);
    tft.setTextDatum(MC_DATUM);
    tft.drawString(label, x + w / 2, y + h / 2, 2);
  }

  inline void drawIcon(TFT_eSPI &tft, int cx, int cy, int r,
                        const char* letter, uint16_t color) {
    tft.fillCircle(cx, cy, r, color);
    tft.setTextColor(TEXT_PRIMARY, color);
    tft.setTextDatum(MC_DATUM);
    tft.drawString(letter, cx, cy, 2);
  }

  inline void drawDivider(TFT_eSPI &tft, int x, int y, int w) {
    tft.drawFastHLine(x, y, w, BG_CARD_ALT);
  }

  inline void drawProgressBar(TFT_eSPI &tft, int x, int y, int w, int h,
                               float progress, uint16_t fgColor = ACCENT_TEAL) {
    tft.fillRoundRect(x, y, w, h, h / 2, BG_CARD_ALT);
    int fillW = (int)(w * constrain(progress, 0.0f, 1.0f));
    if (fillW > 0) {
      tft.fillRoundRect(x, y, fillW, h, h / 2, fgColor);
    }
  }

  inline uint16_t rgb(uint8_t r, uint8_t g, uint8_t b) {
    return ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3);
  }

} // namespace Theme
