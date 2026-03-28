#pragma once
#include "ui_system.h"
#include <SD_MMC.h>
using fs::File;   // JPEGDEC.h references File type
#include <JPEGDEC.h>

// PNG_MAX_BUFFERED_PIXELS is set via build flag in platformio.ini (22538)
// to support PNGs up to 2816px wide. Must be a build flag so the PNGdec
// library itself compiles with the enlarged buffer, not just our code.
#include <PNGdec.h>
#include "camera_driver.h"

// ============================================================
//  IMAGE GALLERY - Auto-scaling for both JPG and PNG
// ============================================================
// JPG:  Streamed from SD with JPEGDEC built-in 1/2,1/4,1/8 scaling
// PNG:  Loaded to PSRAM, decoded with smart row/pixel downscaling

// --- Globals for decoder callbacks ---
static TFT_eSPI *_galleryTft = nullptr;
static int _imgOffsetX = 0;
static int _imgOffsetY = 0;

// --- File handle for JPEG streaming (SD_MMC) ---
static fs::File _streamFile;

// === JPEG file callbacks (streaming from SD_MMC) ===
static void *_jpegOpen(const char *filename, int32_t *pFileSize) {
  if (_streamFile) _streamFile.close();
  _streamFile = SD_MMC.open(filename, FILE_READ);
  if (!_streamFile) return nullptr;
  *pFileSize = _streamFile.size();
  return &_streamFile;
}
static void _jpegClose(void *pHandle) {
  if (_streamFile) _streamFile.close();
}
static int32_t _jpegRead(JPEGFILE *pFile, uint8_t *pBuf, int32_t iLen) {
  return _streamFile.read(pBuf, iLen);
}
static int32_t _jpegSeek(JPEGFILE *pFile, int32_t iPosition) {
  _streamFile.seek(iPosition);
  return iPosition;
}

// === JPEG draw callback ===
static int _jpegDrawCB(JPEGDRAW *pDraw) {
  if (!_galleryTft) return 0;
  _galleryTft->pushImage(pDraw->x + _imgOffsetX, pDraw->y + _imgOffsetY,
                         pDraw->iWidth, pDraw->iHeight, pDraw->pPixels);
  return 1;
}

// === PNG streaming file callbacks (own File handle) ===
static fs::File _pngFile;  // Dedicated handle for PNG streaming

static void *_pngOpen(const char *filename, int32_t *pFileSize) {
  if (_pngFile) _pngFile.close();
  _pngFile = SD_MMC.open(filename, FILE_READ);
  if (!_pngFile) {
    Serial.printf("[PNG-IO] open FAILED: %s\n", filename);
    return nullptr;
  }
  *pFileSize = _pngFile.size();
  Serial.printf("[PNG-IO] opened %s (%d bytes)\n", filename, (int)*pFileSize);
  return &_pngFile;
}
static void _pngClose(void *pHandle) {
  if (_pngFile) _pngFile.close();
}
static int32_t _pngRead(PNGFILE *pFile, uint8_t *pBuf, int32_t iLen) {
  int32_t n = _pngFile.read(pBuf, iLen);
  if (n < 0) Serial.printf("[PNG-IO] read error! requested=%d\n", iLen);
  return n;
}
static int32_t _pngSeek(PNGFILE *pFile, int32_t iPosition) {
  if (!_pngFile.seek(iPosition)) {
    Serial.printf("[PNG-IO] seek FAILED to %d\n", iPosition);
  }
  return iPosition;
}

// === PNG scaling state ===
static int _pngScale = 1;   // Scale factor (1=full, 2=half, etc.)
static int _pngScaledW = 0; // Output width after scaling
static int _pngScaledH = 0; // Output height after scaling

// === PNG draw callback: raw RGB extraction + box-average + byte-swap ===
// No dependency on PNGdec's getLineAsRGB565 (has SIMD bugs on ESP32-S3).
// Reads R,G,B bytes directly from pPixels, averages, converts to
// byte-swapped RGB565 matching JPEGDEC's output format for TFT_eSPI.
static int _pngDrawCB(PNGDRAW *pDraw) {
  if (!_galleryTft)
    return 0;

  // Skip rows for vertical downscaling
  if (_pngScale > 1 && (pDraw->y % _pngScale != 0))
    return 1;

  int outY = pDraw->y / _pngScale + _imgOffsetY;
  if (outY < 0 || outY >= Theme::SCREEN_H - 28)
    return 1;

  // Determine bytes-per-pixel from pixel type
  uint8_t *src = pDraw->pPixels;
  int bpp = (pDraw->iPixelType == 6 || pDraw->iHasAlpha) ? 4 : 3;

  int outW = min(_pngScaledW, 320);
  uint16_t outBuf[320];

  for (int i = 0; i < outW; i++) {
    int srcStart = i * _pngScale;
    int srcEnd = srcStart + _pngScale;
    if (srcEnd > pDraw->iWidth)
      srcEnd = pDraw->iWidth;
    int count = srcEnd - srcStart;
    if (count <= 0) {
      outBuf[i] = 0;
      continue;
    }

    // Box-average on raw 8-bit R, G, B values
    int rSum = 0, gSum = 0, bSum = 0;
    for (int sx = srcStart; sx < srcEnd; sx++) {
      int off = sx * bpp;
      rSum += src[off];
      gSum += src[off + 1];
      bSum += src[off + 2];
    }
    uint8_t r = rSum / count;
    uint8_t g = gSum / count;
    uint8_t b = bSum / count;

    // Convert to RGB565 and byte-swap for TFT (big-endian SPI)
    uint16_t pixel = ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3);
    outBuf[i] = (pixel >> 8) | (pixel << 8); // byte-swap for TFT
  }

  _galleryTft->pushImage(_imgOffsetX, outY, outW, 1, outBuf);
  return 1;
}

class TestScreen : public Screen {
public:
  static const int MAX_IMAGES = 20;

  void draw(TFT_eSPI &tft, SDManager &sd) override {
    _viewing = false;
    _tft = &tft;
    _galleryTft = &tft;

    if (!sd.mounted) {
      _drawNoSD(tft);
      return;
    }

    _imageCount = sd.listImages(_imagePaths, MAX_IMAGES);
    if (_imageCount == 0) {
      _drawNoImages(tft);
      return;
    }

    _drawGalleryList(tft);
  }

  void handleTouch(TFT_eSPI &tft, SDManager &sd, int x, int y) override {
    if (_viewing) {
      // Check viewer action buttons (bottom bar)
      if (TouchDriver::inRect(x, y, _vDelBtnX, _vBtnY, _vBtnW, _vBtnH)) {
        _doDelete(tft, sd);
        return;
      }
      if (TouchDriver::inRect(x, y, _vRenBtnX, _vBtnY, _vBtnW, _vBtnH)) {
        _doRename(tft, sd);
        return;
      }
      if (TouchDriver::inRect(x, y, _vCloseBtnX, _vBtnY, _vBtnW, _vBtnH)) {
        _viewing = false;
        _viewingIndex = -1;
        _viewRotation = 0;
        _viewZoom = 1;
        _panX = _panY = 0;
        draw(tft, sd);
        return;
      }
      // Rotate buttons
      if (TouchDriver::inRect(x, y, _vRotLBtnX, _vBtnY, _vBtnW, _vBtnH)) {
        _viewRotation = (_viewRotation + 270) % 360;  // CCW
        _panX = _panY = 0;
        _viewImage(tft, sd, _viewingIndex);
        return;
      }
      if (TouchDriver::inRect(x, y, _vRotRBtnX, _vBtnY, _vBtnW, _vBtnH)) {
        _viewRotation = (_viewRotation + 90) % 360;  // CW
        _panX = _panY = 0;
        _viewImage(tft, sd, _viewingIndex);
        return;
      }
      // Zoom buttons (top overlay)
      if (TouchDriver::inRect(x, y, _vZoomInX, 4, _vBtnW, _vBtnH)) {
        if (_viewZoom < 4) {
          _viewZoom *= 2;
          _viewImage(tft, sd, _viewingIndex);
        }
        return;
      }
      if (TouchDriver::inRect(x, y, _vZoomOutX, 4, _vBtnW, _vBtnH)) {
        if (_viewZoom > 1) {
          _viewZoom /= 2;
          _panX = _panY = 0;
          _viewImage(tft, sd, _viewingIndex);
        }
        return;
      }
      // Tap in image area while zoomed = pan
      if (_viewZoom > 1) {
        int cx = Theme::SCREEN_W / 2;
        int cy = (Theme::SCREEN_H - 28) / 2;
        _panX += (x < cx) ? 60 : -60;
        _panY += (y < cy) ? 60 : -60;
        _viewImage(tft, sd, _viewingIndex);
        return;
      }
      // Tap on image area at 1x zoom = do nothing (need explicit Back)
      return;
    }

    // Camera capture button
    if (_camera && _camera->initialized &&
        TouchDriver::inRect(x, y, _capBtnX, _capBtnY, _capBtnW, _capBtnH)) {
      _doCapture(tft, sd);
      return;
    }

    for (int i = 0; i < _visibleCount; i++) {
      int rowY = _listStartY + i * (_rowH + 2);
      if (TouchDriver::inRect(x, y, Theme::CARD_MARGIN, rowY,
                              Theme::SCREEN_W - Theme::CARD_MARGIN * 2,
                              _rowH)) {
        int imgIdx = _scrollOffset + i;
        if (imgIdx < _imageCount) {
          _viewImage(tft, sd, imgIdx);
          return;
        }
      }
    }

    if (TouchDriver::inRect(x, y, _prevBtnX, _navBtnY, _navBtnW, _navBtnH)) {
      if (_scrollOffset > 0) {
        _scrollOffset -= _visibleCount;
        if (_scrollOffset < 0)
          _scrollOffset = 0;
        _drawGalleryList(tft);
      }
    }
    if (TouchDriver::inRect(x, y, _nextBtnX, _navBtnY, _navBtnW, _navBtnH)) {
      if (_scrollOffset + _visibleCount < _imageCount) {
        _scrollOffset += _visibleCount;
        _drawGalleryList(tft);
      }
    }
  }

  bool isViewingImage() const { return _viewing; }

private:
  String _imagePaths[MAX_IMAGES];
  int _imageCount = 0;
  int _scrollOffset = 0;
  int _visibleCount = 0;
  bool _viewing = false;
  int _viewingIndex = -1;
  TFT_eSPI *_tft = nullptr;
  int _listStartY = 0;
  int _rowH = 36;
  int _prevBtnX = 0, _nextBtnX = 0, _navBtnY = 0, _navBtnW = 70, _navBtnH = 26;
  int _capBtnX = 0, _capBtnY = 0, _capBtnW = 80, _capBtnH = 22;
  // Viewer action button positions
  int _vCloseBtnX = 0, _vRenBtnX = 0, _vDelBtnX = 0;
  int _vRotLBtnX = 0, _vRotRBtnX = 0;  // Rotate buttons
  int _vZoomInX = 0, _vZoomOutX = 0;   // Zoom buttons
  int _vBtnY = 0, _vBtnW = 36, _vBtnH = 22;
  // Viewer state
  int _viewRotation = 0;     // 0, 90, 180, 270
  int _viewZoom = 1;         // 1, 2, 4
  int _panX = 0, _panY = 0;  // Pan offset when zoomed
  int _decodedW = 0, _decodedH = 0;  // Decoded image dimensions
  CameraDriver *_camera = nullptr;
  TouchDriver *_touch = nullptr;

public:
  void setCameraDriver(CameraDriver *cam) { _camera = cam; }
  void setTouchDriver(TouchDriver *t) { _touch = t; }

private:

  String _basename(const String &path) {
    int lastSlash = path.lastIndexOf('/');
    if (lastSlash >= 0)
      return path.substring(lastSlash + 1);
    return path;
  }

  void _doCapture(TFT_eSPI &tft, SDManager &sd) {
    if (!_camera || !_camera->initialized) return;

    // --- Resolution Picker Popup ---
    framesize_t selectedRes = FRAMESIZE_XGA;  // default
    int popW = 260, popH = 360;
    int popX = (Theme::SCREEN_W - popW) / 2;
    int popY = (Theme::SCREEN_H - popH) / 2;
    int rowH = 26;
    int listY = popY + 36;
    int maxVisible = (popH - 72) / rowH;
    int scrollOff = 0;

    auto drawPicker = [&]() {
      tft.fillRect(popX, popY, popW, popH, Theme::BG_CARD);
      tft.drawRect(popX, popY, popW, popH, Theme::ACCENT_GREEN);

      tft.setTextDatum(MC_DATUM);
      tft.setTextColor(Theme::ACCENT_GREEN, Theme::BG_CARD);
      tft.drawString("Select Resolution", popX + popW/2, popY + 16, 2);

      int count = min(maxVisible, CAPTURE_RES_COUNT - scrollOff);
      for (int i = 0; i < count; i++) {
        int idx = scrollOff + i;
        int ry = listY + i * rowH;
        uint16_t bg = (i % 2 == 0) ? Theme::BG_CARD : Theme::BG_CARD_ALT;
        tft.fillRect(popX + 4, ry, popW - 8, rowH - 2, bg);
        tft.setTextDatum(ML_DATUM);
        tft.setTextColor(Theme::TEXT_PRIMARY, bg);
        tft.drawString(CAPTURE_RESOLUTIONS[idx].label, popX + 12, ry + rowH/2 - 1, 2);
      }

      // Cancel button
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
        // Cancel button
        int cbY = popY + popH - 32;
        if (TouchDriver::inRect(tx, ty, popX + popW/2 - 50, cbY, 100, 26)) {
          return;  // cancelled
        }
        // Resolution rows
        int count = min(maxVisible, CAPTURE_RES_COUNT - scrollOff);
        for (int i = 0; i < count; i++) {
          int ry = listY + i * rowH;
          if (TouchDriver::inRect(tx, ty, popX + 4, ry, popW - 8, rowH)) {
            selectedRes = CAPTURE_RESOLUTIONS[scrollOff + i].framesize;
            picked = true;
            break;
          }
        }
      }
      delay(30);
    }
    if (!picked) return;  // timeout

    // Show capturing overlay
    int cx = Theme::SCREEN_W / 2;
    int cy = Theme::SCREEN_H / 2;
    tft.fillRect(cx - 80, cy - 30, 160, 60, Theme::BG_CARD);
    tft.drawRect(cx - 80, cy - 30, 160, 60, Theme::ACCENT_BLUE);
    tft.setTextDatum(MC_DATUM);
    tft.setTextColor(Theme::TEXT_PRIMARY, Theme::BG_CARD);
    tft.drawString("Capturing...", cx, cy, 2);

    String savedPath;
    bool ok = _camera->captureAndSave(savedPath, selectedRes);

    tft.fillRect(cx - 80, cy - 30, 160, 60, Theme::BG_CARD);
    tft.drawRect(cx - 80, cy - 30, 160, 60,
                 ok ? Theme::ACCENT_GREEN : Theme::ACCENT_RED);
    if (ok) {
      tft.setTextColor(Theme::ACCENT_GREEN, Theme::BG_CARD);
      tft.drawString("Saved!", cx, cy - 8, 2);
      tft.setTextColor(Theme::TEXT_DISABLED, Theme::BG_CARD);
      String name = _basename(savedPath);
      if (name.length() > 20) name = name.substring(0, 17) + "...";
      tft.drawString(name.c_str(), cx, cy + 12, 1);
    } else {
      tft.setTextColor(Theme::ACCENT_RED, Theme::BG_CARD);
      tft.drawString("Capture failed!", cx, cy, 2);
    }

    delay(1500);
    sd.refresh();
    draw(tft, sd);
  }

  // --- Delete current image with confirmation ---
  void _doDelete(TFT_eSPI &tft, SDManager &sd) {
    if (_viewingIndex < 0 || _viewingIndex >= _imageCount) return;
    String path = _imagePaths[_viewingIndex];

    // Draw confirmation dialog
    int cx = Theme::SCREEN_W / 2;
    int cy = Theme::SCREEN_H / 2;
    int dw = 200, dh = 80;
    tft.fillRect(cx - dw/2, cy - dh/2, dw, dh, Theme::BG_CARD);
    tft.drawRect(cx - dw/2, cy - dh/2, dw, dh, Theme::ACCENT_RED);

    tft.setTextDatum(MC_DATUM);
    tft.setTextColor(Theme::ACCENT_RED, Theme::BG_CARD);
    tft.drawString("Delete this file?", cx, cy - 18, 2);

    String name = _basename(path);
    if (name.length() > 22) name = name.substring(0, 19) + "...";
    tft.setTextColor(Theme::TEXT_DISABLED, Theme::BG_CARD);
    tft.drawString(name.c_str(), cx, cy, 1);

    // Yes / No buttons
    int btnW = 60, btnH = 24;
    int yesX = cx - btnW - 10, noX = cx + 10;
    int btnY = cy + 14;
    tft.fillRoundRect(yesX, btnY, btnW, btnH, 4, Theme::ACCENT_RED);
    tft.setTextColor(Theme::TEXT_PRIMARY, Theme::ACCENT_RED);
    tft.drawString("Yes", yesX + btnW/2, btnY + btnH/2, 2);

    tft.fillRoundRect(noX, btnY, btnW, btnH, 4, Theme::BG_CARD_ALT);
    tft.setTextColor(Theme::TEXT_PRIMARY, Theme::BG_CARD_ALT);
    tft.drawString("No", noX + btnW/2, btnY + btnH/2, 2);

    // H6: Wait for finger release before accepting input
    if (_touch) {
      int tx2, ty2;
      while (_touch->getTouch(&tx2, &ty2)) { delay(20); }
      delay(200);
    }

    // H5: 5-minute timeout
    unsigned long startTime = millis();
    while (millis() - startTime < 300000) {
      int tx, ty;
      if (_touch && _touch->getTap(&tx, &ty, 250)) {
        if (TouchDriver::inRect(tx, ty, yesX, btnY, btnW, btnH)) {
          sd.deleteFile(path.c_str());
          _viewing = false;
          _viewingIndex = -1;
          draw(tft, sd);
          return;
        }
        if (TouchDriver::inRect(tx, ty, noX, btnY, btnW, btnH)) {
          _viewImage(tft, sd, _viewingIndex);
          return;
        }
      }
      delay(50);
    }
    // Timeout — cancel
    _viewImage(tft, sd, _viewingIndex);
  }

  // --- Rename current image with on-screen keyboard ---
  void _doRename(TFT_eSPI &tft, SDManager &sd) {
    if (_viewingIndex < 0 || _viewingIndex >= _imageCount) return;
    String oldPath = _imagePaths[_viewingIndex];
    String oldName = _basename(oldPath);

    int dotIdx = oldName.lastIndexOf('.');
    String ext = (dotIdx >= 0) ? oldName.substring(dotIdx) : "";
    String nameOnly = (dotIdx >= 0) ? oldName.substring(0, dotIdx) : oldName;
    int slashIdx = oldPath.lastIndexOf('/');
    String dir = (slashIdx >= 0) ? oldPath.substring(0, slashIdx + 1) : "/";

    String input = nameOnly;
    const char* keys[] = {
      "ABCDEFGHIJ",
      "KLMNOPQRST",
      "UVWXYZ0123",
      "456789_-. "
    };
    int keyRows = 4;
    int keyCols = 10;
    int keyW = 28, keyH = 30;
    int kbX = (Theme::SCREEN_W - keyCols * keyW) / 2;
    int kbY = Theme::SCREEN_H - keyRows * keyH - 50;

    auto drawKeyboard = [&]() {
      tft.fillRect(0, kbY - 60, Theme::SCREEN_W, Theme::SCREEN_H - kbY + 60, Theme::BG_DARK);
      tft.setTextDatum(MC_DATUM);
      tft.setTextColor(Theme::ACCENT_BLUE, Theme::BG_DARK);
      tft.drawString("Rename File", Theme::SCREEN_W / 2, kbY - 50, 2);
      tft.fillRect(10, kbY - 34, Theme::SCREEN_W - 20, 24, Theme::BG_CARD);
      tft.drawRect(10, kbY - 34, Theme::SCREEN_W - 20, 24, Theme::ACCENT_BLUE);
      tft.setTextDatum(ML_DATUM);
      tft.setTextColor(Theme::TEXT_PRIMARY, Theme::BG_CARD);
      String display = input + ext;
      if (display.length() > 28) display = "..." + display.substring(display.length() - 25);
      tft.drawString(display.c_str(), 14, kbY - 22, 1);
      for (int r = 0; r < keyRows; r++) {
        for (int c = 0; c < keyCols; c++) {
          int x = kbX + c * keyW;
          int y = kbY + r * keyH;
          char ch = keys[r][c];
          tft.fillRoundRect(x + 1, y + 1, keyW - 2, keyH - 2, 3, Theme::BG_CARD);
          tft.setTextDatum(MC_DATUM);
          tft.setTextColor(Theme::TEXT_PRIMARY, Theme::BG_CARD);
          char s[2] = {ch, 0};
          tft.drawString(s, x + keyW/2, y + keyH/2, 2);
        }
      }
      int btnY2 = kbY + keyRows * keyH + 4;
      int bw = 80, bh = 28;
      tft.fillRoundRect(10, btnY2, bw, bh, 4, Theme::ACCENT_ORANGE);
      tft.setTextColor(Theme::TEXT_PRIMARY, Theme::ACCENT_ORANGE);
      tft.drawString("<< Del", 10 + bw/2, btnY2 + bh/2, 2);
      tft.fillRoundRect(Theme::SCREEN_W/2 - bw/2, btnY2, bw, bh, 4, Theme::ACCENT_GREEN);
      tft.setTextColor(Theme::TEXT_PRIMARY, Theme::ACCENT_GREEN);
      tft.drawString("OK", Theme::SCREEN_W/2, btnY2 + bh/2, 2);
      tft.fillRoundRect(Theme::SCREEN_W - 10 - bw, btnY2, bw, bh, 4, Theme::ACCENT_RED);
      tft.setTextColor(Theme::TEXT_PRIMARY, Theme::ACCENT_RED);
      tft.drawString("Cancel", Theme::SCREEN_W - 10 - bw/2, btnY2 + bh/2, 2);
    };

    drawKeyboard();

    // H5: 5-minute timeout, H7: wait-for-release debounce
    unsigned long startTime = millis();
    while (millis() - startTime < 300000) {
      if (!_touch) { delay(50); continue; }

      int tx, ty;
      if (!_touch->getTouch(&tx, &ty)) {
        delay(30);
        continue;
      }

      int btnY2 = kbY + keyRows * keyH + 4;
      int bw = 80, bh = 28;

      // Backspace
      if (TouchDriver::inRect(tx, ty, 10, btnY2, bw, bh)) {
        if (input.length() > 0) input.remove(input.length() - 1);
        drawKeyboard();
        // Wait for release
        while (_touch->getTouch(&tx, &ty)) { delay(20); }
        delay(150);
        continue;
      }
      // OK
      if (TouchDriver::inRect(tx, ty, Theme::SCREEN_W/2 - bw/2, btnY2, bw, bh)) {
        if (input.length() > 0) {
          String newPath = dir + input + ext;
          sd.renameFile(oldPath.c_str(), newPath.c_str());
        }
        _viewing = false;
        _viewingIndex = -1;
        draw(tft, sd);
        return;
      }
      // Cancel
      if (TouchDriver::inRect(tx, ty, Theme::SCREEN_W - 10 - bw, btnY2, bw, bh)) {
        _viewImage(tft, sd, _viewingIndex);
        return;
      }

      // Key press
      bool keyPressed = false;
      for (int r = 0; r < keyRows && !keyPressed; r++) {
        for (int c = 0; c < keyCols && !keyPressed; c++) {
          int kx = kbX + c * keyW;
          int ky = kbY + r * keyH;
          if (TouchDriver::inRect(tx, ty, kx, ky, keyW, keyH)) {
            if (input.length() < 24) {
              char ch = keys[r][c];
              input += ch;
            }
            drawKeyboard();
            // Wait for release
            while (_touch->getTouch(&tx, &ty)) { delay(20); }
            delay(150);
            keyPressed = true;
          }
        }
      }
      if (!keyPressed) delay(30);
    }
    // Timeout — cancel
    _viewImage(tft, sd, _viewingIndex);
  }

  void _drawNoSD(TFT_eSPI &tft) {
    int cx = Theme::SCREEN_W / 2;
    int cy = Theme::STATUS_BAR_H + Theme::CONTENT_H / 2;
    Theme::drawIcon(tft, cx, cy - 24, 24, "!", Theme::ACCENT_ORANGE);
    tft.setTextDatum(TC_DATUM);
    tft.setTextColor(Theme::TEXT_SECONDARY, Theme::BG_DARK);
    tft.drawString("SD Card Required", cx, cy + 16, 2);
    tft.setTextColor(Theme::TEXT_DISABLED, Theme::BG_DARK);
    tft.drawString("Insert SD card with images", cx, cy + 40, 1);
  }

  void _drawNoImages(TFT_eSPI &tft) {
    int cx = Theme::SCREEN_W / 2;
    int cy = Theme::STATUS_BAR_H + Theme::CONTENT_H / 2;
    Theme::drawIcon(tft, cx, cy - 24, 24, "I", Theme::ACCENT_BLUE);
    tft.setTextDatum(TC_DATUM);
    tft.setTextColor(Theme::TEXT_SECONDARY, Theme::BG_DARK);
    tft.drawString("No Images Found", cx, cy + 16, 2);
    tft.setTextColor(Theme::TEXT_DISABLED, Theme::BG_DARK);
    tft.drawString("Add .jpg or .png files to", cx, cy + 40, 1);
    tft.drawString("/images folder on SD card", cx, cy + 54, 1);
  }

  void _drawGalleryList(TFT_eSPI &tft) {
    int mx = Theme::CARD_MARGIN;
    int y = Theme::CONTENT_Y + 4;
    int cardW = Theme::SCREEN_W - mx * 2;

    tft.fillRect(0, Theme::STATUS_BAR_H, Theme::SCREEN_W, Theme::CONTENT_H,
                 Theme::BG_DARK);

    tft.setTextDatum(TL_DATUM);
    tft.setTextColor(Theme::TEXT_PRIMARY, Theme::BG_DARK);
    char header[32];
    snprintf(header, sizeof(header), "Gallery (%d)", _imageCount);
    tft.drawString(header, mx + 4, y, 2);

    // Capture button (right side of header)
    _capBtnX = Theme::SCREEN_W - mx - _capBtnW;
    _capBtnY = y - 2;
    if (_camera && _camera->initialized) {
      Theme::drawButton(tft, _capBtnX, _capBtnY, _capBtnW, _capBtnH,
                        "Capture", Theme::ACCENT_GREEN, Theme::BG_DARK, true);
    }

    y += 24;
    _listStartY = y;

    int availH = NavBar::BAR_Y - y - 36;
    _visibleCount = availH / (_rowH + 2);
    if (_visibleCount > _imageCount - _scrollOffset)
      _visibleCount = _imageCount - _scrollOffset;

    for (int i = 0; i < _visibleCount; i++) {
      int idx = _scrollOffset + i;
      bool even = (i % 2 == 0);
      uint16_t bg = even ? Theme::BG_CARD : Theme::BG_CARD_ALT;

      tft.fillRoundRect(mx, y, cardW, _rowH, 4, bg);

      tft.setTextDatum(ML_DATUM);
      tft.setTextColor(Theme::ACCENT_TEAL, bg);
      char idxStr[8];
      snprintf(idxStr, sizeof(idxStr), "%d", idx + 1);
      tft.drawString(idxStr, mx + 8, y + _rowH / 2, 2);

      String name = _basename(_imagePaths[idx]);
      String lower = name;
      lower.toLowerCase();
      bool isJpg = lower.endsWith(".jpg") || lower.endsWith(".jpeg");
      uint16_t iconColor = isJpg ? Theme::ACCENT_ORANGE : Theme::ACCENT_BLUE;
      const char *ext = isJpg ? "J" : "P";
      tft.fillRoundRect(mx + 28, y + 6, 24, 24, 4, iconColor);
      tft.setTextDatum(MC_DATUM);
      tft.setTextColor(Theme::TEXT_PRIMARY, iconColor);
      tft.drawString(ext, mx + 40, y + 18, 2);

      tft.setTextDatum(ML_DATUM);
      tft.setTextColor(Theme::TEXT_PRIMARY, bg);
      if (name.length() > 22)
        name = name.substring(0, 19) + "...";
      tft.drawString(name.c_str(), mx + 58, y + _rowH / 2, 2);

      y += _rowH + 2;
    }

    y += 4;
    _navBtnY = y;
    _prevBtnX = mx + 6;
    _nextBtnX = Theme::SCREEN_W - mx - 6 - _navBtnW;

    int totalPages = (_imageCount + _visibleCount - 1) / max(_visibleCount, 1);
    int curPage = _scrollOffset / max(_visibleCount, 1) + 1;

    Theme::drawButton(tft, _prevBtnX, _navBtnY, _navBtnW, _navBtnH, "< Prev",
                      Theme::BG_CARD_ALT, Theme::TEXT_SECONDARY,
                      _scrollOffset > 0);
    Theme::drawButton(tft, _nextBtnX, _navBtnY, _navBtnW, _navBtnH, "Next >",
                      Theme::BG_CARD_ALT, Theme::TEXT_SECONDARY,
                      _scrollOffset + _visibleCount < _imageCount);

    tft.setTextDatum(TC_DATUM);
    tft.setTextColor(Theme::TEXT_DISABLED, Theme::BG_DARK);
    char pageStr[12];
    snprintf(pageStr, sizeof(pageStr), "%d / %d", curPage, totalPages);
    tft.drawString(pageStr, Theme::SCREEN_W / 2, _navBtnY + 6, 1);
  }

  // --- Display an image fullscreen ---
  void _viewImage(TFT_eSPI &tft, SDManager &sd, int index) {
    _viewing = true;
    _viewingIndex = index;

    // Show loading in portrait
    tft.setRotation(0);
    tft.fillScreen(Theme::BG_DARK);
    tft.setTextDatum(MC_DATUM);
    tft.setTextColor(Theme::TEXT_SECONDARY, Theme::BG_DARK);
    tft.drawString("Loading...", 160, 240, 2);

    String path = _imagePaths[index];
    String lower = path;
    lower.toLowerCase();

    Serial.printf("[Gallery] Opening: %s (rot=%d, zoom=%d)\n",
                  path.c_str(), _viewRotation, _viewZoom);

    // Apply image rotation via TFT rotation
    // Map: viewRotation 0→tft0, 90CW→tft3, 180→tft2, 270CW→tft1
    int tftRot = 0;
    switch (_viewRotation) {
      case 0:   tftRot = 0; break;
      case 90:  tftRot = 3; break;
      case 180: tftRot = 2; break;
      case 270: tftRot = 1; break;
    }
    tft.setRotation(tftRot);
    tft.fillScreen(Theme::BG_DARK);

    bool ok = false;
    if (lower.endsWith(".jpg") || lower.endsWith(".jpeg")) {
      ok = _decodeJPEG(tft, path.c_str());
    } else if (lower.endsWith(".png")) {
      // PNG: load into PSRAM then decode with manual scaling
      ok = _decodePNG(tft, sd, path.c_str());
    } else {
      _drawError(tft, "Unsupported format", "Use JPG or PNG");
      return;
    }

    if (!ok) {
      _drawError(tft, "Decode failed", "Try converting to JPG");
      return;
    }

    // Restore portrait for toolbar overlay
    tft.setRotation(0);

    // ---- Bottom bar: [◀] [▶] [filename] [Back] [Ren] [Del] ----
    int barY = Theme::SCREEN_H - 26;
    tft.fillRect(0, barY, Theme::SCREEN_W, 26, Theme::BG_STATUS);

    _vBtnY = barY + 2;
    _vBtnW = 36;
    _vBtnH = 22;

    // Rotate CCW
    _vRotLBtnX = 2;
    tft.fillRoundRect(_vRotLBtnX, _vBtnY, _vBtnW, _vBtnH, 3, Theme::ACCENT_PURPLE);
    tft.setTextDatum(MC_DATUM);
    tft.setTextColor(Theme::TEXT_PRIMARY, Theme::ACCENT_PURPLE);
    tft.drawString("<R", _vRotLBtnX + _vBtnW/2, _vBtnY + _vBtnH/2, 1);

    // Rotate CW
    _vRotRBtnX = _vRotLBtnX + _vBtnW + 2;
    tft.fillRoundRect(_vRotRBtnX, _vBtnY, _vBtnW, _vBtnH, 3, Theme::ACCENT_PURPLE);
    tft.setTextColor(Theme::TEXT_PRIMARY, Theme::ACCENT_PURPLE);
    tft.drawString("R>", _vRotRBtnX + _vBtnW/2, _vBtnY + _vBtnH/2, 1);

    // Filename
    int nameX = _vRotRBtnX + _vBtnW + 4;
    tft.setTextDatum(ML_DATUM);
    tft.setTextColor(Theme::TEXT_DISABLED, Theme::BG_STATUS);
    String name = _basename(path);
    if (name.length() > 10) name = name.substring(0, 7) + "..";
    tft.drawString(name.c_str(), nameX, barY + 13, 1);

    // Action buttons (right side)
    _vDelBtnX = Theme::SCREEN_W - _vBtnW - 2;
    _vRenBtnX = _vDelBtnX - _vBtnW - 2;
    _vCloseBtnX = _vRenBtnX - _vBtnW - 2;

    // Back
    tft.fillRoundRect(_vCloseBtnX, _vBtnY, _vBtnW, _vBtnH, 3, Theme::BG_CARD);
    tft.setTextDatum(MC_DATUM);
    tft.setTextColor(Theme::TEXT_SECONDARY, Theme::BG_CARD);
    tft.drawString("X", _vCloseBtnX + _vBtnW/2, _vBtnY + _vBtnH/2, 1);

    // Rename
    tft.fillRoundRect(_vRenBtnX, _vBtnY, _vBtnW, _vBtnH, 3, Theme::ACCENT_BLUE);
    tft.setTextColor(Theme::TEXT_PRIMARY, Theme::ACCENT_BLUE);
    tft.drawString("Ren", _vRenBtnX + _vBtnW/2, _vBtnY + _vBtnH/2, 1);

    // Delete
    tft.fillRoundRect(_vDelBtnX, _vBtnY, _vBtnW, _vBtnH, 3, Theme::ACCENT_RED);
    tft.setTextColor(Theme::TEXT_PRIMARY, Theme::ACCENT_RED);
    tft.drawString("Del", _vDelBtnX + _vBtnW/2, _vBtnY + _vBtnH/2, 1);

    // ---- Top overlay: Zoom buttons + rotation/zoom info ----
    _vZoomOutX = Theme::SCREEN_W - _vBtnW - 2;
    _vZoomInX = _vZoomOutX - _vBtnW - 2;

    tft.fillRoundRect(_vZoomInX, 4, _vBtnW, _vBtnH, 3, Theme::ACCENT_GREEN);
    tft.setTextColor(Theme::TEXT_PRIMARY, Theme::ACCENT_GREEN);
    tft.drawString("+", _vZoomInX + _vBtnW/2, 4 + _vBtnH/2, 2);

    tft.fillRoundRect(_vZoomOutX, 4, _vBtnW, _vBtnH, 3, Theme::ACCENT_ORANGE);
    tft.setTextColor(Theme::TEXT_PRIMARY, Theme::ACCENT_ORANGE);
    tft.drawString("-", _vZoomOutX + _vBtnW/2, 4 + _vBtnH/2, 2);

    // Zoom/rotation indicator
    if (_viewZoom > 1 || _viewRotation != 0) {
      char info[24];
      snprintf(info, sizeof(info), "%dx R%d", _viewZoom, _viewRotation);
      tft.setTextDatum(TL_DATUM);
      tft.setTextColor(Theme::ACCENT_GREEN, Theme::BG_DARK);
      tft.drawString(info, 4, 6, 1);
    }
  }

  // ============================================================
  //  JPEG: Stream from SD with built-in scaling
  // ============================================================
  bool _decodeJPEG(TFT_eSPI &tft, const char *path) {
    JPEGDEC jpeg;
    if (!jpeg.open(path, _jpegOpen, _jpegClose, _jpegRead, _jpegSeek,
                   _jpegDrawCB)) {
      Serial.println("[Gallery] JPEG open failed");
      return false;
    }

    int imgW = jpeg.getWidth();
    int imgH = jpeg.getHeight();
    Serial.printf("[Gallery] JPEG: %dx%d (rot=%d, zoom=%d)\n",
                  imgW, imgH, _viewRotation, _viewZoom);

    // Use dynamic screen dims (adapts to TFT rotation)
    int dispW = tft.width();
    int dispH = tft.height();

    // For 90/270 rotation, the effective display orientation swaps
    int fitW = dispW;
    int fitH = dispH;
    if (_viewRotation == 90 || _viewRotation == 270) {
      // When rotated 90/270, landscape image fits better portrait-wise
      // We still decode normally but the fit target considers rotation
    }

    // Target pixel size = display / zoom (we want more detail when zoomed)
    int targetW = (fitW * _viewZoom);
    int targetH = (fitH * _viewZoom);

    // Pick JPEGDEC scale — allow 1.5x overflow (TFT clips automatically)
    // Use targetW/targetH which include zoom multiplier
    int scale = 0;
    int scaledW = imgW;
    int scaledH = imgH;
    int maxW = targetW * 3 / 2;  // zoom-aware + 50% overflow
    int maxH = targetH * 3 / 2;
    while ((scaledW > maxW || scaledH > maxH) && scale < 3) {
      scale++;
      scaledW = imgW >> scale;
      scaledH = imgH >> scale;
    }

    _decodedW = scaledW;
    _decodedH = scaledH;

    // Calculate display offset (center, then apply pan)
    _imgOffsetX = (dispW - scaledW) / 2 + _panX;
    _imgOffsetY = (dispH - scaledH) / 2 + _panY;

    // Clamp pan so image doesn't go completely off screen
    if (scaledW > dispW) {
      if (_imgOffsetX > 0) { _imgOffsetX = 0; _panX = -(dispW - scaledW)/2; }
      if (_imgOffsetX + scaledW < dispW) { _imgOffsetX = dispW - scaledW; _panX = _imgOffsetX - (dispW - scaledW)/2; }
    }
    if (scaledH > dispH) {
      if (_imgOffsetY > 0) { _imgOffsetY = 0; _panY = -(dispH - scaledH)/2; }
      if (_imgOffsetY + scaledH < dispH) { _imgOffsetY = dispH - scaledH; _panY = _imgOffsetY - (dispH - scaledH)/2; }
    }

    jpeg.setPixelType(RGB565_BIG_ENDIAN);
    int scaleVal = 0;
    switch (scale) {
    case 0: scaleVal = 0; break;
    case 1: scaleVal = JPEG_SCALE_HALF; break;
    case 2: scaleVal = JPEG_SCALE_QUARTER; break;
    case 3: scaleVal = JPEG_SCALE_EIGHTH; break;
    }

    bool ok = jpeg.decode(0, 0, scaleVal);
    jpeg.close();
    Serial.printf("[Gallery] JPEG decode: %s (%dx%d, scale 1/%d, zoom %dx)\n",
                  ok ? "OK" : "FAIL", scaledW, scaledH, 1 << scale, _viewZoom);
    return ok;
  }

  // ============================================================
  //  PNG: Decode in a separate FreeRTOS task (large PSRAM stack)
  // ============================================================
  // PNGdec's zlib decompressor uses ~15-20KB of stack.
  // We run it in a separate task with 64KB stack from PSRAM.

  struct PngTaskParams {
    const char *path;
    SDManager *sd;
    bool useRAM; // true = openRAM, false = streaming
    uint8_t *buffer;
    int bufferSize;
    int imgWidth; // PNG width for line buffer allocation
    volatile bool done;
    volatile bool ok;
  };

  static void _pngDecodeTask(void *param) {
    PngTaskParams *p = (PngTaskParams *)param;

    // PNG struct is ~65KB+ - allocate from PSRAM heap
    PNG *png = (PNG *)ps_malloc(sizeof(PNG));
    if (!png) {
      Serial.println("[Gallery] PNG ps_malloc failed!");
      p->ok = false;
      p->done = true;
      vTaskDelete(NULL);
      return;
    }

    int rc;
    if (p->useRAM && p->buffer) {
      rc = png->openRAM(p->buffer, p->bufferSize, _pngDrawCB);
    } else {
      rc = png->open(p->path, _pngOpen, _pngClose, _pngRead, _pngSeek,
                     _pngDrawCB);
    }

    if (rc == PNG_SUCCESS) {
      rc = png->decode(NULL, 0);
      png->close();
      p->ok = (rc == PNG_SUCCESS);
      Serial.printf("[Gallery] PNG task decode: %s\n", p->ok ? "OK" : "FAIL");
    } else {
      Serial.printf("[Gallery] PNG task open failed: %d\n", rc);
      p->ok = false;
    }

    free(png);
    p->done = true;
    vTaskDelete(NULL);
  }

  bool _decodePNG(TFT_eSPI &tft, SDManager &sd, const char *path) {
    // Read PNG header to get dimensions
    int pngW = 0, pngH = 0;
    if (!_readPngDimensions(path, &pngW, &pngH)) {
      Serial.println("[Gallery] Can't read PNG header");
      _drawError(tft, "Can't read PNG", "Invalid file");
      return true;
    }

    Serial.printf("[Gallery] PNG header: %dx%d\n", pngW, pngH);

    // Calculate scale factor to fit screen
    int dispW = Theme::SCREEN_W;
    int dispH = Theme::SCREEN_H - 28;

    _pngScale = 1;
    while ((pngW / _pngScale > dispW) || (pngH / _pngScale > dispH)) {
      _pngScale++;
    }
    _pngScaledW = pngW / _pngScale;
    _pngScaledH = pngH / _pngScale;

    _imgOffsetX = (dispW - _pngScaledW) / 2;
    _imgOffsetY = (dispH - _pngScaledH) / 2;
    if (_imgOffsetX < 0)
      _imgOffsetX = 0;
    if (_imgOffsetY < 0)
      _imgOffsetY = 0;

    Serial.printf("[Gallery] PNG scale: 1/%d -> %dx%d, offset(%d,%d)\n",
                  _pngScale, _pngScaledW, _pngScaledH, _imgOffsetX,
                  _imgOffsetY);

    // Try to load into PSRAM (for faster decode)
    PngTaskParams params;
    params.path = path;
    params.sd = &sd;
    params.buffer = nullptr;
    params.bufferSize = 0;
    params.imgWidth = pngW;
    params.done = false;
    params.ok = false;

    int fileSize = sd.readFileRaw(path, &params.buffer);
    if (fileSize > 0 && params.buffer) {
      params.useRAM = true;
      params.bufferSize = fileSize;
      Serial.printf("[Gallery] PNG loaded to PSRAM: %d bytes\n", fileSize);
    } else {
      params.useRAM = false;
      Serial.println("[Gallery] PNG streaming mode");
    }

    // Launch decode task with 64KB stack
    BaseType_t ret =
        xTaskCreateUniversal(_pngDecodeTask, // Task function
                             "pngDec",       // Name
                             65536,          // Stack size (64KB)
                             &params,        // Parameters
                             1,              // Priority (same as loop)
                             NULL,           // Task handle (don't need)
                             1 // Core 1 (same as loop, for TFT access)
        );

    if (ret != pdPASS) {
      Serial.println("[Gallery] Failed to create PNG task!");
      if (params.buffer)
        free(params.buffer);
      return false;
    }

    // Wait for task to complete
    while (!params.done) {
      delay(10);
    }

    if (params.buffer)
      free(params.buffer);

    return params.ok;
  }

  // ============================================================
  //  Helpers
  // ============================================================

  // Read PNG IHDR to get dimensions without opening decoder
  bool _readPngDimensions(const char *path, int *w, int *h) {
    fs::File f = SD_MMC.open(path, FILE_READ);
    if (!f)
      return false;
    uint8_t hdr[24];
    if (f.read(hdr, 24) != 24) {
      f.close();
      return false;
    }
    f.close();
    if (hdr[0] != 0x89 || hdr[1] != 'P' || hdr[2] != 'N' || hdr[3] != 'G')
      return false;
    *w = (hdr[16] << 24) | (hdr[17] << 16) | (hdr[18] << 8) | hdr[19];
    *h = (hdr[20] << 24) | (hdr[21] << 16) | (hdr[22] << 8) | hdr[23];
    return true;
  }

  void _drawError(TFT_eSPI &tft, const char *msg,
                  const char *subtitle = "Tap to go back") {
    tft.fillScreen(Theme::BG_DARK);
    tft.setTextDatum(MC_DATUM);
    tft.setTextColor(Theme::ACCENT_RED, Theme::BG_DARK);
    tft.drawString(msg, Theme::SCREEN_W / 2, Theme::SCREEN_H / 2, 2);
    tft.setTextColor(Theme::TEXT_DISABLED, Theme::BG_DARK);
    tft.drawString(subtitle, Theme::SCREEN_W / 2, Theme::SCREEN_H / 2 + 24, 1);
    tft.drawString("Tap to go back", Theme::SCREEN_W / 2,
                   Theme::SCREEN_H / 2 + 42, 1);
  }
};
