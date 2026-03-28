#pragma once
#include <WiFi.h>
#include <WebServer.h>
#include <Update.h>
#include <esp_ota_ops.h>
#include <TFT_eSPI.h>
#include "theme.h"

// ============================================================
//  OTA Manager - Over-The-Air firmware updates via WiFi AP
//  
//  Usage:
//    OTAManager::markBootValid()   — call in setup() to confirm firmware OK
//    OTAManager ota;
//    ota.startOTA(tft)             — enters OTA mode (blocking)
// ============================================================

// Forward declaration
class WifiManager;

class OTAManager {
public:
  // Call in setup() to confirm the running firmware is healthy.
  // Cancels any pending rollback from the bootloader.
  static void markBootValid() {
    const esp_partition_t *running = esp_ota_get_running_partition();
    esp_ota_img_states_t state;
    if (esp_ota_get_state_partition(running, &state) == ESP_OK) {
      if (state == ESP_OTA_IMG_PENDING_VERIFY) {
        esp_ota_mark_app_valid_cancel_rollback();
        Serial.println("[OTA] Firmware validated — rollback cancelled");
      }
    }
    Serial.printf("[OTA] Running from partition: %s\n", running->label);
  }

  // Enter OTA update mode. This is BLOCKING — it runs WiFi AP + web server
  // until the user cancels or an update completes (device reboots).
  void startOTA(TFT_eSPI &tft, TouchDriver *touch, WifiManager *wifiMgr = nullptr) {
    _tft = &tft;
    _touch = touch;
    _wifiMgr = wifiMgr;
    _progress = 0;
    _updating = false;
    _done = false;

    // Remember if WiFi was connected before OTA
    bool wasConnected = (WiFi.status() == WL_CONNECTED);

    // Start WiFi Access Point
    WiFi.mode(WIFI_AP);
    WiFi.softAP(_ssid, _password);
    delay(200);
    IPAddress ip = WiFi.softAPIP();
    Serial.printf("[OTA] AP started: %s / %s\n", _ssid, _password);
    Serial.printf("[OTA] URL: http://%s\n", ip.toString().c_str());

    // Draw OTA screen
    _drawOTAScreen(ip.toString());

    // Setup web routes
    _server = new WebServer(80);
    _setupRoutes();
    _server->begin();
    Serial.println("[OTA] Web server started on port 80");

    // Event loop — serve requests until cancel, timeout, or reboot
    unsigned long otaStartTime = millis();
    while (millis() - otaStartTime < 1800000) {  // H5: 30-minute timeout
      _server->handleClient();

      // Check for cancel tap (only when not actively uploading)
      if (!_updating && _touch) {
        int tx, ty;
        if (_touch->getTap(&tx, &ty, 50)) {
          // Cancel button area: bottom of screen
          if (ty > 400) {
            Serial.println("[OTA] Cancelled by user");
            break;
          }
        }
      }

      // If update completed, reboot
      if (_done) {
        _tft->fillScreen(Theme::BG_DARK);
        _tft->setTextDatum(MC_DATUM);
        _tft->setTextColor(Theme::ACCENT_GREEN, Theme::BG_DARK);
        _tft->drawString("Update Complete!", 160, 200, 4);
        _tft->setTextColor(Theme::TEXT_SECONDARY, Theme::BG_DARK);
        _tft->drawString("Rebooting...", 160, 240, 2);
        delay(2000);
        ESP.restart();
      }

      delay(5);
    }

    // Cleanup
    _server->stop();
    delete _server;
    _server = nullptr;
    WiFi.softAPdisconnect(true);
    WiFi.mode(WIFI_OFF);
    Serial.println("[OTA] OTA mode exited");

    // Restore WiFi connection if it was connected before
    if (wasConnected && _wifiMgr) {
      Serial.println("[OTA] Restoring WiFi connection...");
      _wifiMgr->reconnect();
    }
  }

private:
  const char *_ssid = "WQM-Update";
  const char *_password = "wqm12345";
  TFT_eSPI *_tft = nullptr;
  TouchDriver *_touch = nullptr;
  WifiManager *_wifiMgr = nullptr;
  WebServer *_server = nullptr;
  int _progress = 0;
  bool _updating = false;
  bool _done = false;

  void _drawOTAScreen(String ip) {
    _tft->fillScreen(Theme::BG_DARK);
    int cx = 160;

    // Title
    _tft->setTextDatum(TC_DATUM);
    _tft->setTextColor(Theme::ACCENT_BLUE, Theme::BG_DARK);
    _tft->drawString("OTA UPDATE", cx, 30, 4);

    // Instructions
    _tft->setTextColor(Theme::TEXT_PRIMARY, Theme::BG_DARK);
    _tft->drawString("Connect to WiFi:", cx, 90, 2);

    _tft->setTextColor(Theme::ACCENT_GREEN, Theme::BG_DARK);
    _tft->drawString(_ssid, cx, 115, 4);

    _tft->setTextColor(Theme::TEXT_SECONDARY, Theme::BG_DARK);
    _tft->drawString("Password:", cx, 155, 2);
    _tft->setTextColor(Theme::ACCENT_ORANGE, Theme::BG_DARK);
    _tft->drawString(_password, cx, 175, 4);

    _tft->setTextColor(Theme::TEXT_SECONDARY, Theme::BG_DARK);
    _tft->drawString("Then open in browser:", cx, 220, 2);

    _tft->setTextColor(Theme::ACCENT_BLUE, Theme::BG_DARK);
    String url = "http://" + ip;
    _tft->drawString(url, cx, 245, 4);

    // Status area
    _tft->setTextColor(Theme::TEXT_DISABLED, Theme::BG_DARK);
    _tft->drawString("Waiting for upload...", cx, 310, 2);

    // Progress bar background
    Theme::drawProgressBar(*_tft, 30, 340, 260, 12, 0.0f, Theme::ACCENT_BLUE);

    // Partition info
    const esp_partition_t *running = esp_ota_get_running_partition();
    const esp_partition_t *update = esp_ota_get_next_update_partition(NULL);
    char partStr[64];
    snprintf(partStr, sizeof(partStr), "Current: %s  Update: %s",
             running->label, update ? update->label : "?");
    _tft->setTextColor(Theme::TEXT_DISABLED, Theme::BG_DARK);
    _tft->drawString(partStr, cx, 370, 1);

    // Cancel button
    Theme::drawButton(*_tft, 80, 420, 160, 40, "CANCEL", Theme::ACCENT_ORANGE,
                      Theme::BG_DARK, true);
  }

  void _updateProgress(int percent) {
    _progress = percent;
    // Update progress bar
    Theme::drawProgressBar(*_tft, 30, 340, 260, 12, percent / 100.0f, Theme::ACCENT_GREEN);

    // Update text
    _tft->fillRect(0, 295, 320, 30, Theme::BG_DARK);
    _tft->setTextDatum(TC_DATUM);
    _tft->setTextColor(Theme::ACCENT_GREEN, Theme::BG_DARK);
    char pStr[32];
    snprintf(pStr, sizeof(pStr), "Uploading... %d%%", percent);
    _tft->drawString(pStr, 160, 310, 2);
  }

  void _setupRoutes() {
    // Capture 'this' for lambdas
    OTAManager *self = this;

    // Root page - upload form
    _server->on("/", HTTP_GET, [self]() {
      self->_server->send(200, "text/html",
        "<!DOCTYPE html><html><head>"
        "<meta name='viewport' content='width=device-width,initial-scale=1'>"
        "<title>WQM OTA Update</title>"
        "<style>"
        "body{font-family:Arial;background:#1a1a2e;color:#e0e0e0;text-align:center;padding:20px}"
        "h1{color:#4fc3f7;margin-bottom:5px}"
        "h3{color:#888;font-weight:normal}"
        ".box{background:#16213e;border-radius:12px;padding:30px;max-width:400px;margin:20px auto}"
        "input[type=file]{margin:15px 0;color:#e0e0e0}"
        "input[type=submit]{background:#4fc3f7;color:#1a1a2e;border:none;padding:12px 40px;"
        "border-radius:8px;font-size:16px;cursor:pointer;font-weight:bold}"
        "input[type=submit]:hover{background:#81d4fa}"
        "#prog{width:100%;height:20px;border-radius:10px;margin-top:15px;display:none}"
        "#status{margin-top:10px;font-size:14px;color:#4fc3f7}"
        "</style></head><body>"
        "<h1>WQM Firmware Update</h1>"
        "<h3>Water Quality Monitor</h3>"
        "<div class='box'>"
        "<p>Select firmware binary (.bin) file:</p>"
        "<form method='POST' action='/update' enctype='multipart/form-data' id='uf'>"
        "<input type='file' name='update' accept='.bin' required><br>"
        "<input type='submit' value='Upload Firmware'>"
        "</form>"
        "<progress id='prog' value='0' max='100'></progress>"
        "<div id='status'></div>"
        "</div>"
        "<script>"
        "document.getElementById('uf').addEventListener('submit',function(e){"
        "e.preventDefault();"
        "var f=new FormData(this);"
        "var x=new XMLHttpRequest();"
        "document.getElementById('prog').style.display='block';"
        "x.upload.addEventListener('progress',function(e){"
        "if(e.lengthComputable){"
        "var p=Math.round(e.loaded/e.total*100);"
        "document.getElementById('prog').value=p;"
        "document.getElementById('status').innerText='Uploading: '+p+'%';"
        "}});"
        "x.onload=function(){"
        "document.getElementById('status').innerText=x.responseText;"
        "if(x.status==200)document.getElementById('status').style.color='#66bb6a';"
        "else document.getElementById('status').style.color='#ef5350';"
        "};"
        "x.open('POST','/update');"
        "x.send(f);});"
        "</script></body></html>");
    });

    // Handle firmware upload
    _server->on("/update", HTTP_POST,
      // On completion
      [self]() {
        if (Update.hasError()) {
          self->_server->send(500, "text/plain", "Update FAILED! Device unchanged.");
          Serial.println("[OTA] Update FAILED");
        } else {
          self->_server->send(200, "text/plain", "Update OK! Rebooting...");
          Serial.println("[OTA] Update SUCCESS — rebooting");
          self->_done = true;
        }
      },
      // On upload chunks
      [self]() {
        HTTPUpload &upload = self->_server->upload();

        if (upload.status == UPLOAD_FILE_START) {
          Serial.printf("[OTA] Receiving: %s\n", upload.filename.c_str());
          self->_updating = true;

          // Begin OTA update — write to inactive partition
          if (!Update.begin(UPDATE_SIZE_UNKNOWN)) {
            Update.printError(Serial);
            Serial.println("[OTA] Update.begin() FAILED");
          }
        }
        else if (upload.status == UPLOAD_FILE_WRITE) {
          // Write chunk to flash
          if (Update.write(upload.buf, upload.currentSize) != upload.currentSize) {
            Update.printError(Serial);
          }
          // Update progress on TFT
          if (Update.size() > 0) {
            int pct = (int)(Update.progress() * 100 / Update.size());
            self->_updateProgress(pct);
          }
        }
        else if (upload.status == UPLOAD_FILE_END) {
          if (Update.end(true)) {
            Serial.printf("[OTA] Update complete: %u bytes\n", upload.totalSize);
            self->_updateProgress(100);
          } else {
            Update.printError(Serial);
          }
          self->_updating = false;
        }
      }
    );
  }
};
