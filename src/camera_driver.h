#pragma once
#include <Arduino.h>
#include "esp_camera.h"
#include <SD_MMC.h>
#include "strip_detector.h"

// ============================================================
//  CAMERA DRIVER - OV3660 on OceanLabz ESP32-S3 N16R8 CAM Board
// ============================================================
//
// Camera DVP pins (fixed by PCB):
//   SIOD(SDA)=4, SIOC(SCL)=5, VSYNC=6, HREF=7, XCLK=15, PCLK=13
//   Y2=11, Y3=9, Y4=8, Y5=10, Y6=12, Y7=18, Y8=17, Y9=16
//
// No pin conflicts with TFT (47,21,42,2,1,41) or Touch (14,48,19,20).

// Camera pin definitions for OceanLabz ESP32-S3-CAM
#define CAM_PIN_PWDN    -1    // No power down pin
#define CAM_PIN_RESET   -1    // No reset pin (software reset)
#define CAM_PIN_XCLK    15
#define CAM_PIN_SIOD    4
#define CAM_PIN_SIOC    5
#define CAM_PIN_Y9      16
#define CAM_PIN_Y8      17
#define CAM_PIN_Y7      18
#define CAM_PIN_Y6      12
#define CAM_PIN_Y5      10
#define CAM_PIN_Y4      8
#define CAM_PIN_Y3      9
#define CAM_PIN_Y2      11
#define CAM_PIN_VSYNC   6
#define CAM_PIN_HREF    7
#define CAM_PIN_PCLK    13

// ---- Resolution Table (for picker UI) ----
struct CamResolution {
  framesize_t framesize;
  const char* label;
  int width;
  int height;
};

// Stream resolutions (RGB565, ≤ 1024x768)
static const CamResolution STREAM_RESOLUTIONS[] = {
  { FRAMESIZE_QQVGA,  "QQVGA  160x120",   160,  120 },
  { FRAMESIZE_QCIF,   "QCIF   176x144",   176,  144 },
  { FRAMESIZE_HQVGA,  "HQVGA  240x176",   240,  176 },
  { FRAMESIZE_QVGA,   "QVGA   320x240",   320,  240 },
  { FRAMESIZE_CIF,    "CIF    400x296",    400,  296 },
  { FRAMESIZE_HVGA,   "HVGA   480x320",    480,  320 },
  { FRAMESIZE_VGA,    "VGA    640x480",    640,  480 },
  { FRAMESIZE_SVGA,   "SVGA   800x600",    800,  600 },
  { FRAMESIZE_XGA,    "XGA    1024x768",  1024,  768 },
};
static const int STREAM_RES_COUNT = sizeof(STREAM_RESOLUTIONS) / sizeof(STREAM_RESOLUTIONS[0]);

// Note: Capture always uses XGA 1024×768 (no picker needed)

class CameraDriver {
public:
  bool initialized = false;

  bool begin() {
    if (initialized) return true;

    camera_config_t config = _baseConfig();  // C4: zero-init via _baseConfig
    config.fb_count     = 2;                 // H4: override for double-buffer AEC
    config.pixel_format = PIXFORMAT_JPEG;
    config.frame_size   = FRAMESIZE_HVGA;    // 480x320 JPEG standby
    config.jpeg_quality = 10;

    esp_err_t err = esp_camera_init(&config);
    if (err != ESP_OK) {
      Serial.printf("[CAM] Init FAILED: 0x%x\n", err);
      initialized = false;
      return false;
    }

    _applySensorSettings();

    initialized = true;
    Serial.println("[CAM] Initialized: HVGA 480x320 JPEG (fb=2)");
    return true;
  }

  void end() {
    if (!initialized) return;
    esp_camera_deinit();
    initialized = false;
    _streaming = false;
    Serial.println("[CAM] Deinitialized");
  }

  // Switch to RGB565 for live streaming to TFT
  bool switchToStream(framesize_t res = FRAMESIZE_XGA) {
    if (!initialized) return false;
    esp_camera_deinit();
    initialized = false;

    camera_config_t config = _baseConfig();
    config.pixel_format = PIXFORMAT_RGB565;
    config.frame_size   = res;
    config.jpeg_quality = 12;
    config.fb_count     = 2;  // Double buffer for smooth streaming

    esp_err_t err = esp_camera_init(&config);
    if (err != ESP_OK) {
      Serial.printf("[CAM] Stream init FAILED: 0x%x\n", err);
      begin();  // Fallback to capture mode
      return false;
    }
    initialized = true;
    _streaming = true;
    _streamRes = res;
    Serial.printf("[CAM] Stream mode: %s RGB565\n", _resName(res));
    return true;
  }

  // Switch back to JPEG HVGA for photo capture
  bool switchToCapture() {
    if (!initialized && !_streaming) return begin();
    esp_camera_deinit();
    initialized = false;
    _streaming = false;
    return begin();
  }

  bool isStreaming() const { return _streaming; }

  // Get a stream frame (RGB565). Caller MUST call returnFrame()!
  camera_fb_t* getStreamFrame() {
    if (!initialized || !_streaming) return nullptr;
    return esp_camera_fb_get();
  }

  void returnFrame(camera_fb_t *fb) {
    if (fb) esp_camera_fb_return(fb);
  }

  // Capture and save to SD card using RGB565 + software JPEG encoding.
  bool captureAndSave(String &savedPath, framesize_t res = FRAMESIZE_XGA) {
    if (!initialized) return false;

    Serial.printf("[CAM] Starting RGB565 capture at %s...\n", _resName(res));

    // Step 1: Switch to RGB565 at requested resolution
    esp_camera_deinit();
    initialized = false;

    camera_config_t config = _baseConfig();
    config.pixel_format = PIXFORMAT_RGB565;
    config.frame_size   = res;
    config.fb_count     = 2;

    esp_err_t err = esp_camera_init(&config);
    if (err != ESP_OK) {
      Serial.printf("[CAM] RGB565 init failed: 0x%x\n", err);
      begin();
      return false;
    }
    initialized = true;

    // Step 2: Warm up sensor (5 frames for AEC) — M5: reduced from 10
    Serial.println("[CAM] Warming up sensor (5 frames)...");
    for (int i = 0; i < 5; i++) {
      camera_fb_t *fb = esp_camera_fb_get();
      if (fb) esp_camera_fb_return(fb);
      delay(100);
    }

    // Step 3: Capture actual frame
    camera_fb_t *fb = esp_camera_fb_get();
    if (!fb) {
      Serial.println("[CAM] RGB565 capture FAILED!");
      esp_camera_deinit();
      initialized = false;
      begin();
      return false;
    }
    Serial.printf("[CAM] Captured RGB565: %dx%d, %d bytes\n",
                  fb->width, fb->height, fb->len);

    // Step 4: Convert RGB565 to JPEG using software encoder
    uint8_t *jpg_buf = NULL;
    size_t jpg_len = 0;
    bool converted = frame2jpg(fb, 90, &jpg_buf, &jpg_len);
    esp_camera_fb_return(fb);

    if (!converted || !jpg_buf) {
      Serial.println("[CAM] JPEG conversion FAILED!");
      esp_camera_deinit();
      initialized = false;
      begin();
      return false;
    }
    Serial.printf("[CAM] Encoded JPEG: %d bytes (quality 90)\n", jpg_len);

    // Step 5: Save JPEG to SD card — M9: use timestamp if available
    char filename[40];
    struct tm ti;
    if (getLocalTime(&ti, 0)) {
      snprintf(filename, sizeof(filename), "/images/IMG_%04d%02d%02d_%02d%02d%02d.jpg",
               ti.tm_year + 1900, ti.tm_mon + 1, ti.tm_mday,
               ti.tm_hour, ti.tm_min, ti.tm_sec);
    } else {
      int num = _findNextNumber();
      snprintf(filename, sizeof(filename), "/images/capture_%04d.jpg", num);
    }

    File file = SD_MMC.open(filename, FILE_WRITE);
    if (!file) {
      Serial.printf("[CAM] Can't create: %s\n", filename);
      free(jpg_buf);
      esp_camera_deinit();
      initialized = false;
      begin();
      return false;
    }

    size_t written = file.write(jpg_buf, jpg_len);
    file.close();
    free(jpg_buf);

    // Step 6: Switch back to JPEG mode
    esp_camera_deinit();
    initialized = false;
    begin();

    if (written != jpg_len) {
      Serial.printf("[CAM] Write error: %d/%d bytes\n", written, jpg_len);
      return false;
    }

    savedPath = String(filename);
    Serial.printf("[CAM] Saved: %s (%d bytes)\n", filename, written);
    return true;
  }

  // Capture at XGA, save full image + detect & crop strip
  bool captureStripAndSave(String &fullPath, String &stripPath,
                           StripDetector::StripBounds &stripBounds) {
    if (!initialized) return false;

    Serial.println("[CAM] Strip capture at XGA 1024x768...");

    // Step 1: Switch to RGB565 XGA
    esp_camera_deinit();
    initialized = false;

    camera_config_t config = _baseConfig();
    config.pixel_format = PIXFORMAT_RGB565;
    config.frame_size   = FRAMESIZE_XGA;
    config.fb_count     = 2;

    esp_err_t err = esp_camera_init(&config);
    if (err != ESP_OK) {
      Serial.printf("[CAM] RGB565 init failed: 0x%x\n", err);
      begin();
      return false;
    }
    initialized = true;

    // Step 2: Warmup (5 frames)
    Serial.println("[CAM] Warming up (5 frames)...");
    for (int i = 0; i < 5; i++) {
      camera_fb_t *fb = esp_camera_fb_get();
      if (fb) esp_camera_fb_return(fb);
      delay(100);
    }

    // Step 3: Capture
    camera_fb_t *fb = esp_camera_fb_get();
    if (!fb) {
      Serial.println("[CAM] Capture FAILED!");
      esp_camera_deinit();
      initialized = false;
      begin();
      return false;
    }
    Serial.printf("[CAM] Captured: %dx%d, %d bytes\n",
                  fb->width, fb->height, fb->len);

    // Step 4: Encode full frame to JPEG
    uint8_t *fullJpg = NULL;
    size_t fullJpgLen = 0;
    bool fullOk = frame2jpg(fb, 90, &fullJpg, &fullJpgLen);
    Serial.printf("[CAM] Full JPEG: %d bytes\n", fullOk ? (int)fullJpgLen : 0);

    // Step 5: Detect strip in RGB565 buffer
    stripBounds = StripDetector::detect(
        (const uint16_t *)fb->buf, fb->width, fb->height);

    // Step 6: Crop strip and encode to JPEG
    uint8_t *stripJpg = NULL;
    size_t stripJpgLen = 0;
    bool stripOk = false;
    if (stripBounds.valid) {
      stripOk = StripDetector::cropToJpeg(
          fb->buf, fb->width, stripBounds,
          &stripJpg, &stripJpgLen, 95);
    }

    // Step 7: Return camera buffer (done with pixel data)
    esp_camera_fb_return(fb);

    // Step 8: Generate filenames
    char fullName[48], stripName[48];
    struct tm ti;
    if (getLocalTime(&ti, 0)) {
      snprintf(fullName, sizeof(fullName),
               "/images/IMG_%04d%02d%02d_%02d%02d%02d.jpg",
               ti.tm_year+1900, ti.tm_mon+1, ti.tm_mday,
               ti.tm_hour, ti.tm_min, ti.tm_sec);
      snprintf(stripName, sizeof(stripName),
               "/images/STRIP_%04d%02d%02d_%02d%02d%02d.jpg",
               ti.tm_year+1900, ti.tm_mon+1, ti.tm_mday,
               ti.tm_hour, ti.tm_min, ti.tm_sec);
    } else {
      int num = _findNextNumber();
      snprintf(fullName, sizeof(fullName), "/images/capture_%04d.jpg", num);
      snprintf(stripName, sizeof(stripName), "/images/strip_%04d.jpg", num);
    }

    // Step 9: Save full JPEG
    bool savedFull = false;
    if (fullOk && fullJpg) {
      File f = SD_MMC.open(fullName, FILE_WRITE);
      if (f) {
        savedFull = (f.write(fullJpg, fullJpgLen) == fullJpgLen);
        f.close();
      }
      free(fullJpg);
      if (savedFull) {
        fullPath = String(fullName);
        Serial.printf("[CAM] Full saved: %s (%d bytes)\n", fullName, (int)fullJpgLen);
      }
    }

    // Step 10: Save strip JPEG
    bool savedStrip = false;
    if (stripOk && stripJpg) {
      File f = SD_MMC.open(stripName, FILE_WRITE);
      if (f) {
        savedStrip = (f.write(stripJpg, stripJpgLen) == stripJpgLen);
        f.close();
      }
      free(stripJpg);
      if (savedStrip) {
        stripPath = String(stripName);
        Serial.printf("[CAM] Strip saved: %s (%d bytes)\n", stripName, (int)stripJpgLen);
      }
    }

    // Step 11: Switch back to JPEG standby mode
    esp_camera_deinit();
    initialized = false;
    begin();

    return savedFull;
  }

private:
  bool _streaming = false;
  framesize_t _streamRes = FRAMESIZE_XGA;

  // C4: Zero-initialized base config — single source of truth (H4: DRY)
  camera_config_t _baseConfig() {
    camera_config_t config = {};  // C4: zero-init all fields
    config.ledc_channel = LEDC_CHANNEL_0;
    config.ledc_timer   = LEDC_TIMER_0;
    config.pin_d0       = CAM_PIN_Y2;
    config.pin_d1       = CAM_PIN_Y3;
    config.pin_d2       = CAM_PIN_Y4;
    config.pin_d3       = CAM_PIN_Y5;
    config.pin_d4       = CAM_PIN_Y6;
    config.pin_d5       = CAM_PIN_Y7;
    config.pin_d6       = CAM_PIN_Y8;
    config.pin_d7       = CAM_PIN_Y9;
    config.pin_xclk     = CAM_PIN_XCLK;
    config.pin_pclk     = CAM_PIN_PCLK;
    config.pin_vsync    = CAM_PIN_VSYNC;
    config.pin_href     = CAM_PIN_HREF;
    config.pin_sccb_sda = CAM_PIN_SIOD;
    config.pin_sccb_scl = CAM_PIN_SIOC;
    config.pin_pwdn     = CAM_PIN_PWDN;
    config.pin_reset    = CAM_PIN_RESET;
    config.xclk_freq_hz = 20000000;
    config.pixel_format = PIXFORMAT_JPEG;
    config.frame_size   = FRAMESIZE_HVGA;
    config.jpeg_quality = 10;
    config.fb_count     = 1;
    config.fb_location  = CAMERA_FB_IN_PSRAM;
    config.grab_mode    = CAMERA_GRAB_LATEST;
    return config;
  }

  void _applySensorSettings() {
    sensor_t *s = esp_camera_sensor_get();
    if (s) {
      s->set_brightness(s, 1);
      s->set_contrast(s, 0);
      s->set_saturation(s, 0);
      s->set_whitebal(s, 1);
      s->set_awb_gain(s, 1);
      s->set_wb_mode(s, 0);
      s->set_exposure_ctrl(s, 1);
      s->set_aec2(s, 1);
      s->set_ae_level(s, 1);
      s->set_gain_ctrl(s, 1);
      s->set_agc_gain(s, 0);
      s->set_gainceiling(s, (gainceiling_t)6);
      Serial.printf("[CAM] Sensor PID: 0x%04x\n", s->id.PID);
    }
  }

  const char* _resName(framesize_t fs) {
    for (int i = 0; i < STREAM_RES_COUNT; i++) {
      if (STREAM_RESOLUTIONS[i].framesize == fs) return STREAM_RESOLUTIONS[i].label;
    }
    return "Unknown";
  }

  int _findNextNumber() {
    int maxNum = 0;
    File dir = SD_MMC.open("/images");
    if (!dir || !dir.isDirectory()) return 1;
    File entry = dir.openNextFile();
    while (entry) {
      String name = String(entry.name());
      int slash = name.lastIndexOf('/');
      if (slash >= 0) name = name.substring(slash + 1);
      if (name.startsWith("capture_") && name.endsWith(".jpg")) {
        int num = name.substring(8, name.length() - 4).toInt();
        if (num > maxNum) maxNum = num;
      }
      entry.close();  // C5: close file handle
      entry = dir.openNextFile();
    }
    dir.close();  // C5: close directory handle
    return maxNum + 1;
  }
};
