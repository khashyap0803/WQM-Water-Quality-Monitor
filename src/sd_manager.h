#pragma once
#include <Arduino.h>
#include <SD_MMC.h>
using fs::File;

// ============================================================
//  SD CARD MANAGER - SDMMC (Onboard Slot, ESP32-S3 CAM Board)
// ============================================================
//
// Uses the ESP32-S3's native SDMMC interface in 1-bit mode
// connected to the onboard MicroSD slot on the OceanLabz CAM board.
//
// SDMMC Pins (fixed by PCB):
//   CMD  → GPIO 38
//   CLK  → GPIO 39
//   DATA → GPIO 40
//
// Much faster than SoftSPI (~40MHz vs ~400KHz bit-bang).
// No SPI bus conflicts — uses its own dedicated hardware interface.

class SDManager {
public:
  bool mounted = false;
  uint64_t totalBytes = 0;
  uint64_t usedBytes = 0;

  bool begin() {
    Serial.println("[SD] SDMMC 1-bit mode: CLK=39, CMD=38, DATA=40");

    // Configure SDMMC pins for OceanLabz ESP32-S3 CAM board
    SD_MMC.setPins(39, 38, 40);  // CLK, CMD, DATA0

    // Mount in 1-bit mode (3rd param = true)
    if (SD_MMC.begin("/sdcard", true)) {
      return _onSuccess();
    }

    Serial.println("[SD] FAILED!");
    Serial.println("     Check:");
    Serial.println("     1. MicroSD card inserted in onboard slot");
    Serial.println("     2. SD card is FAT32 (not exFAT/NTFS)");
    Serial.println("     3. Try a different card (2-32GB best)");
    mounted = false;
    return false;
  }

  bool retry() {
    SD_MMC.end();
    delay(300);
    return begin();
  }

  void refresh() {
    if (!mounted) return;
    totalBytes = SD_MMC.totalBytes();
    usedBytes  = SD_MMC.usedBytes();
    _countFiles();
  }

  int resultCount()  const { return _resultCount; }
  int imageCount()   const { return _imageCount; }

  float usedRatio() const {
    if (totalBytes == 0) return 0;
    return (float)usedBytes / (float)totalBytes;
  }

  static String formatBytes(uint64_t bytes) {
    if (bytes < 1024) return String((uint32_t)bytes) + " B";
    if (bytes < 1048576) return String((float)bytes / 1024.0, 1) + " KB";
    if (bytes < 1073741824) return String((float)bytes / 1048576.0, 1) + " MB";
    return String((float)bytes / 1073741824.0, 2) + " GB";
  }

  // Lists images from /images AND root, storing FULL paths
  int listImages(String paths[], int maxCount) {
    if (!mounted) return 0;
    int count = 0;
    count += _listImagesInDir("/images", paths, count, maxCount);
    count += _listImagesInDir("/", paths, count, maxCount);
    return count;
  }

  // Read a raw file into PSRAM buffer (for image decoding)
  // Returns bytes read, or -1 on error. Caller must free() the buffer.
  int readFileRaw(const char* path, uint8_t** buffer) {
    if (!mounted) return -1;
    File f = SD_MMC.open(path, FILE_READ);
    if (!f) {
      Serial.printf("[SD] Can't open: %s\n", path);
      return -1;
    }
    int size = f.size();
    if (size <= 0 || size > 4194304) {  // Max 4MB (8MB PSRAM on N16R8)
      Serial.printf("[SD] File too large or empty: %s (%d bytes, max 4MB)\n", path, size);
      f.close();
      return -1;
    }
    *buffer = (uint8_t*)ps_malloc(size);
    if (!*buffer) {
      *buffer = (uint8_t*)malloc(size);
    }
    if (!*buffer) {
      Serial.printf("[SD] Out of memory for %s (%d bytes)\n", path, size);
      f.close();
      return -1;
    }
    int bytesRead = f.read(*buffer, size);
    f.close();
    Serial.printf("[SD] Read %s: %d bytes\n", path, bytesRead);
    return bytesRead;
  }

  int listResults(String names[], int maxCount) {
    if (!mounted) return 0;
    File dir = SD_MMC.open("/results");
    if (!dir || !dir.isDirectory()) return 0;
    int count = 0;
    File entry = dir.openNextFile();
    while (entry && count < maxCount) {
      if (!entry.isDirectory()) {
        String name = String(entry.name());
        int slash = name.lastIndexOf('/');
        if (slash >= 0) name = name.substring(slash + 1);
        if (name.endsWith(".json") || name.endsWith(".txt")) {
          names[count++] = name;
        }
      }
      entry.close();  // C5: close file handle
      entry = dir.openNextFile();
    }
    dir.close();  // C5: close directory handle
    return count;
  }

  String readFile(const char* path) {
    if (!mounted) return "";
    File f = SD_MMC.open(path, FILE_READ);
    if (!f) return "";
    String content = f.readString();  // C6: efficient bulk read
    f.close();
    return content;
  }

  // M11: Verify SD is still physically present
  bool checkMounted() {
    if (!mounted) return false;
    if (SD_MMC.cardType() == CARD_NONE) {
      Serial.println("[SD] Card removed!");
      mounted = false;
      totalBytes = 0;
      usedBytes = 0;
      return false;
    }
    return true;
  }

  bool writeFile(const char* path, const String &data) {
    if (!mounted) return false;
    File f = SD_MMC.open(path, FILE_WRITE);
    if (!f) return false;
    f.print(data);
    f.close();
    refresh();
    return true;
  }

  // Write raw bytes to a file (for camera JPEG saves)
  bool writeFileRaw(const char* path, const uint8_t* data, size_t len) {
    if (!mounted) return false;
    File f = SD_MMC.open(path, FILE_WRITE);
    if (!f) return false;
    size_t written = f.write(data, len);
    f.close();
    refresh();
    return (written == len);
  }

  bool deleteFile(const char* path) {
    if (!mounted) return false;
    bool ok = SD_MMC.remove(path);
    if (ok) {
      Serial.printf("[SD] Deleted: %s\n", path);
      refresh();
    } else {
      Serial.printf("[SD] Delete failed: %s\n", path);
    }
    return ok;
  }

  bool renameFile(const char* oldPath, const char* newPath) {
    if (!mounted) return false;
    bool ok = SD_MMC.rename(oldPath, newPath);
    if (ok) {
      Serial.printf("[SD] Renamed: %s -> %s\n", oldPath, newPath);
      refresh();
    } else {
      Serial.printf("[SD] Rename failed: %s -> %s\n", oldPath, newPath);
    }
    return ok;
  }

private:
  int _resultCount = 0;
  int _imageCount  = 0;

  bool _onSuccess() {
    mounted = true;
    totalBytes = SD_MMC.totalBytes();
    usedBytes  = SD_MMC.usedBytes();

    // Create default directories
    if (!SD_MMC.exists("/results")) SD_MMC.mkdir("/results");
    if (!SD_MMC.exists("/images"))  SD_MMC.mkdir("/images");
    _countFiles();

    uint8_t cardType = SD_MMC.cardType();
    Serial.print("[SD] Card type: ");
    switch (cardType) {
      case CARD_MMC:  Serial.println("MMC");  break;
      case CARD_SD:   Serial.println("SD");   break;
      case CARD_SDHC: Serial.println("SDHC"); break;
      default:        Serial.println("Unknown"); break;
    }
    Serial.printf("[SD] SUCCESS! %s total, %s used, %d images, %d results\n",
                  formatBytes(totalBytes).c_str(),
                  formatBytes(usedBytes).c_str(),
                  _imageCount, _resultCount);
    return true;
  }

  void _countFiles() {
    _resultCount = _countInDir("/results");
    _imageCount  = _countInDir("/images");
  }

  int _countInDir(const char* path) {
    File dir = SD_MMC.open(path);
    if (!dir || !dir.isDirectory()) return 0;
    int count = 0;
    File entry = dir.openNextFile();
    while (entry) {
      if (!entry.isDirectory()) count++;
      entry.close();  // C5: close file handle
      entry = dir.openNextFile();
    }
    dir.close();  // C5: close directory handle
    return count;
  }

  int _listImagesInDir(const char* dirPath, String paths[], int startIdx, int maxCount) {
    File dir = SD_MMC.open(dirPath);
    if (!dir || !dir.isDirectory()) return 0;
    int count = 0;
    File entry = dir.openNextFile();
    while (entry && (startIdx + count) < maxCount) {
      if (!entry.isDirectory()) {
        String name = String(entry.name());
        int slash = name.lastIndexOf('/');
        if (slash >= 0) name = name.substring(slash + 1);
        String lower = name;
        lower.toLowerCase();
        if (lower.endsWith(".jpg") || lower.endsWith(".jpeg") ||
            lower.endsWith(".png") || lower.endsWith(".bmp")) {
          String fullPath = String(dirPath);
          if (!fullPath.endsWith("/")) fullPath += "/";
          fullPath += name;
          paths[startIdx + count] = fullPath;
          count++;
        }
      }
      entry.close();  // C5: close file handle
      entry = dir.openNextFile();
    }
    dir.close();  // C5: close directory handle
    return count;
  }
};
