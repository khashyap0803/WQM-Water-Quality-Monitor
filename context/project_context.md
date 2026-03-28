# WQM - Water Quality Monitor — Project Context

## Project Overview
An ESP32-S3 based Water Quality Monitor that captures images of water test strips, processes them via on-device ML and cloud inference, and displays results on a touchscreen TFT display. Results are stored on an SD card.

## Hardware
| Component | Model / Details |
|---|---|
| MCU | ESP32-S3 DevKitC-1 **N8R2** (8MB Flash, 2MB PSRAM, QSPI) |
| Display | EmbetronicX 3.5" SPI TFT, ILI9488 driver, 480×320, resistive touch |
| SD Card | External MicroSD card adapter module (SPI), FAT32 formatted, already has PNG/JPG images |
| Camera | ESP32-S3-CAM module *(not yet received — Phase 2)* |
| Cloud ML | Water quality inference model *(not yet ready — Phase 2)* |

### ESP32-S3 N8R2 — GPIO Restrictions
- **GPIO 35, 36, 37** — reserved for internal Octal SPI flash/PSRAM. **DO NOT USE.**
- **GPIO 0** — boot strapping pin (avoid for critical I/O).
- **GPIO 19, 20** — USB D−/D+ on DevKitC-1. Avoid if using USB.
- **GPIO 26–32** — not exposed on most DevKitC-1 boards.

### EmbetronicX 3.5" TFT Display Pins
The display PCB has **14 pins** on the header. From left to right (looking at the pin labels):

| Pin Label | Function |
|---|---|
| VCC | Power (3.3V) |
| GND | Ground |
| CS | LCD Chip Select |
| RST | LCD Reset |
| DC | Data / Command select |
| SDI (MOSI) | SPI Data In |
| SCK | SPI Clock |
| LED | Backlight (3.3V = always on) |
| SDO (MISO) | SPI Data Out |
| T_CLK | Touch SPI Clock |
| T_CS | Touch Chip Select |
| T_DIN | Touch SPI Data In (MOSI) |
| T_DO | Touch SPI Data Out (MISO) |
| T_IRQ | Touch Interrupt (optional) |

### MicroSD Card Adapter Module Pins
| Pin | Function |
|---|---|
| VCC | Power (3.3V or 5V if module has regulator) |
| GND | Ground |
| MISO | SPI Data Out |
| MOSI | SPI Data In |
| SCK | SPI Clock |
| CS | Chip Select |

---

## Wiring Plan (ESP32-S3 DevKitC-1 N8R2)

We use **two separate SPI "channels"**:
1. **Hardware SPI (SPI2/HSPI)** — for the TFT display (fast, hardware-driven)
2. **Bit-banged SPI** — for the touch controller (software-driven, proven working)

The SD card module **shares** the hardware SPI bus with the TFT but has its own CS pin.

### Complete Wiring Table

#### TFT Display (ILI9488) — Hardware SPI
| TFT Pin | → | ESP32-S3 GPIO | Notes |
|---|---|---|---|
| VCC | → | **3V3** | 3.3V power rail |
| GND | → | **GND** | Common ground |
| CS | → | **GPIO 10** | LCD chip select |
| RST | → | **GPIO 4** | LCD reset |
| DC | → | **GPIO 2** | Data/Command |
| SDI (MOSI) | → | **GPIO 11** | SPI MOSI |
| SCK | → | **GPIO 12** | SPI Clock |
| LED | → | **3V3** | Backlight always on |
| SDO (MISO) | → | **GPIO 13** | SPI MISO |

#### Touch Controller — Bit-Banged SPI
| Touch Pin | → | ESP32-S3 GPIO | Notes |
|---|---|---|---|
| T_CS | → | **GPIO 14** | Touch chip select |
| T_CLK | → | **GPIO 18** | Touch clock (software) |
| T_DIN | → | **GPIO 17** | Touch data in (MOSI) |
| T_DO | → | **GPIO 16** | Touch data out (MISO) |
| T_IRQ | → | *(not connected)* | Not used — we poll instead |

#### MicroSD Card Adapter — Shares Hardware SPI
| SD Pin | → | ESP32-S3 GPIO | Notes |
|---|---|---|---|
| VCC | → | **3V3** | 3.3V (or 5V if module has regulator) |
| GND | → | **GND** | Common ground |
| MISO | → | **GPIO 13** | Shared with TFT MISO |
| MOSI | → | **GPIO 11** | Shared with TFT MOSI |
| SCK | → | **GPIO 12** | Shared with TFT SCK |
| CS | → | **GPIO 41** | SD card chip select (separate from TFT) |

### Wiring Diagram (Text)
```
ESP32-S3 DevKitC-1 N8R2
┌──────────────────────────────┐
│                              │
│  3V3 ──────┬─── TFT VCC     │
│            ├─── TFT LED     │
│            └─── SD VCC      │
│                              │
│  GND ──────┬─── TFT GND     │
│            └─── SD GND      │
│                              │
│  GPIO 2  ───── TFT DC       │
│  GPIO 4  ───── TFT RST      │
│  GPIO 10 ───── TFT CS       │
│  GPIO 11 ──┬── TFT MOSI     │  ← Shared SPI Bus
│            └── SD  MOSI     │
│  GPIO 12 ──┬── TFT SCK      │  ← Shared SPI Bus
│            └── SD  SCK      │
│  GPIO 13 ──┬── TFT MISO     │  ← Shared SPI Bus
│            └── SD  MISO     │
│  GPIO 41 ───── SD  CS       │
│                              │
│  GPIO 14 ───── T_CS         │  ← Touch (Bit-banged)
│  GPIO 16 ───── T_DO         │
│  GPIO 17 ───── T_DIN        │
│  GPIO 18 ───── T_CLK        │
│                              │
└──────────────────────────────┘
```

### Wiring Tips
1. **Keep wires short** — SPI signals degrade over long jumper wires
2. **Connect all GNDs together** — TFT, SD card, and ESP32 must share a common ground
3. **3.3V only** — The ESP32-S3 is 3.3V logic. If your SD card module has a built-in regulator, you *can* power it from 5V (the VIN/USB pin), but the SPI data lines must be 3.3V
4. **SD card format** — Must be FAT32 (your existing card with PNG/JPG should be fine)
5. **Hot-swapping** — Don't insert/remove SD card while powered on

---

## Proven Reference Code (Touch Test — Working)

This code was previously tested and **confirmed working** on the same hardware:

```cpp
#include <Arduino.h>
#include <SPI.h>
#include <TFT_eSPI.h>
#include <vector>
#include <algorithm>

// --- WIRING ---
#define T_CS_PIN   14
#define T_CLK_PIN  18
#define T_MOSI_PIN 17
#define T_MISO_PIN 16

// --- CALIBRATION ---
#define CALIB_X_MIN  200  
#define CALIB_X_MAX  3900
#define CALIB_Y_MIN  3950
#define CALIB_Y_MAX  200  

TFT_eSPI tft = TFT_eSPI();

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
    }

    bool getTouch(int *x, int *y, int *z) {
      uint16_t rawZ = readRaw(0xB1);
      if (rawZ > 100 && rawZ < 4000) {
        *z = rawZ;
        int rawX = readSmooth(0xD1);
        int rawY = readSmooth(0x91);
        *x = map(rawY, CALIB_Y_MIN, CALIB_Y_MAX, 0, 480);
        *y = map(rawX, CALIB_X_MIN, CALIB_X_MAX, 320, 0);
        *x = constrain(*x, 0, 480);
        *y = constrain(*y, 0, 320);
        return true;
      }
      return false;
    }

  private:
    int readRaw(uint8_t cmd) {
      int result = 0;
      digitalWrite(T_CS_PIN, LOW);
      for(int i=0; i<8; i++) {
        digitalWrite(T_MOSI_PIN, (cmd & 0x80) ? HIGH : LOW);
        digitalWrite(T_CLK_PIN, HIGH); digitalWrite(T_CLK_PIN, LOW);
        cmd <<= 1;
      }
      digitalWrite(T_CLK_PIN, HIGH); digitalWrite(T_CLK_PIN, LOW);
      for(int i=0; i<12; i++) {
        result <<= 1;
        digitalWrite(T_CLK_PIN, HIGH);
        if(digitalRead(T_MISO_PIN)) result++;
        digitalWrite(T_CLK_PIN, LOW);
      }
      digitalWrite(T_CS_PIN, HIGH);
      return result;
    }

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

TouchDriver touch;

void setup() {
  touch.begin();
  tft.init();
  tft.setRotation(1);
  tft.fillScreen(TFT_BLACK);
  tft.fillRect(0, 0, 480, 40, TFT_DARKGREY);
  tft.setTextColor(TFT_WHITE, TFT_DARKGREY);
  tft.drawCentreString("SMOOTH & FULLSCREEN", 240, 10, 2);
  tft.fillRect(400, 5, 70, 30, TFT_RED);
  tft.drawString("CLR", 420, 12, 2);
}

void loop() {
  int x, y, z;
  if (touch.getTouch(&x, &y, &z)) {
    if (x > 400 && y < 40) {
      tft.fillScreen(TFT_BLACK);
      tft.fillRect(0, 0, 480, 40, TFT_DARKGREY);
      tft.drawCentreString("SMOOTH & FULLSCREEN", 240, 10, 2);
      tft.fillRect(400, 5, 70, 30, TFT_RED);
      tft.drawString("CLR", 420, 12, 2);
      delay(200);
    } else {
      tft.fillCircle(x, y, 2, TFT_CYAN);
    }
  }
}
```

## Proven PlatformIO Config (Working)

```ini
[env:esp32-s3-devkitc-1]
platform = espressif32 @ 6.5.0
board = esp32-s3-devkitc-1
framework = arduino
monitor_speed = 115200

board_upload.flash_size = 8MB
board_build.partitions = default_8MB.csv
board_build.arduino.memory_type = qio_qspi

build_flags = 
    -DBOARD_HAS_PSRAM
    -DTOUCH_CS=-1
    -DUSER_SETUP_LOADED=1
    -DILI9488_DRIVER=1
    -DTFT_MOSI=11
    -DTFT_SCLK=12
    -DTFT_CS=10
    -DTFT_DC=2
    -DTFT_RST=4
    -DTFT_MISO=13
    -DLOAD_GLCD=1
    -DLOAD_FONT2=1
    -DLOAD_FONT4=1
    -DSPI_FREQUENCY=27000000

lib_deps = 
    bodmer/TFT_eSPI @ ^2.5.43
    https://github.com/PaulStoffregen/XPT2046_Touchscreen.git
    SPI
```

---

## Phase Plan

### Phase 1 — Interactive OS UI *(Current)*
- Complete wiring of TFT + Touch + SD card
- Build interactive OS-like UI with screens: Home, Test, Results, Settings
- Navigation via touch, status bar, card-based dark theme
- SD card read/write (results JSON, image browsing)

### Phase 2 — Camera + ML + Cloud *(Future)*
- Integrate ESP32-S3-CAM module
- On-device ML for image clarity check
- Cloud upload & result retrieval
- End-to-end water quality test workflow
