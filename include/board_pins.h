// Pin map for Sunton ESP32-8048S043C / 8048S070C (taken from the GFX library's
// board examples). Check against your board's documentation if the screen
// stays black or colours look wrong.
#pragma once

#define SCREEN_W 800
#define ROTATION_NORMAL 0
#define ROTATION_INVERTED 2
#define SCREEN_H 480

#if defined(BOARD_WAVESHARE_7)
#define kBoardName "Waveshare ESP32-S3 7in"
// ---------------------------------------------------------------------------
// Waveshare ESP32-S3-Touch-LCD-7 (800x480, GT911, ESP32-S3 N16R8).
// Pins from Waveshare's wiki table / Arduino_GFX example; timings from the
// NuttX board page (16 MHz, HSYNC 4/8/8, VSYNC 4/8/8).
// Backlight, LCD reset and touch reset sit on a CH422G I/O expander (I2C),
// so the backlight is on/off only (no PWM dimming on this board).
#define HAS_CH422G 1
#define PIN_BACKLIGHT -1
#define PIN_DE 5
#define PIN_VSYNC 3
#define PIN_HSYNC 46
#define PIN_PCLK 7
#define PIN_R0 1
#define PIN_R1 2
#define PIN_R2 42
#define PIN_R3 41
#define PIN_R4 40
#define PIN_G0 39
#define PIN_G1 0
#define PIN_G2 45
#define PIN_G3 48
#define PIN_G4 47
#define PIN_G5 21
#define PIN_B0 14
#define PIN_B1 38
#define PIN_B2 18
#define PIN_B3 17
#define PIN_B4 10
#define PIN_TOUCH_SDA 8
#define PIN_TOUCH_SCL 9
#define PIN_TOUCH_INT 4
#define PIN_TOUCH_RST -1      // EXIO1 on the CH422G
#define CH422G_EXIO_TP_RST 1
#define CH422G_EXIO_BL 2
#define CH422G_EXIO_LCD_RST 3
#define CH422G_EXIO_SD_CS 4
// micro-SD on SPI: the card's CS is EXIO4 on the expander (held low), so the SD driver gets a spare
// GPIO as a dummy CS. UNTESTED on hardware: if the card is not found, try another free GPIO here.
#define PIN_SD_MOSI 11
#define PIN_SD_SCK 12
#define PIN_SD_MISO 13
#define PIN_SD_CS 6
#define HSYNC_FRONT 8
#define HSYNC_PULSE 4
#define HSYNC_BACK 8
#define VSYNC_FRONT 8
#define VSYNC_PULSE 4
#define VSYNC_BACK 8
#define PCLK_HZ 16000000
#define TOUCH_ROTATION ROTATION_NORMAL
#ifndef PIN_BUZZER
#define PIN_BUZZER -1
#endif

#else
#if defined(PANEL_7IN)
#define kBoardName "Sunton ESP32-S3 7in"
#define PIN_SD_MOSI 11
#define PIN_SD_SCK 12
#define PIN_SD_MISO 13
#define PIN_SD_CS 10
#else
#define kBoardName "Sunton ESP32-S3 4.3in"
#define PIN_SD_MOSI 11
#define PIN_SD_SCK 12
#define PIN_SD_MISO 13
#define PIN_SD_CS 10
#endif
// ---------------------------------------------------------------------------
// Sunton boards
#define PIN_BACKLIGHT 2

// RGB565 parallel panel
#define PIN_DE 40
#define PIN_VSYNC 41
#define PIN_HSYNC 39
#define PIN_PCLK 42
#define PIN_R0 45
#define PIN_R1 48
#define PIN_R2 47
#define PIN_R3 21
#define PIN_R4 14
#define PIN_G0 5
#define PIN_G1 6
#define PIN_G2 7
#define PIN_G3 15
#define PIN_G4 16
#define PIN_G5 4
#define PIN_B0 8
#define PIN_B1 3
#define PIN_B2 46
#define PIN_B3 9
#define PIN_B4 1

// GT911 capacitive touch (I2C)
#define PIN_TOUCH_SDA 19
#define PIN_TOUCH_SCL 20
#define PIN_TOUCH_INT -1
#define PIN_TOUCH_RST 38

#if defined(PANEL_7IN)
  #define HSYNC_FRONT 210
  #define HSYNC_PULSE 30
  #define HSYNC_BACK 16
  #define VSYNC_FRONT 22
  #define VSYNC_PULSE 13
  #define VSYNC_BACK 10
  #define PCLK_HZ 16000000
#else  // 4.3"
  #define HSYNC_FRONT 8
  #define HSYNC_PULSE 4
  #define HSYNC_BACK 8
  #define VSYNC_FRONT 8
  #define VSYNC_PULSE 4
  #define VSYNC_BACK 8
  #define PCLK_HZ 16000000
#endif

// Optional piezo buzzer (e.g. on a free GPIO of the extension header). -1 = none.
#ifndef PIN_BUZZER
#define PIN_BUZZER -1
#endif
#endif  // board

#ifndef TOUCH_ROTATION
#define TOUCH_ROTATION ROTATION_INVERTED   // Sunton batches report touch mirrored
#endif
