#pragma once
#include <stdint.h>

// Start the RGB panel, GT911 touch and LVGL display/input drivers.
bool displayTouchBegin();
void setBacklight(uint8_t percent);  // 0..100
uint32_t msSinceLastTouch();

// Before / without LVGL: text straight on the panel (boot report, safe mode, hardware test).
// Each line is 30 px high; line 0 is the top. Does nothing if the panel failed to start.
void diagClear(uint16_t rgb565 = 0x0000);
void diagLine(int line, const char* text, uint16_t rgb565 = 0xFFFF, uint8_t size = 2);
void diagRect(int x, int y, int w, int h, uint16_t rgb565);
bool touchPoint(int& x, int& y);   // raw GT911 read (hardware test)
bool displayReady();
int displayError();        // 0 ok, 1 no PSRAM, 2 RGB panel failed, 3 draw buffers
void blinkError(int n);   // flash the backlight n times (no picture available)
int displayPclkMhz();             // LCD pixel clock in use
void displaySetPclkMhz(int mhz);  // saved; used from the next start
bool touchFound();                // GT911 answered on I2C at start-up
