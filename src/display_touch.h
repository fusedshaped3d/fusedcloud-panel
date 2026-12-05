#pragma once
#include <stdint.h>

// Start the RGB panel, GT911 touch and LVGL display/input drivers.
bool displayTouchBegin();
void setBacklight(uint8_t percent);  // 0..100
uint32_t msSinceLastTouch();
