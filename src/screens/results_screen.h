#pragma once
#include "ui_system.h"

// ============================================================
//  RESULTS SCREEN - Past test results (Portrait)
// ============================================================

class ResultsScreen : public Screen {
public:
  static const int MAX_RESULTS = 20;
  static const int ITEMS_PER_PAGE = 8;  // More items fit in portrait

  void draw(TFT_eSPI &tft, SDManager &sd) override {
    _currentPage = 0;

    if (!sd.mounted) {
      _drawNoSD(tft);
      return;
    }

    _resultCount = sd.listResults(_resultNames, MAX_RESULTS);
    if (_resultCount == 0) {
      _drawNoResults(tft);
      return;
    }

    _drawResultsList(tft, sd);
  }

  void handleTouch(TFT_eSPI &tft, SDManager &sd, int x, int y) override {
    if (_resultCount == 0) return;

    int totalPages = (_resultCount + ITEMS_PER_PAGE - 1) / ITEMS_PER_PAGE;

    if (TouchDriver::inRect(x, y, _prevBtnX, _pageBtnY, _pageBtnW, _pageBtnH)) {
      if (_currentPage > 0) {
        _currentPage--;
        _drawResultsList(tft, sd);
      }
    }
    if (TouchDriver::inRect(x, y, _nextBtnX, _pageBtnY, _pageBtnW, _pageBtnH)) {
      if (_currentPage < totalPages - 1) {
        _currentPage++;
        _drawResultsList(tft, sd);
      }
    }
  }

private:
  String _resultNames[MAX_RESULTS];
  int _resultCount = 0;
  int _currentPage = 0;
  int _prevBtnX = 0, _nextBtnX = 0, _pageBtnY = 0, _pageBtnW = 70, _pageBtnH = 26;

  void _drawNoSD(TFT_eSPI &tft) {
    int cx = Theme::SCREEN_W / 2;
    int cy = Theme::STATUS_BAR_H + Theme::CONTENT_H / 2;

    Theme::drawIcon(tft, cx, cy - 24, 24, "!", Theme::ACCENT_ORANGE);
    tft.setTextDatum(TC_DATUM);
    tft.setTextColor(Theme::TEXT_SECONDARY, Theme::BG_DARK);
    tft.drawString("SD Card Not Detected", cx, cy + 16, 2);
    tft.setTextColor(Theme::TEXT_DISABLED, Theme::BG_DARK);
    tft.drawString("Insert a FAT32 MicroSD", cx, cy + 40, 1);
    tft.drawString("card to view results", cx, cy + 54, 1);
  }

  void _drawNoResults(TFT_eSPI &tft) {
    int cx = Theme::SCREEN_W / 2;
    int cy = Theme::STATUS_BAR_H + Theme::CONTENT_H / 2;

    Theme::drawIcon(tft, cx, cy - 24, 24, "R", Theme::ACCENT_BLUE);
    tft.setTextDatum(TC_DATUM);
    tft.setTextColor(Theme::TEXT_SECONDARY, Theme::BG_DARK);
    tft.drawString("No Results Found", cx, cy + 16, 2);
    tft.setTextColor(Theme::TEXT_DISABLED, Theme::BG_DARK);
    tft.drawString("Run a water quality test", cx, cy + 40, 1);
    tft.drawString("to see results here", cx, cy + 54, 1);
  }

  void _drawResultsList(TFT_eSPI &tft, SDManager &sd) {
    int mx = Theme::CARD_MARGIN;
    int y  = Theme::CONTENT_Y + 4;
    int cardW = Theme::SCREEN_W - mx * 2;

    // Clear content area
    tft.fillRect(0, Theme::STATUS_BAR_H, Theme::SCREEN_W, Theme::CONTENT_H, Theme::BG_DARK);

    // Header
    tft.setTextDatum(TL_DATUM);
    tft.setTextColor(Theme::TEXT_PRIMARY, Theme::BG_DARK);
    char header[32];
    snprintf(header, sizeof(header), "Results (%d)", _resultCount);
    tft.drawString(header, mx + 4, y, 2);
    y += 22;

    // List
    int startIdx = _currentPage * ITEMS_PER_PAGE;
    int endIdx   = min(startIdx + ITEMS_PER_PAGE, _resultCount);
    int rowH = 32;

    for (int i = startIdx; i < endIdx; i++) {
      bool even = ((i - startIdx) % 2 == 0);
      uint16_t bg = even ? Theme::BG_CARD : Theme::BG_CARD_ALT;

      tft.fillRoundRect(mx, y, cardW, rowH, 4, bg);

      tft.setTextDatum(ML_DATUM);
      tft.setTextColor(Theme::ACCENT_TEAL, bg);
      char idx[8];
      snprintf(idx, sizeof(idx), "#%d", i + 1);
      tft.drawString(idx, mx + 8, y + rowH / 2, 2);

      tft.setTextColor(Theme::TEXT_PRIMARY, bg);
      // Truncate filename if too long
      String name = _resultNames[i];
      if (name.length() > 28) name = name.substring(0, 25) + "...";
      tft.drawString(name.c_str(), mx + 42, y + rowH / 2, 2);

      y += rowH + 2;
    }

    // Pagination
    y += 6;
    _pageBtnY = y;
    int totalPages = (_resultCount + ITEMS_PER_PAGE - 1) / ITEMS_PER_PAGE;

    _prevBtnX = mx + 6;
    _nextBtnX = Theme::SCREEN_W - mx - 6 - _pageBtnW;

    Theme::drawButton(tft, _prevBtnX, _pageBtnY, _pageBtnW, _pageBtnH,
                      "< Prev", Theme::BG_CARD_ALT, Theme::TEXT_SECONDARY, _currentPage > 0);
    Theme::drawButton(tft, _nextBtnX, _pageBtnY, _pageBtnW, _pageBtnH,
                      "Next >", Theme::BG_CARD_ALT, Theme::TEXT_SECONDARY, _currentPage < totalPages - 1);

    tft.setTextDatum(TC_DATUM);
    tft.setTextColor(Theme::TEXT_DISABLED, Theme::BG_DARK);
    char pageStr[12];
    snprintf(pageStr, sizeof(pageStr), "%d / %d", _currentPage + 1, totalPages);
    tft.drawString(pageStr, Theme::SCREEN_W / 2, _pageBtnY + 6, 1);
  }
};
