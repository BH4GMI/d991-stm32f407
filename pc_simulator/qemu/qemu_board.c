#include "qemu_board.h"
#include "calculator_engine.h"
#include "qemu_trace.h"

#include "qemu_console.h"
#include "qemu_semihost.h"
#include "stm32_board.h"
#include "stm32f4xx_hal.h"

#include <stdio.h>
#include <string.h>

#define QEMU_CORE_HZ 25000000u
#define FLASH_IMAGE "calculator-flash.bin"

typedef struct { uint8_t row, column; bool observe; } key_position_t;

static key_position_t taps[32];
static unsigned tap_read, tap_write;
static uint8_t key_columns[D991_KEYPAD_ROWS];
static uint8_t held_columns[D991_KEYPAD_ROWS];
static uint8_t selected_row;
static uint32_t tap_deadline;
static key_position_t active_key;
static bool tap_active;
static volatile bool observation_pending;
static uint32_t board_mhz;

/* The LCD driver writes its normal page and column commands over the bus.
 * Keeping RAM here also captures partial updates from native extensions. */
static uint8_t lcd_ram[D991_LCD_FRAMEBUFFER_SIZE];
static uint8_t lcd_page, lcd_column, lcd_data;
static bool lcd_selected, lcd_data_mode, lcd_enabled;
static volatile bool lcd_dirty;
static bool lcd_parameter, lcd_all_pixels, lcd_reverse;
static uint32_t last_lcd_change;
static uint32_t last_trace_change;
static uint32_t frame_sequence;

typedef struct {
    int16_t x, baseline;
    uint16_t offset, length;
    bool black;
} trace_row_t;

typedef struct {
    trace_row_t rows[D991_SIM_TEXT_ROWS];
    char text[2048];
    size_t count, used;
    bool truncated;
} text_trace_t;

static text_trace_t trace;
d991_sim_control_state_t d991_qemu_control_state;
bool d991_qemu_control_active;

void d991_qemu_log_last_input(void)
{
    extern uint32_t d991_qemu_last_press;
    extern uint32_t d991_debug_matrix_events;
    char details[80];
    (void)snprintf(details, sizeof(details), "matrix_events=%lu,last_press=%05lx",
        (unsigned long)d991_debug_matrix_events, (unsigned long)d991_qemu_last_press);
    qemu_console_log("INFO", "fault", "last_input", details);
}

void d991_qemu_trace_clear(void)
{
    trace.count = 0u;
    trace.used = 0u;
    trace.truncated = false;
    last_trace_change = HAL_GetTick();
}

/* Partial plot HUD updates keep the other labels visible. Compact both
 * records and text so progress updates do not exhaust the trace arena. */
void d991_qemu_trace_erase(int16_t x,int16_t y,uint16_t width,uint16_t height)
{
    size_t count=0,used=0;
    for(size_t i=0;i<trace.count;++i) {
        trace_row_t row=trace.rows[i];
        if(row.x>=x && row.x<(int32_t)x+width && row.baseline>=y && row.baseline<(int32_t)y+height)
            continue;
        memmove(trace.text+used,trace.text+row.offset,row.length);
        row.offset=(uint16_t)used;trace.rows[count++]=row;used+=row.length;
    }
    if(count!=trace.count)last_trace_change=HAL_GetTick();
    trace.count=count;trace.used=used;
}

void d991_qemu_trace_text(int16_t x, int16_t baseline, const char *text,
                         size_t length, bool black)
{
    if (length == 0u) return;
    if (trace.count == D991_SIM_TEXT_ROWS || length >= D991_SIM_TEXT_BYTES ||
        length > sizeof(trace.text) - trace.used) {
        trace.truncated = true;
    } else {
        memcpy(trace.text + trace.used, text, length);
        trace.rows[trace.count++] = (trace_row_t){x, baseline, (uint16_t)trace.used,
                                                  (uint16_t)length, black};
        trace.used += length;
    }
    last_trace_change = HAL_GetTick();
}

static void enqueue_key(unsigned row, unsigned column, bool observe)
{
    if (row >= D991_KEYPAD_ROWS || column >= D991_KEYPAD_COLUMNS ||
        !d991_keypad_position_valid((uint8_t)row, (uint8_t)column)) return;
    unsigned next = (tap_write + 1u) % (sizeof(taps) / sizeof(taps[0]));
    if (next == tap_read) return;
    taps[tap_write] = (key_position_t){(uint8_t)row, (uint8_t)column, observe};
    tap_write = next;
}

static void hold_direction(unsigned row, unsigned column, bool pressed)
{
    if (row >= D991_KEYPAD_ROWS || column >= D991_KEYPAD_COLUMNS ||
        !d991_keypad_repeatable((uint8_t)row, (uint8_t)column)) return;
    uint8_t mask = (uint8_t)(1u << column);
    if (pressed) held_columns[row] |= mask;
    else held_columns[row] &= (uint8_t)~mask;
}

static void poll_input(void)
{
    static char line[48];
    static size_t length;
    static bool overflow;
    uint8_t byte;
    while (qemu_console_read_byte(&byte)) {
        if (byte == '\n' || byte == '\r') {
            line[length] = '\0';
            if (!overflow) {
                if (strcmp(line, "D991|1|CMD|RESET") == 0) NVIC_SystemReset();
                if (strcmp(line, "D991|1|CMD|OBSERVE") == 0) observation_pending = true;
                if (length == 18u && memcmp(line, "D991|1|CMD|KEY|", 15u) == 0 &&
                    line[16] == '|')
                    enqueue_key((unsigned)(line[15] - '0'), (unsigned)(line[17] - '0'), false);
                if (length == 19u && memcmp(line, "D991|1|CMD|STEP|", 16u) == 0 &&
                    line[17] == '|')
                    enqueue_key((unsigned)(line[16] - '0'), (unsigned)(line[18] - '0'), true);
                if (length == 19u && memcmp(line, "D991|1|CMD|DOWN|", 16u) == 0 &&
                    line[17] == '|')
                    hold_direction((unsigned)(line[16] - '0'), (unsigned)(line[18] - '0'), true);
                if (length == 17u && memcmp(line, "D991|1|CMD|UP|", 14u) == 0 &&
                    line[15] == '|')
                    hold_direction((unsigned)(line[14] - '0'), (unsigned)(line[16] - '0'), false);
            }
            length = 0u;
            overflow = false;
        } else if (length < sizeof(line) - 1u) {
            line[length++] = (char)byte;
        } else {
            overflow = true;
        }
    }
}

static void update_keypad(void)
{
    uint32_t now = HAL_GetTick();
    static uint32_t last = UINT32_MAX;
    if (last == now) return;
    last = now;
    poll_input();
    if ((int32_t)(now - tap_deadline) < 0) return;
    if (tap_active) {
        key_columns[active_key.row] = 0u;
        tap_active = false;
        tap_deadline = now + D991_KEYPAD_RELEASE_SCANS + 5u;
    } else {
        if (active_key.observe) {
            observation_pending = true;
            active_key.observe = false;
        }
        if (tap_read != tap_write) {
            active_key = taps[tap_read];
            tap_read = (tap_read + 1u) % (sizeof(taps) / sizeof(taps[0]));
            key_columns[active_key.row] = (uint8_t)(1u << active_key.column);
            tap_active = true;
            tap_deadline = now + D991_KEYPAD_PRESS_SCANS + 12u;
        }
    }
}

static bool probe_pressed(void *context)
{
    (void)context;
    update_keypad();
    for (unsigned row = 0; row < D991_KEYPAD_ROWS; ++row) {
        if ((key_columns[row] | held_columns[row]) != 0u) return true;
    }
    return false;
}

static void select_row(void *context, uint8_t row)
{
    (void)context;
    selected_row = row;
    if (row == 0u) update_keypad();
}

static uint8_t read_columns(void *context)
{
    (void)context;
    return key_columns[selected_row] | held_columns[selected_row];
}

static void no_action(void *context) { (void)context; }
static void no_pin(void *context, bool value) { (void)context; (void)value; }
static void lcd_delay(void *context, uint32_t ms) { (void)context; HAL_Delay(ms); }
static void lcd_bus_data(void *context, uint8_t value) { (void)context; lcd_data = value; }
static void lcd_rs(void *context, bool data) { (void)context; lcd_data_mode = data; }
static void lcd_cs(void *context, bool high)
{
    (void)context;
    if (high && lcd_selected && lcd_dirty) last_lcd_change = HAL_GetTick();
    lcd_selected = !high;
}

static void lcd_write(void *context, bool high)
{
    (void)context;
    if (!high || !lcd_selected) return;
    uint8_t value = lcd_data;
    if (lcd_data_mode) {
        if (lcd_page < D991_LCD_PAGES && lcd_column < D991_LCD_WIDTH) {
            uint8_t *cell = &lcd_ram[lcd_page * D991_LCD_WIDTH + lcd_column];
            lcd_dirty |= *cell != value;
            *cell = value;
        }
        if (++lcd_column == D991_LCD_WIDTH) lcd_column = 0u;
    } else if (lcd_parameter) {
        lcd_parameter = false;
    } else if ((value & 0xf0u) == 0xb0u) {
        lcd_page = value & 0x0fu;
    } else if ((value & 0xf0u) == 0x10u) {
        lcd_column = (uint8_t)((lcd_column & 0x0fu) | ((value & 0x0fu) << 4u));
    } else if ((value & 0xf0u) == 0u) {
        lcd_column = (uint8_t)((lcd_column & 0xf0u) | value);
    } else if (value == 0x81u || value == 0x83u || value == 0x84u || value == 0xf8u) {
        lcd_parameter = true;
    } else if (value == 0xaeu || value == 0xafu) {
        lcd_enabled = (value & 1u) != 0u;
        lcd_dirty = true;
    } else if (value == 0xa4u || value == 0xa5u) {
        lcd_all_pixels = (value & 1u) != 0u;
        lcd_dirty = true;
    } else if (value == 0xa6u || value == 0xa7u) {
        lcd_reverse = (value & 1u) != 0u;
        lcd_dirty = true;
    }
}

static void send_hex(const uint8_t *bytes, size_t count)
{
    static const uint8_t hex[] = "0123456789abcdef";
    uint8_t encoded[64];
    while (count != 0u) {
        size_t chunk = count > sizeof(encoded) / 2u ? sizeof(encoded) / 2u : count;
        for (size_t i = 0u; i < chunk; ++i) {
            encoded[2u * i] = hex[bytes[i] >> 4u];
            encoded[2u * i + 1u] = hex[bytes[i] & 0xfu];
        }
        qemu_console_write_bytes(encoded, chunk * 2u);
        bytes += chunk;
        count -= chunk;
    }
}

void d991_qemu_publish(const calculator_ui_t *ui, bool powered_off,
                       bool extension_active, bool ready,
                       const d991_qemu_diagnostics_t *diagnostics)
{
    static uint8_t frame[D991_LCD_FRAMEBUFFER_SIZE];
    static text_trace_t observed_trace;
    static d991_sim_control_state_t observed_control;
    char header[256];
    uint32_t now = HAL_GetTick();
    bool observe = powered_off || (observation_pending && ready &&
        (uint32_t)(now - last_lcd_change) >= 25u &&
        (uint32_t)(now - last_trace_change) >= 25u);
    if ((!lcd_dirty && !observe) || lcd_selected) {
        return;
    }
    lcd_dirty = false;
    for (size_t i = 0u; i < sizeof(frame); ++i)
        frame[i] = lcd_all_pixels ? 0xffu : lcd_ram[i] ^ (lcd_reverse ? 0xffu : 0u);
    if (observe) {
        observation_pending = false;
        observed_trace = trace;
        if (d991_qemu_control_active) observed_control = d991_qemu_control_state;
    }
    bool control_active = d991_qemu_control_active && extension_active;
    unsigned long sequence = ++frame_sequence;
    (void)snprintf(header, sizeof(header), "D991|1|FRAME|%lu|", sequence);
    qemu_console_write(header);
    send_hex(frame, sizeof(frame));
    (void)snprintf(header, sizeof(header), "\nD991|1|STATE|%lu|%u|%u|%u|%u\n",
        sequence, (unsigned)lcd_enabled, (unsigned)ui->shift, (unsigned)ui->alpha,
        (unsigned)powered_off);
    qemu_console_write(header);
    if (observe) {
        (void)snprintf(header, sizeof(header), "D991|1|OBS|%lu|%u|%u|%lu\n",
            sequence, (unsigned)extension_active, (unsigned)observed_trace.truncated,
            (unsigned long)ui->menu_index);
        qemu_console_write(header);
        for (size_t i = 0u; !powered_off && i < observed_trace.count; ++i) {
            const trace_row_t *row = &observed_trace.rows[i];
            (void)snprintf(header, sizeof(header), "D991|1|TEXT|%lu|%d|%d|%u|",
                sequence, row->x, row->baseline, (unsigned)row->black);
            qemu_console_write(header);
            send_hex((const uint8_t *)observed_trace.text + row->offset, row->length);
            qemu_console_write("\n");
        }
        if (diagnostics != NULL) {
            (void)snprintf(header, sizeof(header),
                "D991|1|DIAG|%lu|%lu|%lu|%lu|%lu|%lu|%lu|%lu|%lu|%lu|%lu|%lu|%lu|%u|%u|%lu\n",
                sequence,
                (unsigned long)diagnostics->stack_free_words,
                (unsigned long)diagnostics->stack_reserved_words,
                (unsigned long)diagnostics->stack_used_words,
                (unsigned long)diagnostics->input_queue_depth,
                (unsigned long)diagnostics->input_queue_dropped,
                (unsigned long)diagnostics->extension_queue_depth,
                (unsigned long)diagnostics->matrix_event_count,
                (unsigned long)diagnostics->matrix_last_event,
                (unsigned long)diagnostics->pool_internal_used,
                (unsigned long)diagnostics->pool_internal_high_water,
                (unsigned long)diagnostics->pool_external_used,
                (unsigned long)diagnostics->pool_external_high_water,
                diagnostics->native_active ? 1u : 0u,
                diagnostics->stack_overflow ? 1u : 0u,
                (unsigned long)diagnostics->matrix_last_press);
            qemu_console_write(header);
        }
        if (control_active && !powered_off) {
            const d991_sim_control_state_t *control = &observed_control;
            (void)snprintf(header, sizeof(header), "D991|1|CTRL|%lu|%d|%d|%d|%d|%d|%d|%d\n",
                sequence, control->mode, control->class_index, control->type_index,
                control->type_cursor, control->field_cursor, control->doc_top, control->doc_count);
            qemu_console_write(header);
            for (size_t i = 0u; i < control->field_count; ++i) {
                const d991_sim_control_field_t *field = &control->fields[i];
                (void)snprintf(header, sizeof(header), "D991|1|FIELD|%lu|", sequence);
                qemu_console_write(header);
                send_hex((const uint8_t *)field->label, strlen(field->label));
                qemu_console_write("|");
                send_hex((const uint8_t *)field->value, strlen(field->value));
                qemu_console_write("\n");
            }
        }
    }
    (void)snprintf(header, sizeof(header), "D991|1|UI|%lu|%u|%u|%u|%u|",
        sequence, (unsigned)ui->screen, (unsigned)ui->app,
        (unsigned)ui->base, (unsigned)ui->result_valid);
    qemu_console_write(header);
    send_hex((const uint8_t *)ui->expression, strlen(ui->expression));
    qemu_console_write("|");
    send_hex((const uint8_t *)ui->result, strlen(ui->result));
    qemu_console_write("\n");
}

bool d991_qemu_display_pending(void)
{
    return observation_pending || lcd_dirty;
}

void stm32_board_init(void)
{
    SCB->VTOR = 0u;
    __DSB();
    __ISB();
    SystemCoreClock = QEMU_CORE_HZ;
    (void)HAL_InitTick(15u);
    qemu_console_init();
    qemu_console_log("INFO", "boot", "start", "D991_F407_QEMU");
    (void)stm32_board_set_sysclk(STM32_BOARD_BOOT_MHZ);
}

__attribute__((noinline, noclone))
bool stm32_board_set_sysclk(uint32_t mhz)
{
    if (mhz == board_mhz) return true;
    /* The optional pacing plugin observes just this store. Its address is
     * obtained from the matching ELF, so the plugin needs no RAM mailbox. */
    __asm__ volatile (".global d991_qemu_clock_store\n"
                      "d991_qemu_clock_store:\n\tstr %1, [%2]"
                      : "=m"(board_mhz) : "r"(mhz), "r"(&board_mhz));
    return true;
}
uint32_t stm32_board_sysclk_mhz(void) { return board_mhz; }
uint32_t stm32_board_millis(void) { return HAL_GetTick(); }
void stm32_board_delay_ms(uint32_t ms) { HAL_Delay(ms); }
void stm32_board_idle(void) { __WFI(); }
void stm32_board_system_reset(void) { NVIC_SystemReset(); }

_Noreturn void stm32_board_enter_standby(void)
{
    /* The Input task continues polling the virtual keypad during standby. */
    for (;;) __WFI();
}

void stm32_board_keypad_bus(d991_keypad_bus_t *bus)
{
    *bus = (d991_keypad_bus_t){NULL, select_row, no_action, read_columns,
                             no_action, probe_pressed};
}

void stm32_board_lcd_bus(d991_lcd_bus_t *bus)
{
    *bus = (d991_lcd_bus_t){
        NULL, lcd_bus_data, NULL, no_pin, lcd_cs, no_pin, lcd_write, lcd_rs,
        no_pin, lcd_delay, no_action
    };
}

void stm32_board_psram_bus(d991_psram_bus_t *bus) { *bus = (d991_psram_bus_t){0}; }
void stm32_board_psram_release(void) {}

static bool flash_range(uint32_t address, size_t length)
{
    return address >= D991_FLASH_STORAGE_SLOT0_BASE &&
           address <= D991_FLASH_STORAGE_END &&
           length <= D991_FLASH_STORAGE_END - address;
}

bool internal_flash_read(void *context, uint32_t address, uint8_t *data, size_t length)
{
    (void)context;
    qemu_file_t file;
    if (!flash_range(address, length) || !qemu_file_open(&file, FLASH_IMAGE, false)) return false;
    bool ok = qemu_file_read(&file, address - D991_FLASH_STORAGE_SLOT0_BASE, data, length);
    qemu_file_close(&file);
    return ok;
}

bool internal_flash_program(void *context, uint32_t address, const uint8_t *data, size_t length)
{
    (void)context;
    qemu_file_t file;
    if (!flash_range(address, length) || (address & 3u) != 0u ||
        (length & 3u) != 0u || !qemu_file_open(&file, FLASH_IMAGE, true)) return false;
    bool ok = qemu_file_write(&file, address - D991_FLASH_STORAGE_SLOT0_BASE, data, length);
    qemu_file_close(&file);
    return ok;
}

bool internal_flash_erase_slot(void *context, uint8_t slot)
{
    (void)context;
    qemu_file_t file;
    uint8_t erased[128];
    if (slot >= D991_FLASH_STORAGE_SECTOR_COUNT || !qemu_file_open(&file, FLASH_IMAGE, true))
        return false;
    memset(erased, 0xff, sizeof(erased));
    uint32_t offset = slot * D991_FLASH_STORAGE_SECTOR_SIZE;
    bool ok = true;
    for (size_t i = 0u; i < D991_FLASH_STORAGE_SECTOR_SIZE && ok; i += sizeof(erased))
        ok = qemu_file_write(&file, offset + i, erased, sizeof(erased));
    qemu_file_close(&file);
    return ok;
}
