#pragma once

#include <stdbool.h>

// Initialize SPI panel and LVGL, start UI task. Returns true on success.
bool display_init_and_start(void);

// Post text to the LVGL label (copied internally).
void display_post_text(const char *text);

