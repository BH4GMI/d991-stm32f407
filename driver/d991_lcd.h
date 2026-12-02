#ifndef D991_LCD_H
#define D991_LCD_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define D991_LCD_WIDTH             192u
#define D991_LCD_RAM_HEIGHT         64u
#define D991_LCD_GRAPHICS_HEIGHT    63u
#define D991_LCD_PAGES               8u
#define D991_LCD_FRAMEBUFFER_SIZE 1536u
#define D991_LCD_ICON_COUNT          20u
#define D991_LCD_ICON_COLUMNS_INIT   {7u, 15u, 23u, 31u, 47u, 55u, 63u, 71u, 79u, 87u, \
                                      95u, 103u, 111u, 127u, 135u, 143u, 151u, 159u, 175u, 183u}

typedef enum {
    D991_LCD_OK = 0,
    D991_LCD_ERROR_ARGUMENT = -1,
    D991_LCD_ERROR_BUS = -2
} d991_lcd_result_t;

typedef enum {
    D991_LCD_REFRESH_COMPATIBLE = 0,
    D991_LCD_REFRESH_CONTIGUOUS = 1
} d991_lcd_refresh_mode_t;

typedef enum {
    D991_LCD_ICON_SHIFT = 0,
    D991_LCD_ICON_ALPHA,
    D991_LCD_ICON_MEMORY,
    D991_LCD_ICON_X_INPUT,
    D991_LCD_ICON_ROOT,
    D991_LCD_ICON_DEGREE,
    D991_LCD_ICON_RADIAN,
    D991_LCD_ICON_GRADIAN,
    D991_LCD_ICON_FIX,
    D991_LCD_ICON_SCI,
    D991_LCD_ICON_EXPONENT,
    D991_LCD_ICON_I_PROMPT,
    D991_LCD_ICON_IMAGINARY,
    D991_LCD_ICON_HOLLOW_DOWN,
    D991_LCD_ICON_LEFT,
    D991_LCD_ICON_DOWN,
    D991_LCD_ICON_UP,
    D991_LCD_ICON_RIGHT,
    D991_LCD_ICON_PAUSE,
    D991_LCD_ICON_SOLAR
} d991_lcd_icon_t;

typedef struct {
    void *context;
    void (*write_data_bus)(void *context, uint8_t value);
    uint8_t (*read_data_bus)(void *context);
    void (*set_data_bus_output)(void *context, bool output);
    void (*set_cs)(void *context, bool high);
    void (*set_rd)(void *context, bool high);
    void (*set_wr)(void *context, bool high);
    void (*set_rs)(void *context, bool data_mode);
    void (*set_reset)(void *context, bool high);
    void (*delay_ms)(void *context, uint32_t milliseconds);
    void (*bus_delay)(void *context);
} d991_lcd_bus_t;

typedef struct {
    d991_lcd_bus_t bus;
    uint8_t framebuffer[D991_LCD_FRAMEBUFFER_SIZE];
    uint8_t sent_framebuffer[D991_LCD_FRAMEBUFFER_SIZE];
    bool sent_framebuffer_valid;
    bool selected;
    bool initialized;
} d991_lcd_t;

d991_lcd_result_t d991_lcd_create(d991_lcd_t *lcd, const d991_lcd_bus_t *bus);
d991_lcd_result_t d991_lcd_hardware_reset(d991_lcd_t *lcd);
d991_lcd_result_t d991_lcd_init(d991_lcd_t *lcd);
/* Upload the caller's prepared framebuffer before enabling display. */
d991_lcd_result_t d991_lcd_init_at_contrast(d991_lcd_t *lcd, uint8_t contrast);

d991_lcd_result_t d991_lcd_write_commands(d991_lcd_t *lcd, const uint8_t *commands, size_t count);
d991_lcd_result_t d991_lcd_write_data(d991_lcd_t *lcd, const uint8_t *data, size_t count);
d991_lcd_result_t d991_lcd_read_status(d991_lcd_t *lcd, uint8_t *status);

void d991_lcd_clear_buffer(d991_lcd_t *lcd, bool black);
bool d991_lcd_set_raw_pixel(d991_lcd_t *lcd, uint16_t x, uint8_t y, bool black);
bool d991_lcd_get_raw_pixel(const d991_lcd_t *lcd, uint16_t x, uint8_t y);
bool d991_lcd_set_graphics_pixel(d991_lcd_t *lcd, uint16_t x, uint8_t y, bool black);
bool d991_lcd_set_icon(d991_lcd_t *lcd, d991_lcd_icon_t icon, bool on);
bool d991_lcd_get_icon(const d991_lcd_t *lcd, d991_lcd_icon_t icon);
void d991_lcd_draw_line(d991_lcd_t *lcd, int16_t x0, int16_t y0,
                        int16_t x1, int16_t y1, bool black);
void d991_lcd_fill_rect(d991_lcd_t *lcd, int16_t x, int16_t y,
                        uint16_t width, uint16_t height, bool black);
void d991_lcd_blit_1bpp(d991_lcd_t *lcd, int16_t x, int16_t y,
                        uint16_t width, uint16_t height,
                        const uint8_t *bitmap, size_t stride_bytes,
                        bool transparent, bool foreground_black);

d991_lcd_result_t d991_lcd_refresh(d991_lcd_t *lcd, d991_lcd_refresh_mode_t mode);
/* Per-page dirty columns, coalescing identical adjacent ranges. Unchanged
   pages produce no bus writes; invalidated cache forces a complete refresh. */
d991_lcd_result_t d991_lcd_refresh_changed(d991_lcd_t *lcd,
                                           d991_lcd_refresh_mode_t mode);
d991_lcd_result_t d991_lcd_refresh_compatible(d991_lcd_t *lcd);
d991_lcd_result_t d991_lcd_refresh_contiguous(d991_lcd_t *lcd);
/* Sends one framebuffer rectangle; on success the matching bytes of
   sent_framebuffer are updated, so later differential refreshes never assume
   the panel already has content that only this direct transfer delivered. */
d991_lcd_result_t d991_lcd_refresh_region(d991_lcd_t *lcd, uint16_t x,
                                           uint8_t y, uint16_t width,
                                           uint8_t height,
                                           d991_lcd_refresh_mode_t mode);
d991_lcd_result_t d991_lcd_set_contrast(d991_lcd_t *lcd, uint8_t level);
uint32_t d991_lcd_count_on_pixels(const d991_lcd_t *lcd);
d991_lcd_result_t d991_lcd_set_display_enabled(d991_lcd_t *lcd, bool enabled);
/* IST3020 sleep. Recovery is by LCD hardware reset and normal initialization. */
d991_lcd_result_t d991_lcd_enter_sleep(d991_lcd_t *lcd);
d991_lcd_result_t d991_lcd_set_all_pixels(d991_lcd_t *lcd, bool enabled);
d991_lcd_result_t d991_lcd_set_reverse(d991_lcd_t *lcd, bool reverse);

extern const uint8_t d991_lcd_icon_columns[D991_LCD_ICON_COUNT];

#ifdef __cplusplus
}
#endif

#endif
