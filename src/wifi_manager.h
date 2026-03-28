#pragma once
#include <WiFi.h>
#include <Preferences.h>
#include <TFT_eSPI.h>
#include "theme.h"
#include "touch_driver.h"

// ============================================================
//  WiFi Manager - Scan, connect, on-screen keyboard
//  - Multi-WiFi credential storage (up to 8 networks)
//  - Auto-connect on boot to last connected network
//  - Auto-connect from saved passwords on network select
//  - Disconnect option
// ============================================================

class WifiManager {
public:
  bool isConnected() { return WiFi.status() == WL_CONNECTED; }
  String getSSID()   { return WiFi.SSID(); }
  String getIP()     { return WiFi.localIP().toString(); }

  // Disconnect from current WiFi
  void disconnect() {
    Serial.println("[WiFi] Disconnecting...");
    WiFi.disconnect(true);
    WiFi.mode(WIFI_OFF);
  }

  // Try saved credentials on boot — tries last connected first, then others
  void autoConnect() {
    Preferences prefs;
    prefs.begin("wifimgr", true);
    String lastSSID = prefs.getString("last_ssid", "");
    int count = prefs.getInt("count", 0);

    // Read all saved credentials in one block (M3)
    String savedSSIDs[8];
    String savedPasswords[8];
    for (int i = 0; i < count && i < 8; i++) {
      String key_s = "s" + String(i);
      String key_p = "p" + String(i);
      savedSSIDs[i] = prefs.getString(key_s.c_str(), "");
      savedPasswords[i] = prefs.getString(key_p.c_str(), "");
    }
    prefs.end();

    if (lastSSID.length() == 0 && count == 0) {
      Serial.println("[WiFi] No saved credentials");
      return;
    }

    WiFi.mode(WIFI_STA);

    // Try last connected first
    if (lastSSID.length() > 0) {
      for (int i = 0; i < count; i++) {
        if (savedSSIDs[i] == lastSSID && savedPasswords[i].length() > 0) {
          Serial.printf("[WiFi] Auto-connecting to: %s\n", lastSSID.c_str());
          WiFi.begin(lastSSID.c_str(), savedPasswords[i].c_str());
          unsigned long start = millis();
          while (WiFi.status() != WL_CONNECTED && millis() - start < 5000) {
            delay(100);
          }
          if (WiFi.status() == WL_CONNECTED) {
            Serial.printf("[WiFi] Connected! IP: %s\n", getIP().c_str());
            syncTime();  // M8: NTP sync
            return;
          }
          WiFi.disconnect();
          break;
        }
      }
    }

    // Try other saved networks
    for (int i = 0; i < count; i++) {
      if (savedSSIDs[i].length() > 0 && savedSSIDs[i] != lastSSID) {
        Serial.printf("[WiFi] Trying: %s\n", savedSSIDs[i].c_str());
        WiFi.begin(savedSSIDs[i].c_str(), savedPasswords[i].c_str());
        unsigned long start = millis();
        while (WiFi.status() != WL_CONNECTED && millis() - start < 3000) {
          delay(100);
        }
        if (WiFi.status() == WL_CONNECTED) {
          Serial.printf("[WiFi] Connected! IP: %s\n", getIP().c_str());
          // Update last_ssid
          Preferences p2;
          p2.begin("wifimgr", false);
          p2.putString("last_ssid", savedSSIDs[i]);
          p2.end();
          syncTime();  // M8: NTP sync
          return;
        }
        WiFi.disconnect();
      }
    }
    Serial.println("[WiFi] Auto-connect failed");
    WiFi.mode(WIFI_OFF);
  }

  // M8: Sync time via NTP after WiFi connects
  void syncTime() {
    if (WiFi.status() != WL_CONNECTED) return;
    configTime(19800, 0, "pool.ntp.org", "time.nist.gov");  // IST (+5:30)
    Serial.println("[WiFi] NTP time sync initiated");
  }

  // Reconnect to last saved WiFi (used after OTA cancel)
  void reconnect() {
    if (isConnected()) return;
    Preferences prefs;
    prefs.begin("wifimgr", true);
    String lastSSID = prefs.getString("last_ssid", "");
    prefs.end();
    if (lastSSID.length() == 0) return;

    String pass = _getSavedPassword(lastSSID);
    if (pass.length() == 0) return;

    Serial.printf("[WiFi] Reconnecting to: %s\n", lastSSID.c_str());
    WiFi.mode(WIFI_STA);
    WiFi.begin(lastSSID.c_str(), pass.c_str());
    unsigned long start = millis();
    while (WiFi.status() != WL_CONNECTED && millis() - start < 5000) {
      delay(100);
    }
    if (WiFi.status() == WL_CONNECTED) {
      Serial.printf("[WiFi] Reconnected! IP: %s\n", getIP().c_str());
    } else {
      Serial.println("[WiFi] Reconnect failed");
    }
  }

  // Fullscreen WiFi UI — blocking until user connects or cancels
  void showWiFiUI(TFT_eSPI &tft, TouchDriver *touch) {
    _tft = &tft;
    _touch = touch;

    // Step 1: Scan networks
    if (!_showScanScreen()) return;  // user cancelled

    // Check if password already saved
    String savedPass = _getSavedPassword(_networks[_selectedIdx]);
    if (savedPass.length() > 0) {
      // Auto-connect with saved password
      strncpy(_password, savedPass.c_str(), 63);
      _password[63] = '\0';
      _passLen = strlen(_password);
      Serial.printf("[WiFi] Using saved password for: %s\n",
                    _networks[_selectedIdx].c_str());
      _showConnecting();
      return;
    }

    // Step 2: Keyboard for password
    if (!_showKeyboard()) return;    // user cancelled

    // Step 3: Connect
    _showConnecting();
  }

private:
  TFT_eSPI *_tft = nullptr;
  TouchDriver *_touch = nullptr;

  // Scan results
  static const int MAX_NETWORKS = 30;
  String _networks[MAX_NETWORKS];
  int32_t _rssi[MAX_NETWORKS];
  uint8_t _encType[MAX_NETWORKS];
  int _networkCount = 0;
  int _selectedIdx = -1;

  // Password
  char _password[64];
  int _passLen = 0;
  bool _shifted = false;
  bool _symbols = false;

  // Multi-WiFi NVS storage (max 8 networks)
  static const int MAX_SAVED = 8;

  String _getSavedPassword(const String &ssid) {
    Preferences prefs;
    prefs.begin("wifimgr", true);
    int count = prefs.getInt("count", 0);
    for (int i = 0; i < count; i++) {
      String key_s = "s" + String(i);
      String stored = prefs.getString(key_s.c_str(), "");
      if (stored == ssid) {
        String key_p = "p" + String(i);
        String pass = prefs.getString(key_p.c_str(), "");
        prefs.end();
        return pass;
      }
    }
    prefs.end();
    return "";
  }

  void _saveCredentials(const String &ssid, const String &pass) {
    Preferences prefs;
    prefs.begin("wifimgr", false);

    int count = prefs.getInt("count", 0);

    // Check if already saved — update password
    for (int i = 0; i < count; i++) {
      String key_s = "s" + String(i);
      String stored = prefs.getString(key_s.c_str(), "");
      if (stored == ssid) {
        String key_p = "p" + String(i);
        prefs.putString(key_p.c_str(), pass);
        prefs.putString("last_ssid", ssid);
        prefs.end();
        Serial.printf("[WiFi] Updated password for: %s\n", ssid.c_str());
        return;
      }
    }

    // Add new entry (circular if full)
    int idx = count < MAX_SAVED ? count : (count % MAX_SAVED);
    String key_s = "s" + String(idx);
    String key_p = "p" + String(idx);
    prefs.putString(key_s.c_str(), ssid);
    prefs.putString(key_p.c_str(), pass);
    if (count < MAX_SAVED) {
      prefs.putInt("count", count + 1);
    }
    prefs.putString("last_ssid", ssid);
    prefs.end();
    Serial.printf("[WiFi] Saved credentials for: %s (slot %d)\n", ssid.c_str(), idx);
  }

  // ============================================================
  //  SCAN SCREEN
  // ============================================================
  bool _showScanScreen() {
    _tft->fillScreen(Theme::BG_DARK);
    _tft->setTextDatum(TC_DATUM);
    _tft->setTextColor(Theme::ACCENT_BLUE, Theme::BG_DARK);
    _tft->drawString("WiFi Networks", 160, 10, 4);

    _tft->setTextColor(Theme::TEXT_DISABLED, Theme::BG_DARK);
    _tft->drawString("Scanning...", 160, 45, 2);

    // H3: Don't disconnect if already connected — scan works alongside STA
    WiFi.mode(WIFI_STA);
    delay(200);
    // scan(async=false, show_hidden=true, passive=false, max_ms=500, channel=0)
    int found = WiFi.scanNetworks(false, true, false, 500);

    // Deduplicate and sort by signal strength
    _networkCount = 0;
    for (int i = 0; i < found && _networkCount < MAX_NETWORKS; i++) {
      String ssid = WiFi.SSID(i);
      if (ssid.length() == 0) continue;  // skip hidden

      // Skip duplicates (keep strongest)
      bool dupe = false;
      for (int j = 0; j < _networkCount; j++) {
        if (_networks[j] == ssid) { dupe = true; break; }
      }
      if (dupe) continue;

      _networks[_networkCount] = ssid;
      _rssi[_networkCount] = WiFi.RSSI(i);
      _encType[_networkCount] = WiFi.encryptionType(i);
      _networkCount++;
    }
    WiFi.scanDelete();

    // Sort by signal strength (strongest first)
    for (int i = 0; i < _networkCount - 1; i++) {
      for (int j = i + 1; j < _networkCount; j++) {
        if (_rssi[j] > _rssi[i]) {
          std::swap(_networks[i], _networks[j]);
          std::swap(_rssi[i], _rssi[j]);
          std::swap(_encType[i], _encType[j]);
        }
      }
    }

    Serial.printf("[WiFi] Found %d unique networks\n", _networkCount);

    // Draw list
    _tft->fillRect(0, 40, 320, 400, Theme::BG_DARK);

    if (_networkCount == 0) {
      _tft->setTextColor(Theme::TEXT_SECONDARY, Theme::BG_DARK);
      _tft->drawString("No networks found", 160, 200, 2);
      delay(2000);
      return false;
    }

    int scrollOffset = 0;
    int maxVisible = 9;
    int itemH = 40;
    int listY = 45;

    _drawNetworkList(listY, itemH, maxVisible, scrollOffset);

    // Cancel button
    Theme::drawButton(*_tft, 80, 430, 160, 36, "CANCEL", Theme::ACCENT_RED,
                      Theme::BG_DARK, true);

    // Wait for selection — debounce 300ms for list taps
    while (true) {
      int tx, ty;
      if (_touch && _touch->getTap(&tx, &ty, 300)) {
        // Cancel
        if (ty > 420) {
          Serial.println("[WiFi] Scan cancelled");
          return false;
        }

        // Scroll up
        if (ty >= listY && ty < listY + 20 && scrollOffset > 0) {
          scrollOffset--;
          _drawNetworkList(listY, itemH, maxVisible, scrollOffset);
          continue;
        }

        // Scroll down
        if (ty > listY + maxVisible * itemH - 20 &&
            scrollOffset + maxVisible < _networkCount) {
          scrollOffset++;
          _drawNetworkList(listY, itemH, maxVisible, scrollOffset);
          continue;
        }

        // Network selection
        if (ty >= listY && ty < listY + maxVisible * itemH) {
          int idx = scrollOffset + (ty - listY) / itemH;
          if (idx >= 0 && idx < _networkCount) {
            _selectedIdx = idx;
            // Show saved indicator
            String saved = _getSavedPassword(_networks[idx]);
            Serial.printf("[WiFi] Selected: %s (%d dBm)%s\n",
                          _networks[idx].c_str(), _rssi[idx],
                          saved.length() > 0 ? " [SAVED]" : "");
            return true;
          }
        }
      }
    }
  }

  void _drawNetworkList(int listY, int itemH, int maxVisible, int scrollOffset) {
    _tft->fillRect(0, listY, 320, maxVisible * itemH, Theme::BG_DARK);

    int visible = min(maxVisible, _networkCount - scrollOffset);
    for (int i = 0; i < visible; i++) {
      int idx = scrollOffset + i;
      int y = listY + i * itemH;

      // Background stripe
      uint16_t bg = (i % 2 == 0) ? Theme::BG_CARD : Theme::BG_DARK;
      _tft->fillRect(4, y, 312, itemH - 2, bg);

      // Signal strength bars (right side)
      _drawSignalBars(280, y + 8, _rssi[idx]);

      // Saved indicator (star)
      String savedPass = _getSavedPassword(_networks[idx]);
      if (savedPass.length() > 0) {
        _tft->setTextDatum(TL_DATUM);
        _tft->setTextColor(Theme::ACCENT_GREEN, bg);
        _tft->drawString("*", 268, y + 4, 2);
      }

      // SSID name
      _tft->setTextDatum(TL_DATUM);
      _tft->setTextColor(Theme::TEXT_PRIMARY, bg);
      String ssid = _networks[idx];
      if (ssid.length() > 20) ssid = ssid.substring(0, 20) + "..";
      _tft->drawString(ssid, 12, y + 4, 2);

      // RSSI info
      _tft->setTextColor(Theme::TEXT_DISABLED, bg);
      char info[32];
      snprintf(info, sizeof(info), "%d dBm", _rssi[idx]);
      _tft->drawString(info, 12, y + 24, 1);

      // Open/locked
      bool open = (_encType[idx] == WIFI_AUTH_OPEN);
      _tft->setTextColor(open ? Theme::ACCENT_GREEN : Theme::TEXT_DISABLED, bg);
      _tft->drawString(open ? "Open" : "Locked", 80, y + 24, 1);
    }

    // Scroll indicators
    if (scrollOffset > 0) {
      _tft->setTextDatum(TC_DATUM);
      _tft->setTextColor(Theme::ACCENT_BLUE, Theme::BG_DARK);
      _tft->drawString("^ MORE ^", 160, listY - 2, 1);
    }
    if (scrollOffset + maxVisible < _networkCount) {
      _tft->setTextDatum(TC_DATUM);
      _tft->setTextColor(Theme::ACCENT_BLUE, Theme::BG_DARK);
      _tft->drawString("v MORE v", 160, listY + visible * itemH, 1);
    }
  }

  void _drawSignalBars(int x, int y, int32_t rssi) {
    int bars = 1;
    if (rssi > -60) bars = 4;
    else if (rssi > -70) bars = 3;
    else if (rssi > -80) bars = 2;

    for (int b = 0; b < 4; b++) {
      int bh = 6 + b * 4;
      uint16_t color = (b < bars) ? Theme::ACCENT_GREEN : Theme::rgb(60, 60, 60);
      _tft->fillRect(x + b * 7, y + (22 - bh), 5, bh, color);
    }
  }

  // ============================================================
  //  ON-SCREEN KEYBOARD (debounce 250ms per key)
  // ============================================================
  bool _showKeyboard() {
    _passLen = 0;
    _password[0] = '\0';
    _shifted = false;
    _symbols = false;

    _drawKeyboardScreen();

    unsigned long lastKeyTime = 0;
    const unsigned long KEY_DEBOUNCE = 250;  // ms between key presses

    while (true) {
      int tx, ty;
      if (_touch && _touch->getTouch(&tx, &ty)) {
        unsigned long now = millis();
        if (now - lastKeyTime < KEY_DEBOUNCE) continue;  // debounce

        char key = _getKeyFromTouch(tx, ty);
        if (key == 0) continue;

        lastKeyTime = now;

        if (key == '\n') {  // Connect pressed
          if (_passLen > 0) return true;
        }
        else if (key == '\b') {  // Backspace
          if (_passLen > 0) {
            _passLen--;
            _password[_passLen] = '\0';
            _drawPasswordField();
          }
        }
        else if (key == '\x01') {  // Shift toggle
          _shifted = !_shifted;
          _drawKeys();
        }
        else if (key == '\x02') {  // Symbol toggle
          _symbols = !_symbols;
          _shifted = false;
          _drawKeys();
        }
        else if (key == '\x1B') {  // Cancel (ESC)
          return false;
        }
        else if (_passLen < 62) {
          _password[_passLen++] = key;
          _password[_passLen] = '\0';
          if (_shifted) {
            _shifted = false;
            _drawKeys();
          }
          _drawPasswordField();
        }

        // Wait for finger release
        while (_touch && _touch->getTouch(&tx, &ty)) {
          delay(10);
        }
        delay(30);  // extra settle time
      }
      delay(10);
    }
  }

  void _drawKeyboardScreen() {
    _tft->fillScreen(Theme::BG_DARK);

    _tft->setTextDatum(TC_DATUM);
    _tft->setTextColor(Theme::ACCENT_BLUE, Theme::BG_DARK);
    _tft->drawString("Connect to:", 160, 8, 2);
    _tft->setTextColor(Theme::ACCENT_GREEN, Theme::BG_DARK);
    String ssid = _networks[_selectedIdx];
    if (ssid.length() > 24) ssid = ssid.substring(0, 24) + "..";
    _tft->drawString(ssid, 160, 28, 2);

    _drawPasswordField();

    // Cancel button (top-left)
    _tft->setTextDatum(TL_DATUM);
    _tft->setTextColor(Theme::ACCENT_RED, Theme::BG_DARK);
    _tft->drawString("< Back", 8, 12, 2);

    _drawKeys();
  }

  void _drawPasswordField() {
    int bx = 10, by = 55, bw = 300, bh = 30;
    _tft->fillRect(bx, by, bw, bh, Theme::rgb(30, 30, 50));
    _tft->drawRect(bx, by, bw, bh, Theme::ACCENT_BLUE);

    _tft->setTextDatum(TL_DATUM);
    _tft->setTextColor(Theme::TEXT_PRIMARY, Theme::rgb(30, 30, 50));

    String display = String(_password);
    if (display.length() > 28) {
      display = ".." + display.substring(display.length() - 26);
    }
    _tft->drawString(display, bx + 6, by + 7, 2);

    int cursorX = bx + 6 + _tft->textWidth(display, 2);
    _tft->fillRect(cursorX, by + 6, 2, 18, Theme::ACCENT_BLUE);

    _tft->setTextDatum(TR_DATUM);
    _tft->setTextColor(Theme::TEXT_DISABLED, Theme::BG_DARK);
    char countStr[8];
    snprintf(countStr, sizeof(countStr), "%d", _passLen);
    _tft->drawString(countStr, 308, by + bh + 3, 1);
  }

  // Key layout constants
  static const int KEY_W = 28;
  static const int KEY_H = 36;
  static const int KEY_GAP = 3;
  static const int KB_Y = 100;
  static const int ROW_H = KEY_H + KEY_GAP;

  void _drawKeys() {
    _tft->fillRect(0, KB_Y, 320, 380 - KB_Y + 50, Theme::BG_DARK);

    const char *row1, *row2, *row3;
    if (_symbols) {
      row1 = "1234567890";
      row2 = "!@#$%^&*()";
      row3 = "-_=+[]{}\\";
    } else if (_shifted) {
      row1 = "QWERTYUIOP";
      row2 = "ASDFGHJKL";
      row3 = "ZXCVBNM";
    } else {
      row1 = "qwertyuiop";
      row2 = "asdfghjkl";
      row3 = "zxcvbnm";
    }

    int y = KB_Y;

    int r1x = (320 - 10 * (KEY_W + KEY_GAP)) / 2;
    for (int i = 0; row1[i]; i++) {
      _drawKey(r1x + i * (KEY_W + KEY_GAP), y, KEY_W, KEY_H, row1[i]);
    }
    y += ROW_H;

    int r2count = strlen(row2);
    int r2x = (320 - r2count * (KEY_W + KEY_GAP)) / 2;
    for (int i = 0; row2[i]; i++) {
      _drawKey(r2x + i * (KEY_W + KEY_GAP), y, KEY_W, KEY_H, row2[i]);
    }
    y += ROW_H;

    int r3count = strlen(row3);
    int r3TotalW = r3count * (KEY_W + KEY_GAP);
    int shiftW = 38;
    int bkspcW = 38;
    int r3x = (320 - (shiftW + KEY_GAP + r3TotalW + KEY_GAP + bkspcW)) / 2;

    uint16_t shiftColor = _shifted ? Theme::ACCENT_BLUE : Theme::BG_CARD;
    _tft->fillRoundRect(r3x, y, shiftW, KEY_H, 4, shiftColor);
    _tft->setTextDatum(MC_DATUM);
    _tft->setTextColor(_shifted ? Theme::BG_DARK : Theme::TEXT_PRIMARY, shiftColor);
    _tft->drawString("Sh", r3x + shiftW / 2, y + KEY_H / 2, 2);

    for (int i = 0; row3[i]; i++) {
      _drawKey(r3x + shiftW + KEY_GAP + i * (KEY_W + KEY_GAP), y, KEY_W, KEY_H, row3[i]);
    }

    int bkX = r3x + shiftW + KEY_GAP + r3TotalW + KEY_GAP;
    _tft->fillRoundRect(bkX, y, bkspcW, KEY_H, 4, Theme::BG_CARD);
    _tft->setTextDatum(MC_DATUM);
    _tft->setTextColor(Theme::ACCENT_RED, Theme::BG_CARD);
    _tft->drawString("<X", bkX + bkspcW / 2, y + KEY_H / 2, 2);

    y += ROW_H;

    int symW = 50;
    int spaceW = 120;
    int connectW = 100;
    int r4space = (320 - symW - KEY_GAP - spaceW - KEY_GAP - connectW) / 2;

    _tft->fillRoundRect(r4space, y, symW, KEY_H, 4, Theme::BG_CARD);
    _tft->setTextDatum(MC_DATUM);
    _tft->setTextColor(Theme::TEXT_PRIMARY, Theme::BG_CARD);
    _tft->drawString(_symbols ? "abc" : "123", r4space + symW / 2, y + KEY_H / 2, 2);

    int spaceX = r4space + symW + KEY_GAP;
    _tft->fillRoundRect(spaceX, y, spaceW, KEY_H, 4, Theme::BG_CARD);
    _tft->setTextDatum(MC_DATUM);
    _tft->setTextColor(Theme::TEXT_DISABLED, Theme::BG_CARD);
    _tft->drawString("space", spaceX + spaceW / 2, y + KEY_H / 2, 2);

    int conX = spaceX + spaceW + KEY_GAP;
    uint16_t conColor = _passLen > 0 ? Theme::ACCENT_GREEN : Theme::rgb(40, 60, 40);
    _tft->fillRoundRect(conX, y, connectW, KEY_H, 4, conColor);
    _tft->setTextDatum(MC_DATUM);
    _tft->setTextColor(Theme::BG_DARK, conColor);
    _tft->drawString("Connect", conX + connectW / 2, y + KEY_H / 2, 2);
  }

  void _drawKey(int x, int y, int w, int h, char c) {
    _tft->fillRoundRect(x, y, w, h, 4, Theme::BG_CARD);
    _tft->setTextDatum(MC_DATUM);
    _tft->setTextColor(Theme::TEXT_PRIMARY, Theme::BG_CARD);
    char s[2] = {c, 0};
    _tft->drawString(s, x + w / 2, y + h / 2, 2);
  }

  char _getKeyFromTouch(int tx, int ty) {
    if (ty < 40 && tx < 80) return '\x1B';
    if (ty >= 55 && ty < 90) return 0;

    const char *row1, *row2, *row3;
    if (_symbols) {
      row1 = "1234567890";
      row2 = "!@#$%^&*()";
      row3 = "-_=+[]{}\\";
    } else if (_shifted) {
      row1 = "QWERTYUIOP";
      row2 = "ASDFGHJKL";
      row3 = "ZXCVBNM";
    } else {
      row1 = "qwertyuiop";
      row2 = "asdfghjkl";
      row3 = "zxcvbnm";
    }

    int y = KB_Y;
    if (ty >= y && ty < y + KEY_H) {
      int r1x = (320 - 10 * (KEY_W + KEY_GAP)) / 2;
      int idx = (tx - r1x) / (KEY_W + KEY_GAP);
      if (idx >= 0 && idx < 10) return row1[idx];
    }
    y += ROW_H;

    if (ty >= y && ty < y + KEY_H) {
      int r2count = strlen(row2);
      int r2x = (320 - r2count * (KEY_W + KEY_GAP)) / 2;
      int idx = (tx - r2x) / (KEY_W + KEY_GAP);
      if (idx >= 0 && idx < r2count) return row2[idx];
    }
    y += ROW_H;

    if (ty >= y && ty < y + KEY_H) {
      int r3count = strlen(row3);
      int r3TotalW = r3count * (KEY_W + KEY_GAP);
      int shiftW = 38;
      int bkspcW = 38;
      int r3x = (320 - (shiftW + KEY_GAP + r3TotalW + KEY_GAP + bkspcW)) / 2;

      if (tx >= r3x && tx < r3x + shiftW) return '\x01';

      int keysX = r3x + shiftW + KEY_GAP;
      int idx = (tx - keysX) / (KEY_W + KEY_GAP);
      if (idx >= 0 && idx < r3count) return row3[idx];

      int bkX = keysX + r3TotalW + KEY_GAP;
      if (tx >= bkX && tx < bkX + bkspcW) return '\b';
    }
    y += ROW_H;

    if (ty >= y && ty < y + KEY_H) {
      int symW = 50;
      int spaceW = 120;
      int connectW = 100;
      int r4space = (320 - symW - KEY_GAP - spaceW - KEY_GAP - connectW) / 2;

      if (tx >= r4space && tx < r4space + symW) return '\x02';
      int spaceX = r4space + symW + KEY_GAP;
      if (tx >= spaceX && tx < spaceX + spaceW) return ' ';
      int conX = spaceX + spaceW + KEY_GAP;
      if (tx >= conX && tx < conX + connectW) return '\n';
    }

    return 0;
  }

  // ============================================================
  //  CONNECTION SCREEN
  // ============================================================
  void _showConnecting() {
    _tft->fillScreen(Theme::BG_DARK);
    _tft->setTextDatum(TC_DATUM);

    _tft->setTextColor(Theme::ACCENT_BLUE, Theme::BG_DARK);
    _tft->drawString("Connecting to:", 160, 160, 2);
    _tft->setTextColor(Theme::ACCENT_GREEN, Theme::BG_DARK);
    String ssid = _networks[_selectedIdx];
    if (ssid.length() > 18) ssid = ssid.substring(0, 18) + "..";
    _tft->drawString(ssid, 160, 185, 4);

    _tft->setTextColor(Theme::TEXT_SECONDARY, Theme::BG_DARK);

    WiFi.mode(WIFI_STA);
    WiFi.begin(_networks[_selectedIdx].c_str(), _password);

    unsigned long start = millis();
    int dots = 0;
    while (WiFi.status() != WL_CONNECTED && millis() - start < 10000) {
      _tft->fillRect(100, 230, 120, 20, Theme::BG_DARK);
      String dotStr = "";
      for (int d = 0; d <= dots % 4; d++) dotStr += ". ";
      _tft->drawString(dotStr, 160, 230, 2);
      dots++;
      delay(400);
    }

    _tft->fillRect(0, 220, 320, 200, Theme::BG_DARK);

    if (WiFi.status() == WL_CONNECTED) {
      // Save credentials (multi-WiFi)
      _saveCredentials(_networks[_selectedIdx], String(_password));

      _tft->setTextColor(Theme::ACCENT_GREEN, Theme::BG_DARK);
      _tft->drawString("Connected!", 160, 240, 4);

      _tft->setTextColor(Theme::TEXT_SECONDARY, Theme::BG_DARK);
      _tft->drawString("IP: " + getIP(), 160, 280, 2);
      _tft->drawString("Credentials saved", 160, 310, 1);

      Serial.printf("[WiFi] Connected to %s, IP: %s\n",
                    getSSID().c_str(), getIP().c_str());
    } else {
      WiFi.disconnect(true);

      _tft->setTextColor(Theme::ACCENT_RED, Theme::BG_DARK);
      _tft->drawString("Failed!", 160, 240, 4);
      _tft->setTextColor(Theme::TEXT_SECONDARY, Theme::BG_DARK);
      _tft->drawString("Wrong password or timeout", 160, 280, 2);

      Serial.println("[WiFi] Connection failed");
    }

    delay(2500);
  }
};
