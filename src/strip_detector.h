#pragma once
#include <Arduino.h>
#include "esp_camera.h"

// ============================================================
//  STRIP DETECTOR - Auto-crop test strip from captured frames
// ============================================================
//
// Algorithm: Column-brightness profiling on RGB565 buffer.
//   1. Scan column brightness across center 50% of rows
//   2. Find horizontal strip edges via brightness threshold
//   3. Scan row brightness within detected strip columns
//   4. Find vertical strip edges
//   5. Inset margins to exclude green holder bleed
//   6. Crop region and encode to JPEG via fmt2jpg()
//
// Assumptions:
//   - Dark/black background on sides
//   - Green strip holder channel in center
//   - White test strip inside the holder
//   - Strip is roughly centered (~20-80% of frame width)

class StripDetector {
public:
  struct StripBounds {
    int left = 0, right = 0, top = 0, bottom = 0;
    bool valid = false;
    int width()  const { return right - left; }
    int height() const { return bottom - top; }
  };

  // Detect strip boundaries in an RGB565 frame
  static StripBounds detect(const uint16_t *pixels, int srcW, int srcH) {
    StripBounds b;

    Serial.printf("[Strip] Scanning %dx%d frame...\n", srcW, srcH);

    // --- Column brightness profile ---
    // Sample center 50% of rows, every 8th row for speed
    int *colBright = (int *)calloc(srcW, sizeof(int));
    if (!colBright) { Serial.println("[Strip] alloc fail"); return b; }

    int yStart = srcH / 4;
    int yEnd   = srcH * 3 / 4;

    for (int x = 0; x < srcW; x++) {
      long sum = 0;
      int count = 0;
      for (int y = yStart; y < yEnd; y += 8) {
        sum += _lum(pixels[y * srcW + x]);
        count++;
      }
      colBright[x] = sum / max(count, 1);
    }

    // --- Find horizontal strip bounds ---
    int scanL = srcW * 20 / 100;
    int scanR = srcW * 80 / 100;
    int maxB = 0, minB = 255;
    for (int x = scanL; x < scanR; x++) {
      if (colBright[x] > maxB) maxB = colBright[x];
      if (colBright[x] < minB) minB = colBright[x];
    }

    int thresh = (maxB + minB) / 2;
    if (maxB - minB < 30) {
      Serial.printf("[Strip] Low contrast (%d–%d), no strip\n", minB, maxB);
      free(colBright);
      return b;
    }

    // Left edge: scan from left → center
    b.left = srcW / 2;
    for (int x = scanL; x < srcW / 2; x++) {
      if (colBright[x] > thresh) { b.left = x; break; }
    }
    // Right edge: scan from right → center
    b.right = srcW / 2;
    for (int x = scanR; x > srcW / 2; x--) {
      if (colBright[x] > thresh) { b.right = x; break; }
    }
    free(colBright);

    // Inset horizontal margins (exclude green edge bleed)
    int hMargin = max(5, (b.right - b.left) / 8);
    b.left  += hMargin;
    b.right -= hMargin;
    if (b.width() < 20) {
      Serial.println("[Strip] Too narrow after inset");
      return b;
    }

    // --- Row brightness profile within strip columns ---
    int *rowBright = (int *)calloc(srcH, sizeof(int));
    if (!rowBright) return b;

    for (int y = 0; y < srcH; y++) {
      long sum = 0;
      int count = 0;
      for (int x = b.left; x <= b.right; x += 4) {
        sum += _lum(pixels[y * srcW + x]);
        count++;
      }
      rowBright[y] = sum / max(count, 1);
    }

    int rowMax = 0, rowMin = 255;
    for (int y = 0; y < srcH; y++) {
      if (rowBright[y] > rowMax) rowMax = rowBright[y];
      if (rowBright[y] < rowMin) rowMin = rowBright[y];
    }

    // Bias threshold low to keep more of the strip
    int rowThresh = (rowMax * 2 + rowMin) / 3;

    b.top = 0;
    for (int y = 0; y < srcH; y++) {
      if (rowBright[y] > rowThresh) { b.top = y; break; }
    }
    b.bottom = srcH - 1;
    for (int y = srcH - 1; y > 0; y--) {
      if (rowBright[y] > rowThresh) { b.bottom = y; break; }
    }
    free(rowBright);

    // Vertical inset
    int vMargin = max(3, (b.bottom - b.top) / 20);
    b.top    += vMargin;
    b.bottom -= vMargin;

    if (b.height() < 20) {
      Serial.println("[Strip] Too short after inset");
      return b;
    }

    b.valid = true;
    Serial.printf("[Strip] Bounds: L=%d R=%d T=%d B=%d → %dx%d\n",
                  b.left, b.right, b.top, b.bottom,
                  b.width(), b.height());
    return b;
  }

  // Crop detected strip and encode to JPEG
  static bool cropToJpeg(const uint8_t *rgb565, int srcW,
                         const StripBounds &bounds,
                         uint8_t **jpgBuf, size_t *jpgLen,
                         int quality = 95) {
    if (!bounds.valid) return false;

    int cropW = bounds.width();
    int cropH = bounds.height();
    size_t cropBytes = cropW * cropH * 2;

    // Allocate crop buffer in PSRAM
    uint8_t *crop = (uint8_t *)ps_malloc(cropBytes);
    if (!crop) crop = (uint8_t *)malloc(cropBytes);
    if (!crop) {
      Serial.println("[Strip] Crop buffer alloc FAILED");
      return false;
    }

    // Copy rows from source
    for (int y = 0; y < cropH; y++) {
      int srcY = bounds.top + y;
      const uint8_t *srcRow = rgb565 + (srcY * srcW + bounds.left) * 2;
      memcpy(crop + y * cropW * 2, srcRow, cropW * 2);
    }

    // Encode to JPEG
    bool ok = fmt2jpg(crop, cropBytes, cropW, cropH,
                      PIXFORMAT_RGB565, quality, jpgBuf, jpgLen);
    free(crop);

    if (ok) {
      Serial.printf("[Strip] JPEG: %d bytes (%dx%d q%d)\n",
                    (int)*jpgLen, cropW, cropH, quality);
    } else {
      Serial.println("[Strip] JPEG encode FAILED");
    }
    return ok;
  }

private:
  // Fast luminance from RGB565 pixel (0–255 range)
  static inline int _lum(uint16_t pixel) {
    int r = ((pixel >> 11) & 0x1F) << 3;  // 5-bit → 8-bit
    int g = ((pixel >> 5)  & 0x3F) << 2;  // 6-bit → 8-bit
    int b = (pixel & 0x1F) << 3;           // 5-bit → 8-bit
    return (r * 3 + g * 6 + b) / 10;
  }
};
