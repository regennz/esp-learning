#ifndef LV_CONF_H
#define LV_CONF_H

// Minimal LVGL v8 config for ESP32 with 16-bit RGB565 and no demos/examples

#define LV_USE_OS           LV_OS_FREERTOS

#define LV_COLOR_DEPTH      16
#define LV_COLOR_16_SWAP    0

#define LV_USE_GPU_STM32_DMA2D   0
#define LV_USE_GPU_NXP_PXP       0
#define LV_USE_GPU_SDL           0

#define LV_USE_LOG          0

// Disable all demos and examples to reduce binary size
#define LV_BUILD_EXAMPLES   0
#define LV_USE_DEMO_WIDGETS 0
#define LV_USE_DEMO_MUSIC   0
#define LV_USE_DEMO_BENCHMARK 0
#define LV_USE_DEMO_STRESS  0
#define LV_USE_DEMO_KEYPAD_AND_ENCODER 0

// Disable heavyweight external libs
#define LV_USE_FREETYPE     0
#define LV_USE_PNG          0
#define LV_USE_BMP          0
#define LV_USE_GIF          0
#define LV_USE_SJPG         0
#define LV_USE_RLOTTIE      0
#define LV_USE_QRCODE       0
#define LV_USE_FFMPEG       0

// Fonts: enable only one small default font
#define LV_FONT_MONTSERRAT_14    1
#define LV_FONT_DEFAULT          &lv_font_montserrat_14

// Text encoding
#define LV_TXT_ENC LV_TXT_ENC_UTF8

// Tick is provided by app via lv_tick_inc()
#define LV_TICK_CUSTOM     0

#endif // LV_CONF_H

