# ESP32-S3 Camera SD Logger

This project uses an ESP32-S3 module with a camera and microSD card to capture JPEG images and store them on the SD card.  
A push button triggers a capture, and a WS2812 LED is used as a simple status indicator.

## Features

- Capture JPEG images from an ESP32-S3 camera module (OV2640 / OV3660, depending on your board)
- Store images as `p<N>.jpg` on the SD card (`/sdcard`)
- Persistent image counter stored in NVS, so numbering continues across reboots
- Robust handling of SD card removal:
  - If the SD card is missing, the device waits until it is re-inserted
  - If the SD card disappears during operation, the WS2812 turns red and the SD driver is unmounted
  - On the next button press, the code retries mounting the SD card
- Simple status LED (WS2812):
  - White while capturing
  - Blinking while waiting for SD card
  - Red on SD error

## Hardware setup

- **MCU**: ESP32-S3 module (ESP32-S3-WROOM)
- **Camera**: Compatible camera module (e.g. OV2640)  
- **SD card**: Wired to SDMMC 1-bit mode:

  SD_CLK -> GPIO 39  
  SD_CMD -> GPIO 38  
  SD_D0  -> GPIO 40  

- **Button**: GPIO0 with pull-up
- **WS2812 LED**: GPIO48 (check board)

## Requirements

- ESP-IDF v5.5.x
- PSRAM enabled
- Working toolchain

## Build & flash

```
idf.py set-target esp32s3
idf.py build
idf.py flash monitor
```

## Usage

Insert SD card → boot → press button → images saved as `p<N>.jpg`.

If SD removed: LED red + automatic unmount.  
On next button press: device waits until SD reinserted and re-mounts.

## License

MIT.
