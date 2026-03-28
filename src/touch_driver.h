#pragma once
#include <Arduino.h>
#include <algorithm>

// ============================================================
//  TOUCH DRIVER - Bit-banged XPT2046 (Portrait Mode)
// ============================================================
// Pin definitions come from platformio.ini build flags.

// --- Calibration (Proven values) ---
#define CALIB_X_MIN  200
#define CALIB_X_MAX  3900
#define CALIB_Y_MIN  3950
#define CALIB_Y_MAX  200

class TouchDriver {
public:
  void begin() {
    pinMode(T_CS_PIN, OUTPUT);
    pinMode(T_CLK_PIN, OUTPUT);
    pinMode(T_MOSI_PIN, OUTPUT);
    pinMode(T_MISO_PIN, INPUT);
    digitalWrite(T_CS_PIN, HIGH);
    digitalWrite(T_CLK_PIN, LOW);
    digitalWrite(T_MOSI_PIN, LOW);
    _lastTouchTime = 0;
  }

  // Returns true if touch detected. Coordinates mapped to portrait screen (320×480).
  bool getTouch(int *x, int *y) {
    uint16_t rawZ = readRaw(0xB1);

    if (rawZ > 100 && rawZ < 4000) {
      int rawX = readSmooth(0xD1);
      int rawY = readSmooth(0x91);

      // Portrait mode (rotation 0): remap from landscape calibration
      // In landscape (rotation 1): rawY→screenX(0-480), rawX→screenY(320-0)
      // In portrait  (rotation 0): axes swap relative to display
      *x = map(rawX, CALIB_X_MIN, CALIB_X_MAX, 0, 320);
      *y = map(rawY, CALIB_Y_MIN, CALIB_Y_MAX, 0, 480);

      *x = constrain(*x, 0, 319);
      *y = constrain(*y, 0, 479);

      _lastTouchTime = millis();

      // Debug output (uncomment to calibrate)
      // Serial.printf("[Touch Raw] rawX=%d rawY=%d -> screen x=%d y=%d\n", rawX, rawY, *x, *y);

      return true;
    }
    return false;
  }

  // Debounced touch — returns true only once per tap
  bool getTap(int *x, int *y, unsigned long debounceMs = 250) {
    if (getTouch(x, y)) {
      unsigned long now = millis();
      if (now - _lastTapTime > debounceMs) {
        _lastTapTime = now;
        return true;
      }
    }
    return false;
  }

  // Check if a point is within a rectangular region
  static bool inRect(int tx, int ty, int rx, int ry, int rw, int rh) {
    return (tx >= rx && tx <= rx + rw && ty >= ry && ty <= ry + rh);
  }

  unsigned long lastTouchTime() const { return _lastTouchTime; }

private:
  unsigned long _lastTouchTime = 0;
  unsigned long _lastTapTime = 0;

  int readRaw(uint8_t cmd) {
    int result = 0;
    digitalWrite(T_CS_PIN, LOW);
    for (int i = 0; i < 8; i++) {
      digitalWrite(T_MOSI_PIN, (cmd & 0x80) ? HIGH : LOW);
      digitalWrite(T_CLK_PIN, HIGH);
      digitalWrite(T_CLK_PIN, LOW);
      cmd <<= 1;
    }
    digitalWrite(T_CLK_PIN, HIGH);
    digitalWrite(T_CLK_PIN, LOW);
    for (int i = 0; i < 12; i++) {
      result <<= 1;
      digitalWrite(T_CLK_PIN, HIGH);
      if (digitalRead(T_MISO_PIN)) result++;
      digitalWrite(T_CLK_PIN, LOW);
    }
    digitalWrite(T_CS_PIN, HIGH);
    return result;
  }

  // 8 samples, trim top/bottom 2, average middle 4
  int readSmooth(uint8_t cmd) {
    int samples[8];
    for (int i = 0; i < 8; i++) {
      samples[i] = readRaw(cmd);
    }
    std::sort(samples, samples + 8);
    long sum = 0;
    for (int i = 2; i < 6; i++) {
      sum += samples[i];
    }
    return sum / 4;
  }
};
