#include "d991_lcd.h"

#include <string.h>

#define D991_CMD_COLUMN_LOW(x)  ((uint8_t)((x) & 0x0fu))
#define D991_CMD_COLUMN_HIGH(x) ((uint8_t)(0x10u | (((x) >> 4u) & 0x0fu)))
#define D991_CMD_PAGE(x)        ((uint8_t)(0xb0u | ((x) & 0x0fu)))

const uint8_t d991_lcd_icon_columns[D991_LCD_ICON_COUNT] = {
    7u, 15u, 23u, 31u, 47u,
    55u, 63u, 71u, 79u, 87u,
    95u, 103u, 111u, 127u, 135u,
    143u, 151u, 159u, 175u, 183u
};

static const uint8_t init_sequence_1[] = {
    0x88u, 0x88u, 0x88u, 0x88u, 0x93u, 0xe3u,
    0xf8u, 0x00u, 0x2eu, 0x81u, 0x2au
};

static const uint8_t init_sequence_2[] = {
    0x81u, 0x25u, 0x84u, 0x3fu, 0x83u, 0x10u,
    0x00u, 0x32u, 0xa0u, 0xc8u, 0xa4u, 0xafu
};

static bool bus_valid(const d991_lcd_bus_t *bus)
{
    return bus != NULL && bus->write_data_bus != NULL &&
           bus->set_data_bus_output != NULL && bus->set_cs != NULL &&
           bus->set_rd != NULL && bus->set_wr != NULL &&
           bus->set_rs != NULL && bus->set_reset != NULL &&
           bus->delay_ms != NULL && bus->bus_delay != NULL;
}

static void delay_bus(d991_lcd_t *lcd)
{
    lcd->bus.bus_delay(lcd->bus.context);
}

static void select_bus(d991_lcd_t *lcd)
{
    if (!lcd->selected) {
        lcd->bus.set_cs(lcd->bus.context, false);
        delay_bus(lcd);
        lcd->selected = true;
    }
}

static void release_bus(d991_lcd_t *lcd)
{
    if (lcd->selected) {
        delay_bus(lcd);
        lcd->bus.set_cs(lcd->bus.context, true);
        lcd->selected = false;
    }
}

static void write_byte_selected(d991_lcd_t *lcd, bool data_mode, uint8_t value)
{
    /* Two-phase write against the 8080 minimums (setup 40 ns, WR low 60 ns,
     * hold 15 ns, cycle 300 ns): the data GPIO write and the WR-low call
     * themselves cover the setup time, the single 300 ns bus delay covers
     * the WR low pulse and the bus cycle, and the next bus operation covers
     * the hold time. The former three-delay sequence wasted ~600 ns/byte. */
    lcd->bus.set_rs(lcd->bus.context, data_mode);
    lcd->bus.write_data_bus(lcd->bus.context, value);
    lcd->bus.set_wr(lcd->bus.context, false);
    delay_bus(lcd);
    lcd->bus.set_wr(lcd->bus.context, true);
}

static d991_lcd_result_t write_selected(d991_lcd_t *lcd, bool data_mode,
                                        const uint8_t *bytes, size_t count)
{
    size_t i;

    if (lcd == NULL || (count != 0u && bytes == NULL)) {
        return D991_LCD_ERROR_ARGUMENT;
    }

    lcd->bus.set_data_bus_output(lcd->bus.context, true);
    lcd->bus.set_rd(lcd->bus.context, true);
    select_bus(lcd);
    for (i = 0u; i < count; ++i) {
        write_byte_selected(lcd, data_mode, bytes[i]);
    }
    return D991_LCD_OK;
}

static d991_lcd_result_t set_address_selected(d991_lcd_t *lcd, uint8_t page,
                                               uint16_t column)
{
    uint8_t commands[3];

    if (page >= D991_LCD_PAGES || column >= D991_LCD_WIDTH) {
        return D991_LCD_ERROR_ARGUMENT;
    }
    commands[0] = D991_CMD_PAGE(page);
    commands[1] = D991_CMD_COLUMN_HIGH(column);
    commands[2] = D991_CMD_COLUMN_LOW(column);
    return write_selected(lcd, false, commands, sizeof(commands));
}

d991_lcd_result_t d991_lcd_create(d991_lcd_t *lcd, const d991_lcd_bus_t *bus)
{
    if (lcd == NULL || !bus_valid(bus)) {
        return D991_LCD_ERROR_ARGUMENT;
    }

    memset(lcd, 0, sizeof(*lcd));
    lcd->bus = *bus;
    lcd->bus.set_data_bus_output(lcd->bus.context, true);
    lcd->bus.write_data_bus(lcd->bus.context, 0xffu);
    lcd->bus.set_rd(lcd->bus.context, true);
    lcd->bus.set_wr(lcd->bus.context, true);
    lcd->bus.set_rs(lcd->bus.context, false);
    lcd->bus.set_reset(lcd->bus.context, true);
    lcd->bus.set_cs(lcd->bus.context, true);
    return D991_LCD_OK;
}

d991_lcd_result_t d991_lcd_hardware_reset(d991_lcd_t *lcd)
{
    if (lcd == NULL) {
        return D991_LCD_ERROR_ARGUMENT;
    }

    release_bus(lcd);
    lcd->bus.set_data_bus_output(lcd->bus.context, true);
    lcd->bus.write_data_bus(lcd->bus.context, 0x00u);
    lcd->bus.set_rd(lcd->bus.context, false);
    lcd->bus.set_wr(lcd->bus.context, false);
    lcd->bus.set_rs(lcd->bus.context, false);
    lcd->bus.set_reset(lcd->bus.context, false);
    lcd->bus.set_cs(lcd->bus.context, false);
    /* Hold every line low (RESETB included) while the board 3.3V rail and the
     * level shifter ramp; the datasheet only says "wait for power to
     * stabilize" with no number, so keep the reference value. */
    lcd->bus.delay_ms(lcd->bus.context, 20u);

    lcd->bus.write_data_bus(lcd->bus.context, 0xffu);
    lcd->bus.set_rd(lcd->bus.context, true);
    lcd->bus.set_wr(lcd->bus.context, true);
    lcd->bus.set_rs(lcd->bus.context, true);
    lcd->bus.set_reset(lcd->bus.context, true);
    lcd->bus.set_cs(lcd->bus.context, true);
    lcd->selected = false;
    lcd->bus.delay_ms(lcd->bus.context, 1u);

    /* IST3020 datasheet figure 29: reset low pulse min 1.0 us (tRW); the
     * reference article's 63 ms carried five orders of magnitude more
     * margin than required. */
    lcd->bus.set_reset(lcd->bus.context, false);
    lcd->bus.delay_ms(lcd->bus.context, 2u);
    /* Internal reset completes within tR max 1.0 us; 2 ms keeps ~2000x
     * margin before the first command. */
    lcd->bus.set_reset(lcd->bus.context, true);
    lcd->bus.delay_ms(lcd->bus.context, 2u);
    return D991_LCD_OK;
}

d991_lcd_result_t d991_lcd_init(d991_lcd_t *lcd)
{
    static const uint8_t start_address[] = {0xb0u, 0x10u, 0x00u};
    size_t i;
    d991_lcd_result_t result;

    if (lcd == NULL) {
        return D991_LCD_ERROR_ARGUMENT;
    }
    result = d991_lcd_hardware_reset(lcd);
    if (result != D991_LCD_OK) {
        return result;
    }

    result = write_selected(lcd, false, init_sequence_1, sizeof(init_sequence_1));
    if (result != D991_LCD_OK) {
        release_bus(lcd);
        return result;
    }
    /* Empirical charge-pump / level-shifter settle time between the two
     * command groups; the IST3020 datasheet gives no number. Too short only
     * degrades the picture (no hardware damage), but keep a margin. */
    lcd->bus.delay_ms(lcd->bus.context, 100u);

    result = write_selected(lcd, false, init_sequence_2, sizeof(init_sequence_2));
    if (result != D991_LCD_OK) {
        release_bus(lcd);
        return result;
    }
    lcd->bus.delay_ms(lcd->bus.context, 1u);

    result = write_selected(lcd, false, start_address, sizeof(start_address));
    if (result == D991_LCD_OK) {
        for (i = 0u; i < D991_LCD_FRAMEBUFFER_SIZE; ++i) {
            write_byte_selected(lcd, true, 0x00u);
        }
    }
    release_bus(lcd);
    lcd->bus.delay_ms(lcd->bus.context, 1u);
    if (result != D991_LCD_OK) {
        return result;
    }

    memset(lcd->framebuffer, 0, sizeof(lcd->framebuffer));
    lcd->initialized = true;
    return D991_LCD_OK;
}

d991_lcd_result_t d991_lcd_write_commands(d991_lcd_t *lcd,
                                           const uint8_t *commands, size_t count)
{
    d991_lcd_result_t result = write_selected(lcd, false, commands, count);
    if (lcd != NULL) {
        release_bus(lcd);
    }
    return result;
}

d991_lcd_result_t d991_lcd_write_data(d991_lcd_t *lcd,
                                       const uint8_t *data, size_t count)
{
    d991_lcd_result_t result = write_selected(lcd, true, data, count);
    if (lcd != NULL) {
        release_bus(lcd);
    }
    return result;
}

d991_lcd_result_t d991_lcd_read_status(d991_lcd_t *lcd, uint8_t *status)
{
    if (lcd == NULL || status == NULL || lcd->bus.read_data_bus == NULL) {
        return D991_LCD_ERROR_ARGUMENT;
    }

    lcd->bus.set_rs(lcd->bus.context, false);
    lcd->bus.set_wr(lcd->bus.context, true);
    lcd->bus.set_data_bus_output(lcd->bus.context, false);
    select_bus(lcd);
    lcd->bus.set_rd(lcd->bus.context, false);
    delay_bus(lcd);
    *status = lcd->bus.read_data_bus(lcd->bus.context);
    lcd->bus.set_rd(lcd->bus.context, true);
    delay_bus(lcd);
    release_bus(lcd);
    lcd->bus.set_data_bus_output(lcd->bus.context, true);
    return D991_LCD_OK;
}

void d991_lcd_clear_buffer(d991_lcd_t *lcd, bool black)
{
    if (lcd != NULL) {
        memset(lcd->framebuffer, black ? 0xff : 0x00, sizeof(lcd->framebuffer));
    }
}

bool d991_lcd_set_raw_pixel(d991_lcd_t *lcd, uint16_t x, uint8_t y, bool black)
{
    size_t index;
    uint8_t mask;

    if (lcd == NULL || x >= D991_LCD_WIDTH || y >= D991_LCD_RAM_HEIGHT) {
        return false;
    }
    index = ((size_t)(y >> 3u) * D991_LCD_WIDTH) + x;
    mask = (uint8_t)(1u << (y & 7u));
    if (black) {
        lcd->framebuffer[index] |= mask;
    } else {
        lcd->framebuffer[index] &= (uint8_t)~mask;
    }
    return true;
}

bool d991_lcd_get_raw_pixel(const d991_lcd_t *lcd, uint16_t x, uint8_t y)
{
    size_t index;
    uint8_t mask;

    if (lcd == NULL || x >= D991_LCD_WIDTH || y >= D991_LCD_RAM_HEIGHT) {
        return false;
    }
    index = ((size_t)(y >> 3u) * D991_LCD_WIDTH) + x;
    mask = (uint8_t)(1u << (y & 7u));
    return (lcd->framebuffer[index] & mask) != 0u;
}

bool d991_lcd_set_graphics_pixel(d991_lcd_t *lcd, uint16_t x, uint8_t y, bool black)
{
    if (y >= D991_LCD_GRAPHICS_HEIGHT) {
        return false;
    }
    return d991_lcd_set_raw_pixel(lcd, x, (uint8_t)(y + 1u), black);
}

bool d991_lcd_set_icon(d991_lcd_t *lcd, d991_lcd_icon_t icon, bool on)
{
    if ((unsigned)icon >= D991_LCD_ICON_COUNT) {
        return false;
    }
    return d991_lcd_set_raw_pixel(lcd, d991_lcd_icon_columns[icon], 0u, on);
}

bool d991_lcd_get_icon(const d991_lcd_t *lcd, d991_lcd_icon_t icon)
{
    if ((unsigned)icon >= D991_LCD_ICON_COUNT) {
        return false;
    }
    return d991_lcd_get_raw_pixel(lcd, d991_lcd_icon_columns[icon], 0u);
}

void d991_lcd_draw_line(d991_lcd_t *lcd, int16_t x0, int16_t y0,
                        int16_t x1, int16_t y1, bool black)
{
    int32_t dx = x1 > x0 ? (int32_t)x1 - x0 : (int32_t)x0 - x1;
    int32_t sx = x0 < x1 ? 1 : -1;
    int32_t dy_abs = y1 > y0 ? (int32_t)y1 - y0 : (int32_t)y0 - y1;
    int32_t dy = -dy_abs;
    int32_t sy = y0 < y1 ? 1 : -1;
    int32_t error = dx + dy;
    int32_t doubled_error;

    for (;;) {
        if (x0 >= 0 && y0 >= 0) {
            (void)d991_lcd_set_graphics_pixel(lcd, (uint16_t)x0, (uint8_t)y0, black);
        }
        if (x0 == x1 && y0 == y1) {
            break;
        }
        doubled_error = 2 * error;
        if (doubled_error >= dy) {
            error += dy;
            x0 = (int16_t)(x0 + sx);
        }
        if (doubled_error <= dx) {
            error += dx;
            y0 = (int16_t)(y0 + sy);
        }
    }
}

void d991_lcd_fill_rect(d991_lcd_t *lcd, int16_t x, int16_t y,
                        uint16_t width, uint16_t height, bool black)
{
    uint16_t row;
    uint16_t column;

    for (row = 0u; row < height; ++row) {
        int32_t target_y = (int32_t)y + row;
        if (target_y < 0 || target_y >= (int32_t)D991_LCD_GRAPHICS_HEIGHT) {
            continue;
        }
        for (column = 0u; column < width; ++column) {
            int32_t target_x = (int32_t)x + column;
            if (target_x >= 0 && target_x < (int32_t)D991_LCD_WIDTH) {
                (void)d991_lcd_set_graphics_pixel(lcd, (uint16_t)target_x,
                                                   (uint8_t)target_y, black);
            }
        }
    }
}

void d991_lcd_blit_1bpp(d991_lcd_t *lcd, int16_t x, int16_t y,
                        uint16_t width, uint16_t height,
                        const uint8_t *bitmap, size_t stride_bytes,
                        bool transparent, bool foreground_black)
{
    uint16_t row;
    uint16_t column;

    if (lcd == NULL || bitmap == NULL || stride_bytes < (size_t)((width + 7u) / 8u)) {
        return;
    }
    for (row = 0u; row < height; ++row) {
        for (column = 0u; column < width; ++column) {
            bool set = (bitmap[(size_t)row * stride_bytes + (column >> 3u)] &
                        (uint8_t)(0x80u >> (column & 7u))) != 0u;
            int32_t target_x = (int32_t)x + column;
            int32_t target_y = (int32_t)y + row;
            if (target_x < 0 || target_x >= (int32_t)D991_LCD_WIDTH ||
                target_y < 0 || target_y >= (int32_t)D991_LCD_GRAPHICS_HEIGHT ||
                (!set && transparent)) {
                continue;
            }
            (void)d991_lcd_set_graphics_pixel(lcd, (uint16_t)target_x,
                                               (uint8_t)target_y,
                                               set ? foreground_black : !foreground_black);
        }
    }
}

d991_lcd_result_t d991_lcd_refresh_compatible(d991_lcd_t *lcd)
{
    uint8_t page;
    uint16_t column;
    d991_lcd_result_t result;

    if (lcd == NULL) {
        return D991_LCD_ERROR_ARGUMENT;
    }
    lcd->bus.set_data_bus_output(lcd->bus.context, true);
    lcd->bus.set_rd(lcd->bus.context, true);
    select_bus(lcd);
    write_byte_selected(lcd, false, 0xe3u);

    for (page = 0u; page < D991_LCD_PAGES; ++page) {
        for (column = 0u; column < D991_LCD_WIDTH; ++column) {
            result = set_address_selected(lcd, page, column);
            if (result != D991_LCD_OK) {
                release_bus(lcd);
                return result;
            }
            write_byte_selected(lcd, true,
                lcd->framebuffer[(size_t)page * D991_LCD_WIDTH + column]);
        }
    }
    write_byte_selected(lcd, false, 0xe3u);
    release_bus(lcd);
    return D991_LCD_OK;
}

d991_lcd_result_t d991_lcd_refresh_contiguous(d991_lcd_t *lcd)
{
    uint8_t page;
    uint16_t column;
    d991_lcd_result_t result;

    if (lcd == NULL) {
        return D991_LCD_ERROR_ARGUMENT;
    }
    select_bus(lcd);
    for (page = 0u; page < D991_LCD_PAGES; ++page) {
        result = set_address_selected(lcd, page, 0u);
        if (result != D991_LCD_OK) {
            release_bus(lcd);
            return result;
        }
        for (column = 0u; column < D991_LCD_WIDTH; ++column) {
            write_byte_selected(lcd, true,
                lcd->framebuffer[(size_t)page * D991_LCD_WIDTH + column]);
        }
    }
    release_bus(lcd);
    return D991_LCD_OK;
}

d991_lcd_result_t d991_lcd_refresh(d991_lcd_t *lcd, d991_lcd_refresh_mode_t mode)
{
    d991_lcd_result_t result;
    if (lcd == NULL) return D991_LCD_ERROR_ARGUMENT;
    if (mode == D991_LCD_REFRESH_COMPATIBLE) {
        result = d991_lcd_refresh_compatible(lcd);
    } else if (mode == D991_LCD_REFRESH_CONTIGUOUS) {
        result = d991_lcd_refresh_contiguous(lcd);
    } else {
        return D991_LCD_ERROR_ARGUMENT;
    }
    if (result == D991_LCD_OK) {
        memcpy(lcd->sent_framebuffer, lcd->framebuffer,
               sizeof(lcd->framebuffer));
        lcd->sent_framebuffer_valid = true;
    }
    return result;
}

d991_lcd_result_t d991_lcd_refresh_changed(d991_lcd_t *lcd,
                                           d991_lcd_refresh_mode_t mode)
{
    uint16_t min_column = D991_LCD_WIDTH, max_column = 0u, column;
    uint8_t min_page = D991_LCD_PAGES, max_page = 0u, page;
    d991_lcd_result_t result;
    if (lcd == NULL) return D991_LCD_ERROR_ARGUMENT;
    if (!lcd->sent_framebuffer_valid) {
        result = d991_lcd_refresh(lcd, mode);
        if (result == D991_LCD_OK) {
            memcpy(lcd->sent_framebuffer, lcd->framebuffer,
                   sizeof(lcd->framebuffer));
            lcd->sent_framebuffer_valid = true;
        }
        return result;
    }
    for (page = 0u; page < D991_LCD_PAGES; ++page) {
        for (column = 0u; column < D991_LCD_WIDTH; ++column) {
            size_t index = (size_t)page * D991_LCD_WIDTH + column;
            if (lcd->framebuffer[index] != lcd->sent_framebuffer[index]) {
                if (column < min_column) min_column = column;
                if (column > max_column) max_column = column;
                if (page < min_page) min_page = page;
                if (page > max_page) max_page = page;
            }
        }
    }
    if (min_page == D991_LCD_PAGES) return D991_LCD_OK;
    result = d991_lcd_refresh_region(lcd, min_column, (uint8_t)(min_page * 8u),
                                     (uint16_t)(max_column - min_column + 1u),
                                     (uint8_t)((max_page - min_page + 1u) * 8u),
                                     mode);
    if (result == D991_LCD_OK) {
        for (page = min_page; page <= max_page; ++page) {
            for (column = min_column; column <= max_column; ++column) {
                size_t index = (size_t)page * D991_LCD_WIDTH + column;
                lcd->sent_framebuffer[index] = lcd->framebuffer[index];
            }
        }
    }
    return result;
}

d991_lcd_result_t d991_lcd_refresh_region(d991_lcd_t *lcd, uint16_t x,
                                           uint8_t y, uint16_t width,
                                           uint8_t height,
                                           d991_lcd_refresh_mode_t mode)
{
    uint8_t first_page;
    uint8_t last_page;
    uint8_t page;
    uint16_t column;
    uint16_t end_column;
    d991_lcd_result_t result;

    if (lcd == NULL || width == 0u || height == 0u ||
        x >= D991_LCD_WIDTH || y >= D991_LCD_RAM_HEIGHT ||
        (uint32_t)x + width > D991_LCD_WIDTH ||
        (uint16_t)y + height > D991_LCD_RAM_HEIGHT ||
        (mode != D991_LCD_REFRESH_COMPATIBLE && mode != D991_LCD_REFRESH_CONTIGUOUS)) {
        return D991_LCD_ERROR_ARGUMENT;
    }

    first_page = (uint8_t)(y >> 3u);
    last_page = (uint8_t)(((uint16_t)y + height - 1u) >> 3u);
    end_column = (uint16_t)(x + width);
    select_bus(lcd);
    if (mode == D991_LCD_REFRESH_COMPATIBLE) {
        write_byte_selected(lcd, false, 0xe3u);
    }

    for (page = first_page; page <= last_page; ++page) {
        if (mode == D991_LCD_REFRESH_CONTIGUOUS) {
            result = set_address_selected(lcd, page, x);
            if (result != D991_LCD_OK) {
                release_bus(lcd);
                return result;
            }
        }
        for (column = x; column < end_column; ++column) {
            if (mode == D991_LCD_REFRESH_COMPATIBLE) {
                result = set_address_selected(lcd, page, column);
                if (result != D991_LCD_OK) {
                    release_bus(lcd);
                    return result;
                }
            }
            write_byte_selected(lcd, true,
                lcd->framebuffer[(size_t)page * D991_LCD_WIDTH + column]);
        }
    }
    if (mode == D991_LCD_REFRESH_COMPATIBLE) {
        write_byte_selected(lcd, false, 0xe3u);
    }
    release_bus(lcd);
    return D991_LCD_OK;
}

d991_lcd_result_t d991_lcd_set_contrast(d991_lcd_t *lcd, uint8_t level)
{
    uint8_t commands[2] = {0x81u, (uint8_t)(level & 0x3fu)};
    return d991_lcd_write_commands(lcd, commands, sizeof(commands));
}

static uint32_t popcount_byte(uint8_t value)
{
    /* SWAR popcount: works on a single byte without a lookup table. */
    value = (uint8_t)(value - ((value >> 1u) & 0x55u));
    value = (uint8_t)((value & 0x33u) + ((value >> 2u) & 0x33u));
    return (uint32_t)((value + (value >> 4u)) & 0x0fu);
}

uint32_t d991_lcd_count_on_pixels(const d991_lcd_t *lcd)
{
    uint32_t count = 0u;
    size_t i;
    if (lcd == NULL) {
        return 0u;
    }
    /* 1 bit per pixel: 1 = on (black), 0 = off (white). */
    for (i = 0u; i < D991_LCD_FRAMEBUFFER_SIZE; ++i) {
        count += popcount_byte(lcd->framebuffer[i]);
    }
    return count;
}

d991_lcd_result_t d991_lcd_set_display_enabled(d991_lcd_t *lcd, bool enabled)
{
    uint8_t command = enabled ? 0xafu : 0xaeu;
    return d991_lcd_write_commands(lcd, &command, 1u);
}

d991_lcd_result_t d991_lcd_enter_sleep(d991_lcd_t *lcd)
{
    /* IST3020 Power Save with SAV=1: oscillator and LCD supply are stopped. */
    static const uint8_t commands[] = {0xaeu, 0xa9u};
    d991_lcd_result_t result = d991_lcd_write_commands(lcd, commands, sizeof(commands));
    if (result == D991_LCD_OK) {
        /* The controller requires 100 ms without bus access after Power Save. */
        lcd->bus.delay_ms(lcd->bus.context, 100u);
    }
    return result;
}

d991_lcd_result_t d991_lcd_set_all_pixels(d991_lcd_t *lcd, bool enabled)
{
    uint8_t command = enabled ? 0xa5u : 0xa4u;
    return d991_lcd_write_commands(lcd, &command, 1u);
}

d991_lcd_result_t d991_lcd_set_reverse(d991_lcd_t *lcd, bool reverse)
{
    uint8_t command = reverse ? 0xa7u : 0xa6u;
    return d991_lcd_write_commands(lcd, &command, 1u);
}
