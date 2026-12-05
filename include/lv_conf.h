// Minimal LVGL 9 config; everything not set here uses LVGL's defaults.
#if 1
#ifndef LV_CONF_H
#define LV_CONF_H

#define LV_COLOR_DEPTH 16

// Use the C library malloc so big buffers land in PSRAM.
#define LV_USE_STDLIB_MALLOC LV_STDLIB_CLIB
#define LV_USE_STDLIB_STRING LV_STDLIB_CLIB
#define LV_USE_STDLIB_SPRINTF LV_STDLIB_CLIB

#define LV_DEF_REFR_PERIOD 30   // ~33 fps: less PSRAM traffic, steadier RGB panel
#define LV_DPI_DEF 160

#define LV_USE_LOG 0
#define LV_USE_ASSERT_NULL 1
#define LV_USE_ASSERT_MALLOC 1

#define LV_FONT_MONTSERRAT_14 1
#define LV_FONT_MONTSERRAT_16 1
#define LV_FONT_MONTSERRAT_20 1
#define LV_FONT_MONTSERRAT_28 1
#define LV_FONT_MONTSERRAT_40 1
#define LV_FONT_DEFAULT &lv_font_montserrat_16

#define LV_USE_THEME_DEFAULT 1
#define LV_THEME_DEFAULT_DARK 1

#define LV_USE_ARC 1
#define LV_USE_BAR 1
#define LV_USE_BUTTON 1
#define LV_USE_BUTTONMATRIX 1
#define LV_USE_LABEL 1
#define LV_USE_SLIDER 1
#define LV_USE_SWITCH 1
#define LV_USE_TABVIEW 1
#define LV_USE_MSGBOX 1
#define LV_USE_FLEX 1
#define LV_USE_IMAGE 1
#define LV_USE_TEXTAREA 1
#define LV_USE_KEYBOARD 1
#define LV_USE_CHART 1
#define LV_USE_SPINNER 1
#define LV_USE_LODEPNG 1          // model thumbnails (PNG from the 3MF)
#define LV_USE_QRCODE 1           // HMS fix-guide links on the error screen
#define LV_USE_LINE 1             // filament path animation
#define LV_USE_TJPGD 1            // camera frames (JPEG)
#define LV_GRADIENT_MAX_STOPS 8   // rainbow hue slider
#define LV_CACHE_DEF_SIZE (3 * 1024 * 1024)  // decoded thumbnails: file grid + job + history (PSRAM)

#endif  // LV_CONF_H
#endif
