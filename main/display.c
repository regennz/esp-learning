#include "display.h"

#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "esp_log.h"
#include "esp_heap_caps.h"
#include "driver/gpio.h"
#include "driver/spi_master.h"
#include "esp_timer.h"
#include "lvgl.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_panel_ops.h"
#include "esp_lcd_panel_vendor.h"
#include "esp_lcd_ili9341.h"

static const char *TAG = "DISPLAY";

// LVGL/Display globals
static esp_lcd_panel_io_handle_t s_lcd_io = NULL;
static esp_lcd_panel_handle_t s_lcd_panel = NULL;
static lv_disp_draw_buf_t s_lvgl_draw_buf;
static lv_disp_t *s_lvgl_disp = NULL;
static lv_obj_t *s_label = NULL;
static esp_timer_handle_t s_lvgl_tick_timer = NULL;
static QueueHandle_t s_ui_queue = NULL; // queue of char* (heap-allocated strings)

// Kconfig bindings
#include "sdkconfig.h"
#define LCD_HRES             CONFIG_LCD_HRES
#define LCD_VRES             CONFIG_LCD_VRES
#define LCD_PIN_BL           CONFIG_LCD_PIN_BL

static void lv_tick_timer_cb(void *arg) { lv_tick_inc(2); }

static void lvgl_flush_cb(lv_disp_drv_t *disp_drv, const lv_area_t *area, lv_color_t *color_map)
{
    int x1 = area->x1;
    int y1 = area->y1;
    int x2 = area->x2;
    int y2 = area->y2;
    esp_lcd_panel_draw_bitmap(s_lcd_panel, x1, y1, x2 + 1, y2 + 1, color_map);
    lv_disp_flush_ready(disp_drv);
}

static void ui_task(void *pv)
{
    s_label = lv_label_create(lv_scr_act());
    lv_obj_set_width(s_label, LCD_HRES - 10);
    lv_label_set_long_mode(s_label, LV_LABEL_LONG_WRAP);
    lv_obj_align(s_label, LV_ALIGN_TOP_LEFT, 5, 5);
    lv_label_set_text(s_label, "Press BOOT to fetch a random card...");

    for (;;) {
        lv_timer_handler();
        char *new_text = NULL;
        if (xQueueReceive(s_ui_queue, &new_text, pdMS_TO_TICKS(5)) == pdTRUE) {
            if (new_text) {
                lv_label_set_text(s_label, new_text);
                free(new_text);
            }
        }
        vTaskDelay(pdMS_TO_TICKS(10));
    }
}

bool display_init_and_start(void)
{
    // Try two common mappings. First: VSPI 18/23 + (CS=5, DC=16, RST=17)
    // Second: HSPI 14/13/12 + (CS=15, DC=2, RST=-1 tied to EN)
    const struct { spi_host_device_t host; int sclk; int mosi; int miso; int cs; int dc; int rst; int hz; } maps[] = {
        { SPI3_HOST, 18, 23, -1, 5, 16, 17, 20000000 },
        { SPI2_HOST, 14, 13, 12, 15, 2, -1, 20000000 },
    };

    for (size_t i = 0; i < sizeof(maps)/sizeof(maps[0]); ++i) {
        spi_bus_config_t buscfg = {
            .mosi_io_num = maps[i].mosi,
            .miso_io_num = maps[i].miso,
            .sclk_io_num = maps[i].sclk,
            .quadwp_io_num = -1,
            .quadhd_io_num = -1,
            .max_transfer_sz = LCD_HRES * 40 * sizeof(lv_color_t),
            .flags = SPICOMMON_BUSFLAG_MASTER,
        };
        if (spi_bus_initialize(maps[i].host, &buscfg, SPI_DMA_CH_AUTO) != ESP_OK) continue;
        esp_lcd_panel_io_spi_config_t io_config = {
            .dc_gpio_num = maps[i].dc,
            .cs_gpio_num = maps[i].cs,
            .pclk_hz = maps[i].hz,
            .lcd_cmd_bits = 8,
            .lcd_param_bits = 8,
            .spi_mode = 0,
            .trans_queue_depth = 10,
        };
        if (esp_lcd_new_panel_io_spi(maps[i].host, &io_config, &s_lcd_io) != ESP_OK) {
            spi_bus_free(maps[i].host);
            continue;
        }
        esp_lcd_panel_dev_config_t panel_config = {
            .reset_gpio_num = maps[i].rst,
            .color_space = ESP_LCD_COLOR_SPACE_RGB,
            .bits_per_pixel = 16,
            .vendor_config = NULL,
        };
        if (esp_lcd_new_panel_ili9341(s_lcd_io, &panel_config, &s_lcd_panel) == ESP_OK &&
            esp_lcd_panel_reset(s_lcd_panel) == ESP_OK &&
            esp_lcd_panel_init(s_lcd_panel) == ESP_OK) {
            ESP_LOGI(TAG, "Panel OK host=%d sclk=%d mosi=%d cs=%d dc=%d rst=%d clk=%d",
                     maps[i].host, maps[i].sclk, maps[i].mosi, maps[i].cs, maps[i].dc, maps[i].rst, maps[i].hz);
            break;
        }
        if (s_lcd_panel) { esp_lcd_panel_del(s_lcd_panel); s_lcd_panel = NULL; }
        if (s_lcd_io) { esp_lcd_panel_io_del(s_lcd_io); s_lcd_io = NULL; }
        spi_bus_free(maps[i].host);
    }
    if (!s_lcd_panel) {
        ESP_LOGE(TAG, "Display init failed");
        return false;
    }
    esp_lcd_panel_disp_on_off(s_lcd_panel, true);

    if (LCD_PIN_BL >= 0) {
        gpio_config_t io_conf = {
            .intr_type = GPIO_INTR_DISABLE,
            .mode = GPIO_MODE_OUTPUT,
            .pin_bit_mask = (1ULL << LCD_PIN_BL),
            .pull_down_en = 0,
            .pull_up_en = 0,
        };
        gpio_config(&io_conf);
        gpio_set_level(LCD_PIN_BL, 1);
    }

    lv_init();
    size_t buf_pixels = LCD_HRES * 40;
    lv_color_t *buf1 = (lv_color_t *)heap_caps_malloc(buf_pixels * sizeof(lv_color_t), MALLOC_CAP_DMA);
    lv_color_t *buf2 = (lv_color_t *)heap_caps_malloc(buf_pixels * sizeof(lv_color_t), MALLOC_CAP_DMA);
    lv_disp_draw_buf_init(&s_lvgl_draw_buf, buf1, buf2, buf_pixels);

    static lv_disp_drv_t disp_drv;
    lv_disp_drv_init(&disp_drv);
    disp_drv.hor_res = LCD_HRES;
    disp_drv.ver_res = LCD_VRES;
    disp_drv.flush_cb = lvgl_flush_cb;
    disp_drv.draw_buf = &s_lvgl_draw_buf;
    s_lvgl_disp = lv_disp_drv_register(&disp_drv);

    const esp_timer_create_args_t periodic_timer_args = {
        .callback = &lv_tick_timer_cb,
        .arg = NULL,
        .dispatch_method = ESP_TIMER_TASK,
        .name = "lv_tick"
    };
    ESP_ERROR_CHECK(esp_timer_create(&periodic_timer_args, &s_lvgl_tick_timer));
    ESP_ERROR_CHECK(esp_timer_start_periodic(s_lvgl_tick_timer, 2000));

    s_ui_queue = xQueueCreate(2, sizeof(char*));
    xTaskCreate(ui_task, "ui_task", 6144, NULL, 6, NULL);
    return true;
}

void display_post_text(const char *text)
{
    if (!s_ui_queue || !text) return;
    size_t len = strlen(text);
    char *copy = malloc(len + 1);
    if (!copy) return;
    memcpy(copy, text, len + 1);
    xQueueSend(s_ui_queue, &copy, 0);
}

