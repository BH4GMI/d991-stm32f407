#include "stm32_board.h"
#include "main.h"

#include "calculator_controller.h"
#include "calculator_storage.h"
#include "calculator_storage_24cxx.h"
#include "calculator_ui.h"
#include "calculator_ui_render.h"
#include "calculator_ui_document_view.h"
#include "calculator_ui_math_layout.h"
#include "calculator_ui_latex.h"
#include "calculator_ui_zh_font.h"
#include "d991_keypad.h"
#include "d991_lcd.h"
#include "d991_native_task.h"
#include "d991_rtos.h"
#include "d991_input_queue.h"
#include "d991_native_lcd_adapter.h"
#include "d991_extension_vm.h"
#include "d991_program_loader.h"
#include "d991_program_runtime.h"
#include "d991_program_vm.h"
#include "d991_vm_services.h"
#include "d991_sd_spi.h"
#include "d991_tf_font.h"
#include "d991_frequency_config.h"
#include "d991_psram.h"
#include "d991_memory_pool.h"
#include "d991_system_keys.h"
#include "d991_basic_ime.h"
#include "doom_nano/doom_nano.h"
#include "calculator_extension_menu_icons_generated.h"
#include "d991_swd_bridge.h"
#include "FreeRTOS.h"
#include "task.h"
#include "semphr.h"

#include <stdbool.h>
#include <limits.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

extern char D991_NATIVE_EXEC_START[];
extern char D991_NATIVE_EXEC_END[];
extern char D991_NATIVE_EXEC_CAPACITY[];

#define D991_INTERNAL_POOL_SIZE (32u * 1024u)
#define D991_EXTENSION_RAM_SIZE (48u * 1024u)
#define D991_EXTENSION_STACK_WORDS 256u
#define D991_EXTENSION_CALL_DEPTH 64u
/* The installed panel requires an address triplet before each data byte;
 * contiguous mode was hardware-tested and produced a blank framebuffer. */
#define D991_LCD_REFRESH_MODE D991_LCD_REFRESH_COMPATIBLE
/* CONTROL yields explicitly at input-loop boundaries. A larger slice removes
 * scheduler overhead while the foreground loop still scans the matrix between
 * slices; long native calls remain visible in the timing diagnostics below. */
#define D991_VM_SLICE_INSTRUCTIONS 512u
#define D991_VM_INPUT_QUEUE_CAPACITY 64u
#define STORAGE_SAVE_DELAY_MS 2000u
#define D991_VIDEO_PROGRAM_ID 0x56494430u
#define D991_VIDEO_WIDTH 192u
#define D991_VIDEO_HEIGHT 63u
#define D991_VIDEO_HEADER_SIZE 32u
#define D991_VIDEO_FRAME_BYTES 1512u
#define D991_VIDEO_MAX_ENCODED_BYTES 4096u
#define D991_VIDEO_FRAME_READ_RETRIES 3u
/* Optional peripheral bring-up checks. Defaults keep current behavior;
 * defining one to 0 keeps its code compiled but skips the check at boot so a
 * missing or slow peripheral can never delay or break the calculator core.
 * Skipped checks degrade gracefully: no PSRAM backing (internal pool only),
 * no TF mount (no extensions, TF font or frequency file) and no EEPROM
 * storage. The extension service itself is core VM plumbing and always runs. */
#ifndef D991_CHECK_PSRAM
#define D991_CHECK_PSRAM 1
#endif
#ifndef D991_CHECK_SD
#define D991_CHECK_SD 1
#endif
#ifndef D991_CHECK_EEPROM
#define D991_CHECK_EEPROM 1
#endif

static d991_lcd_t lcd;
static d991_native_lcd_adapter_t native_lcd_adapter;
static d991_native_api_t native_api;
static d991_native_canvas_t native_canvas;
static uint32_t native_millis(void *context) { (void)context; return HAL_GetTick(); }
static d991_keypad_t keypad;
static d991_keypad_repeat_t direction_repeat;
static d991_input_queue_t input_queue;
static bool direction_repeat_dispatching;
static calculator_ui_t ui;
static calculator_controller_t controller;
static d991_tf_font_t tf_font;
static const calculator_ui_font_provider_t *font_provider;
static calculator_ui_document_view_t extension_document_view;
static calculator_ui_latex_t extension_latex;
static calculator_24cxx_t eeprom;
static calc_storage_backend_t storage_backend;
static calculator_storage_t storage;
static d991_program_loader_result_t program_loader;
static d991_native_loader_result_t native_loader;
static d991_extension_backend_t extension_backend;
static d991_extension_service_t extension_service;
static d991_vm_services_t vm_services;
static d991_program_runtime_t program_runtime;
static d991_program_package_t active_package;
d991_sd_spi_t d991_tf_card;
static d991_psram_t psram;
static d991_memory_pool_t memory_pool;
static union {
    max_align_t alignment;
    uint8_t bytes[D991_INTERNAL_POOL_SIZE];
} internal_pool_storage;
static d991_program_vm_t extension_vm_storage;
static int32_t extension_stack_storage[D991_EXTENSION_STACK_WORDS];
static uint32_t extension_calls_storage[D991_EXTENSION_CALL_DEPTH];
static uint8_t extension_ram_storage[D991_EXTENSION_RAM_SIZE]
    __attribute__((section(".ccm_noinit"), aligned(32)));
static uint8_t storage_probe_byte;
static d991_memory_handle_t storage_memory_handle = D991_MEMORY_HANDLE_INVALID;
static bool eeprom_present;
static bool redraw;
static bool cursor_wake_pending;
static bool power_off;
static bool storage_save_pending;
static uint32_t storage_save_time;
static uint32_t pending_program;
static bool pending_program_valid;
static bool extension_active;
static bool native_extension_active;
static bool video_active;
static uint32_t video_frame;
static uint32_t video_frame_count;
static uint32_t video_resource_frame_base;
static uint32_t video_next_ms;
static uint32_t video_resource_offset;
static uint32_t video_source_fps;
static uint8_t video_speed_index;
static bool video_paused;
static uint32_t video_osd_until;
static bool video_osd_progress;
static int32_t video_seek_pending;
static bool extension_shift_down;
static bool extension_cancel_requested;
static bool extension_input_overflow;
static bool extension_service_faulted;
static bool runtime_ready;
static bool extension_service_ready;
static uint32_t cursor_time;
static d991_system_key_state_t extension_system_keys;
static bool extension_uart_active;
static bool extension_handoff_pending;
static uint32_t extension_handoff_program_id;
typedef struct {
    uint32_t code;
    uint32_t timestamp_ms;
} extension_input_event_t;
static extension_input_event_t extension_input[D991_VM_INPUT_QUEUE_CAPACITY];
static uint8_t extension_input_head;
static uint8_t extension_input_tail;
uint32_t d991_debug_extension_key_events;
uint32_t d991_debug_extension_key_last;
uint32_t d991_debug_extension_queue_head;
uint32_t d991_debug_extension_queue_tail;
uint32_t d991_debug_matrix_events;
uint32_t d991_debug_matrix_pressed_events;
uint32_t d991_debug_matrix_last;
uint32_t d991_debug_matrix_last_ms;
uint32_t d991_debug_input_queue_depth_max;
uint32_t d991_debug_input_queue_dropped;
uint32_t d991_debug_input_event_latency_max_ms;
uint32_t d991_debug_extension_poll_events;
uint32_t d991_debug_extension_poll_last;
uint32_t d991_debug_extension_slice_ms;
uint32_t d991_debug_extension_slice_max_ms;
uint32_t d991_debug_extension_slice_count;
uint32_t d991_debug_extension_present_count;
uint32_t d991_debug_extension_present_ms;
uint32_t d991_debug_extension_present_max_ms;
uint32_t d991_debug_lcd_refresh_count;
uint32_t d991_debug_lcd_refresh_last_cycles;
uint32_t d991_debug_lcd_refresh_max_cycles;
uint32_t d991_debug_lcd_refresh_last_us;
uint32_t d991_debug_lcd_refresh_max_us;
uint32_t d991_debug_lcd_full_count;
uint32_t d991_debug_lcd_full_last_cycles;
uint32_t d991_debug_lcd_full_max_cycles;
uint32_t d991_debug_lcd_full_last_us;
uint32_t d991_debug_lcd_full_max_us;
uint32_t d991_debug_lcd_partial_count;
uint32_t d991_debug_video_frame;
uint32_t d991_debug_video_attempt;
uint32_t d991_debug_video_stage;
uint32_t d991_debug_video_read_calls;
uint32_t d991_debug_video_last_offset;
uint32_t d991_debug_video_last_length;
uint32_t d991_debug_video_last_read_ok;
uint32_t d991_debug_video_frame_offset;
uint32_t d991_debug_video_encoded_length;
uint32_t d991_debug_video_rle_position;
uint32_t d991_debug_video_rle_output;
uint8_t d991_debug_video_encoded_bytes[16];
/* Keep the large decode buffers out of the RTOS legacy task stack. */
static uint8_t video_packed[D991_VIDEO_FRAME_BYTES];
static uint8_t video_encoded[D991_VIDEO_MAX_ENCODED_BYTES];
static d991_memory_handle_t runtime_memory_handle;
static bool runtime_memory_in_ccm;
static bool startup_checks_pending;
static bool tf_boot_unlocked;
/* Built-in DOOM (doom-nano port). ROM-resident: registered by the extension
 * scan so it is only visible after a SHIFT+RESET boot, with its runtime
 * state allocated from the reusable app pool instead of permanent .bss. */
static bool doom_active;
/* Leaf locks: the engine is evaluated on Legacy, Storage and (via native
 * calc_eval) the Native task; the memory pool is touched by Legacy,
 * Native and Storage scratch. Both are leaf locks - never held while
 * taking another mutex - so no lock-order cycle exists. */
static SemaphoreHandle_t engine_mutex;
static StaticSemaphore_t engine_mutex_storage;
static SemaphoreHandle_t memory_pool_mutex;
static StaticSemaphore_t memory_pool_mutex_storage;
static void engine_lock_enter(void *context)
{
    (void)context;
    (void)xSemaphoreTake(engine_mutex, portMAX_DELAY);
}
static void engine_lock_exit(void *context)
{
    (void)context;
    (void)xSemaphoreGive(engine_mutex);
}
static void memory_pool_lock_enter(void *context)
{
    (void)context;
    (void)xSemaphoreTake(memory_pool_mutex, portMAX_DELAY);
}
static void memory_pool_lock_exit(void *context)
{
    (void)context;
    (void)xSemaphoreGive(memory_pool_mutex);
}
/* The Shift held across reset already unlocked TF; its matrix press event
 * must not latch the UI modifier, or the next physical Shift toggles it off. */
static bool boot_shift_pending;
static uint32_t shift_last_released_ms;

static uint32_t video_output_fps(void)
{
    uint32_t fps = video_source_fps == 0u ? 30u : video_source_fps;
    if (video_speed_index == 0u) {
        fps = (fps + 1u) / 2u;
    } else if (video_speed_index >= 2u) {
        if (fps > 30u) return 60u;
        fps *= 2u;
    }
    return fps == 0u ? 1u : (fps > 60u ? 60u : fps);
}
static uint32_t startup_checks_due;
typedef enum {
    STARTUP_STAGE_MINIMAL = 0,
    STARTUP_STAGE_MEMORY_POOL,
    STARTUP_STAGE_PSRAM,
    STARTUP_STAGE_SD,
    STARTUP_STAGE_RUNTIME,
    STARTUP_STAGE_EXTENSION,
    STARTUP_STAGE_STORAGE,
    STARTUP_STAGE_FONT_CLOCK,
    STARTUP_STAGE_DONE
} startup_stage_t;
static startup_stage_t startup_stage;
/* The STORAGE stage runs one short step per iteration: first the deferred TF
 * scan, then the EEPROM probe/storage bring-up. */
static bool startup_storage_scanned;
static bool startup_extension_failed;
static bool startup_pool_ok;
static uint32_t startup_last_input_ms;
uint32_t d991_debug_startup_scan_sysclk_mhz;
uint32_t d991_debug_startup_stage;
uint32_t d991_debug_startup_stage_count;

typedef enum {
    D991_CLOCK_IDLE = 0,
    D991_CLOCK_COMPUTE
} d991_clock_mode_t;

static uint32_t configured_frequency(d991_clock_mode_t mode)
{
    uint32_t mhz = mode == D991_CLOCK_COMPUTE ?
                   ui.compute_frequency_mhz : ui.idle_frequency_mhz;
    if (mhz == 0u) {
        mhz = mode == D991_CLOCK_COMPUTE ? 160u : STM32_BOARD_BASE_MHZ;
    }
    return mhz;
}

static uint32_t lcd_cycles_to_us(uint32_t cycles)
{
    if (SystemCoreClock == 0u) return 0u;
    return (uint32_t)(((uint64_t)cycles * 1000000ull +
                       (SystemCoreClock / 2u)) / SystemCoreClock);
}

static d991_lcd_result_t refresh_lcd(bool full)
{
    bool was_valid = lcd.sent_framebuffer_valid;
    uint32_t started = DWT->CYCCNT;
    d991_lcd_result_t result = full
        ? d991_lcd_refresh(&lcd, D991_LCD_REFRESH_MODE)
        : d991_lcd_refresh_changed(&lcd, D991_LCD_REFRESH_MODE);
    uint32_t elapsed = DWT->CYCCNT - started;
    uint32_t elapsed_us = lcd_cycles_to_us(elapsed);

    ++d991_debug_lcd_refresh_count;
    d991_debug_lcd_refresh_last_cycles = elapsed;
    d991_debug_lcd_refresh_last_us = elapsed_us;
    if (elapsed > d991_debug_lcd_refresh_max_cycles) {
        d991_debug_lcd_refresh_max_cycles = elapsed;
        d991_debug_lcd_refresh_max_us = elapsed_us;
    }
    if (full || !was_valid) {
        ++d991_debug_lcd_full_count;
        d991_debug_lcd_full_last_cycles = elapsed;
        d991_debug_lcd_full_last_us = elapsed_us;
        if (elapsed > d991_debug_lcd_full_max_cycles) {
            d991_debug_lcd_full_max_cycles = elapsed;
            d991_debug_lcd_full_max_us = elapsed_us;
        }
    } else {
        ++d991_debug_lcd_partial_count;
    }
    return result;
}

static bool video_read_resource(uint32_t offset, uint8_t *data, uint32_t length)
{
    bool ok;
    d991_debug_video_last_offset = offset;
    d991_debug_video_last_length = length;
    ++d991_debug_video_read_calls;
    ok = d991_program_loader_read_resource(&active_package, offset, data, length);
    d991_debug_video_last_read_ok = ok ? 1u : 0u;
    return ok;
}

static bool video_prepare_resource(void)
{
    uint8_t header[D991_VIDEO_HEADER_SIZE];
    uint32_t width;
    uint32_t height;
    uint32_t fps;
    uint32_t frame_count;
    uint32_t frame_bytes;
    uint32_t raw_bytes;
    if (active_package.resource_length < D991_VIDEO_HEADER_SIZE ||
        !video_read_resource(0u, header, sizeof(header)) ||
        memcmp(header, "D991VID1", 8u) != 0) return false;
    width = (uint32_t)header[8] | ((uint32_t)header[9] << 8u);
    height = (uint32_t)header[10] | ((uint32_t)header[11] << 8u);
    fps = (uint32_t)header[12] | ((uint32_t)header[13] << 8u) |
          ((uint32_t)header[14] << 16u) | ((uint32_t)header[15] << 24u);
    frame_count = (uint32_t)header[16] | ((uint32_t)header[17] << 8u) |
                  ((uint32_t)header[18] << 16u) | ((uint32_t)header[19] << 24u);
    frame_bytes = (uint32_t)header[20] | ((uint32_t)header[21] << 8u) |
                  ((uint32_t)header[22] << 16u) | ((uint32_t)header[23] << 24u);
    raw_bytes = (uint32_t)header[24] | ((uint32_t)header[25] << 8u) |
                ((uint32_t)header[26] << 16u) | ((uint32_t)header[27] << 24u);
    if (width != D991_VIDEO_WIDTH || height != D991_VIDEO_HEIGHT ||
        fps == 0u || frame_count == 0u || frame_bytes == 0u ||
        frame_count > UINT32_MAX / D991_VIDEO_FRAME_BYTES ||
        raw_bytes != frame_count * D991_VIDEO_FRAME_BYTES ||
        frame_count > (UINT32_MAX - D991_VIDEO_HEADER_SIZE) / 4u ||
        D991_VIDEO_HEADER_SIZE + frame_count * 4u > active_package.resource_length ||
        frame_bytes > active_package.resource_length -
            (D991_VIDEO_HEADER_SIZE + frame_count * 4u)) return false;
    video_source_fps = fps == 0u ? 30u : fps;
    video_frame_count = frame_count;
    video_resource_frame_base = D991_VIDEO_HEADER_SIZE + frame_count * 4u;
    return true;
}

static bool video_render_frame_once(void)
{
    uint8_t index_bytes[4];
    uint32_t frame_offset;
    uint32_t encoded_length;
    uint32_t position = 2u;
    uint32_t output = 0u;
    d991_debug_video_frame = video_frame;
    d991_debug_video_stage = 1u;
    if (!video_read_resource(D991_VIDEO_HEADER_SIZE + video_frame * 4u,
                             index_bytes, sizeof(index_bytes))) return false;
    frame_offset = (uint32_t)index_bytes[0] |
                   ((uint32_t)index_bytes[1] << 8u) |
                   ((uint32_t)index_bytes[2] << 16u) |
                   ((uint32_t)index_bytes[3] << 24u);
    d991_debug_video_frame_offset = frame_offset;
    d991_debug_video_stage = 2u;
    if (frame_offset > active_package.resource_length -
            video_resource_frame_base ||
        frame_offset + 2u > active_package.resource_length -
            video_resource_frame_base) return false;
    if (!video_read_resource(video_resource_frame_base + frame_offset,
                             video_encoded, 2u)) return false;
    encoded_length = (uint32_t)video_encoded[0] |
                     ((uint32_t)video_encoded[1] << 8u);
    d991_debug_video_encoded_length = encoded_length;
    d991_debug_video_stage = 3u;
    if (encoded_length > sizeof(video_encoded) - 2u ||
        encoded_length > active_package.resource_length -
            video_resource_frame_base - frame_offset - 2u ||
        !video_read_resource(video_resource_frame_base + frame_offset + 2u,
                             video_encoded + 2u, encoded_length)) return false;
    memcpy(d991_debug_video_encoded_bytes, video_encoded + 2u,
           encoded_length < 16u ? encoded_length : 16u);
    d991_debug_video_stage = 4u;
    while (position < encoded_length + 2u && output < sizeof(video_packed)) {
        uint32_t count;
        count = video_encoded[position];
        if (position + 1u >= encoded_length + 2u ||
            count == 0u || output + count > sizeof(video_packed)) {
            d991_debug_video_rle_position = position;
            d991_debug_video_rle_output = output;
            d991_debug_video_stage = 5u;
            return false;
        }
        memset(video_packed + output, video_encoded[position + 1u], count);
        output += count;
        position += 2u;
    }
    d991_debug_video_rle_position = position;
    d991_debug_video_rle_output = output;
    if (output != sizeof(video_packed) || position != encoded_length + 2u) {
        d991_debug_video_stage = 6u;
        return false;
    }
    d991_debug_video_stage = 7u;
    /* The resource is row-major 1bpp; the LCD buffer is page-major with one
     * vertical bit per column. Keep the video in the graphics rows (1..63). */
    memset(lcd.framebuffer, 0, sizeof(lcd.framebuffer));
    {
        uint8_t y;
        uint16_t x;
        for (y = 0u; y < D991_VIDEO_HEIGHT; ++y) {
            uint8_t raw_y = (uint8_t)(y + 1u);
            for (x = 0u; x < D991_VIDEO_WIDTH; ++x) {
                size_t source_index =
                    (((size_t)y * D991_VIDEO_WIDTH) + x) >> 3u;
                uint8_t source_mask = (uint8_t)(0x80u >> (x & 7u));
                if ((video_packed[source_index] & source_mask) != 0u) {
                    size_t target_index =
                        ((size_t)(raw_y >> 3u) * D991_LCD_WIDTH) + x;
                    lcd.framebuffer[target_index] |=
                        (uint8_t)(1u << (raw_y & 7u));
                }
            }
        }
    }
    return true;
}

static bool video_render_frame(void)
{
    uint32_t attempt;
    /* A bad SPI byte can still produce a valid FatFs read. Validate the whole
     * frame through the RLE bounds checks, then retry the complete read before
     * presenting a fatal program I/O error to the user. */
    for (attempt = 0u; attempt < D991_VIDEO_FRAME_READ_RETRIES; ++attempt) {
        d991_debug_video_attempt = attempt + 1u;
        if (video_render_frame_once()) return true;
    }
    return false;
}

static void video_draw_osd(void)
{
    uint32_t now = stm32_board_millis();
    char speed_text[12];
    uint32_t output_fps;
    uint32_t elapsed;
    uint32_t duration;
    uint32_t progress;
    if (video_osd_until == 0u || (int32_t)(now - video_osd_until) >= 0) {
        video_osd_progress = false;
        return;
    }
    output_fps = video_output_fps();
    if (video_paused) {
        strcpy(speed_text, "暂停");
    } else if (video_speed_index == 0u) {
        strcpy(speed_text, "0.5x");
    } else if (video_speed_index == 1u) {
        strcpy(speed_text, "1x");
    } else {
        strcpy(speed_text, "2x");
    }
    /* The text API takes a lower-left baseline. Keep the indicator fully
     * inside the 63-pixel graphics area and center the label on the box,
     * counting UTF-8 codepoints: CJK advance is 13 px, ASCII is 6 px. */
    d991_lcd_fill_rect(&lcd, 150, 1, 41, 13, true);
    d991_lcd_fill_rect(&lcd, 151, 2, 39, 11, false);
    {
        const char *cursor = speed_text;
        uint16_t text_width = 0u;
        while (*cursor != '\0') {
            if (((uint8_t)*cursor & 0xC0u) != 0x80u) {
                text_width = (uint16_t)(text_width +
                    (((uint8_t)*cursor & 0x80u) != 0u ? 13u : 6u));
            }
            ++cursor;
        }
        {
            int16_t speed_x = (int16_t)(170u - (text_width + 1u) / 2u);
            calculator_ui_draw_text(&lcd, speed_x, 12, speed_text,
                                    font_provider, true, false);
        }
    }
    if (video_osd_progress) {
        duration = video_source_fps == 0u ? 0u : video_frame_count / video_source_fps;
        elapsed = video_source_fps == 0u ? 0u : video_frame / video_source_fps;
        progress = video_frame_count == 0u ? 0u :
                   (video_frame * 176u) / video_frame_count;
        d991_lcd_fill_rect(&lcd, 7, 53, 178, 10, false);
        d991_lcd_fill_rect(&lcd, 7, 53, 178, 1, true);
        d991_lcd_fill_rect(&lcd, 7, 62, 178, 1, true);
        d991_lcd_fill_rect(&lcd, 7, 53, 1, 10, true);
        d991_lcd_fill_rect(&lcd, 184, 53, 1, 10, true);
        /* Played portion is solid black over an empty white track. */
        d991_lcd_fill_rect(&lcd, 9, 57, 174, 2, false);
        if (progress != 0u) d991_lcd_fill_rect(&lcd, 9, 57, (uint16_t)progress, 2, true);
        {
            char time_text[24];
            (void)snprintf(time_text, sizeof(time_text), "%lu:%02lu/%lu:%02lu",
                           (unsigned long)(elapsed / 60u), (unsigned long)(elapsed % 60u),
                           (unsigned long)(duration / 60u), (unsigned long)(duration % 60u));
            {
                /* Center the timestamp on the 7..184 progress bar. */
                calculator_ui_text_metrics_t time_metrics;
                int16_t time_x = 96;
                if (calculator_ui_text_measure(time_text, font_provider,
                                               CALCULATOR_UI_TEXT_FONT_AUTO,
                                               false, &time_metrics)) {
                    time_x = (int16_t)(96u - (time_metrics.width + 1u) / 2u);
                }
                calculator_ui_draw_text(&lcd, time_x, 53, time_text,
                                        font_provider, true, true);
            }
        }
    }
}

static void finish_extension(d991_program_vm_status_t status);
static void scan_extensions(void);
static void finish_active_extension_scan(void);
static uint32_t visible_program_count(void);
static bool visible_program_at(uint32_t visible_index, uint32_t *loader_index,
                               d991_program_package_t *package);
static uint32_t video_count(void);
static void start_doom(void);

/* The DOOM state block is allocated through extension_allocate (CCM exec
 * pool, zeroed); derive the pointer from the existing runtime tracking. */
static DoomState *doom_state_pointer(void)
{
    if (runtime_memory_in_ccm) return (DoomState *)extension_ram_storage;
    if (runtime_memory_handle == D991_MEMORY_HANDLE_INVALID) return NULL;
    return d991_memory_internal_pointer(&memory_pool, runtime_memory_handle);
}

/* Visible only after the SHIFT+RESET boot actually scanned extensions. */
static bool doom_registered_now(void)
{
    return tf_boot_unlocked && program_loader.mounted;
}

static void process_doom(void)
{
    DoomState *state;
    uint32_t now;
    if (!doom_active) return;
    state = doom_state_pointer();
    if (state == NULL) {
        finish_extension(D991_VM_ERROR_IO);
        return;
    }
    now = stm32_board_millis();
    /* 60 FPS cadence; a late frame resynchronizes instead of bursting. */
    if ((int32_t)(now - state->next_frame_ms) < 0) return;
    if ((int32_t)(now - state->next_frame_ms) > 100) {
        state->next_frame_ms = now;
    } else {
        state->next_frame_ms += 16u;
    }
    doom_nano_frame(state, now, lcd.framebuffer);
    (void)refresh_lcd(false);
}

static void process_video(void)
{
    uint32_t now;
    if (!video_active) return;
    now = stm32_board_millis();
    if (video_seek_pending != 0) {
        int64_t target = (int64_t)video_frame + video_seek_pending;
        if (target < 0) target = 0;
        if (video_frame_count != 0u && target >= (int64_t)video_frame_count)
            target = (int64_t)video_frame_count - 1;
        video_frame = (uint32_t)target;
        video_seek_pending = 0;
        (void)video_render_frame();
        video_draw_osd();
        (void)refresh_lcd(false);
        video_next_ms = now;
        return;
    }
    if (video_paused) {
        if (video_osd_until != 0u && (int32_t)(now - video_osd_until) >= 0u) {
            video_osd_until = 0u;
            (void)video_render_frame();
            (void)refresh_lcd(false);
        }
        return;
    }
    if ((int32_t)(now - video_next_ms) < 0) return;
    if (!video_render_frame()) {
        video_active = false;
        finish_extension(D991_VM_ERROR_IO);
        return;
    }
    video_draw_osd();
    (void)refresh_lcd(video_frame == 0u);
    ++video_frame;
    if (video_frame >= video_frame_count) video_frame = 0u;
    {
        uint32_t output_fps = video_output_fps();
        uint32_t interval_ms;
        interval_ms = (1000u + output_fps - 1u) / output_fps;
        video_next_ms += interval_ms;
        if ((int32_t)(now - video_next_ms) > 1000) video_next_ms = now + interval_ms;
    }
}

static bool apply_clock_mode(d991_clock_mode_t mode)
{
    uint32_t mhz = configured_frequency(mode);
    if (stm32_board_sysclk_mhz() == mhz) return true;
    /* Clock changes invalidate the extension SPI timing. Match the service
     * contract and release it before a compute boost. */
    if (mode == D991_CLOCK_COMPUTE && extension_active &&
        d991_extension_spi_close(&extension_service) != D991_EXTENSION_OK) {
        return false;
    }
    return stm32_board_set_sysclk(mhz);
}

static void restore_normal_sysclk(void)
{
    (void)apply_clock_mode(D991_CLOCK_IDLE);
}

static void *extension_allocate(void *context, size_t size)
{
    d991_memory_status_t status;
    size_t linker_capacity = (size_t)(D991_NATIVE_EXEC_CAPACITY - D991_NATIVE_EXEC_START);
    (void)context;
    if (runtime_memory_handle != D991_MEMORY_HANDLE_INVALID ||
        runtime_memory_in_ccm) return NULL;
    if (size <= sizeof(extension_ram_storage) && size <= linker_capacity &&
        (uintptr_t)extension_ram_storage >= (uintptr_t)D991_NATIVE_EXEC_START &&
        (uintptr_t)extension_ram_storage + size <= (uintptr_t)D991_NATIVE_EXEC_END) {
        runtime_memory_in_ccm = true;
        memset(extension_ram_storage, 0, sizeof(extension_ram_storage));
        return extension_ram_storage;
    }
    status = d991_memory_alloc(&memory_pool, size, D991_MEMORY_ZERO,
                               &runtime_memory_handle);
    if (status != D991_MEMORY_OK) return NULL;
    return d991_memory_internal_pointer(&memory_pool, runtime_memory_handle);
}

static void extension_release(void *context, void *memory, size_t size)
{
    (void)context;
    (void)size;
    if (runtime_memory_in_ccm && memory == extension_ram_storage) {
        memset(extension_ram_storage, 0, sizeof(extension_ram_storage));
        runtime_memory_in_ccm = false;
        return;
    }
    if (memory == d991_memory_internal_pointer(&memory_pool,
                                               runtime_memory_handle)) {
        (void)d991_memory_free(&memory_pool, runtime_memory_handle);
        runtime_memory_handle = D991_MEMORY_HANDLE_INVALID;
    }
}

static void *storage_allocate(void *context, size_t size)
{
    d991_memory_status_t status;
    (void)context;
    if (storage_memory_handle != D991_MEMORY_HANDLE_INVALID) return NULL;
    status = d991_memory_alloc(&memory_pool, size, D991_MEMORY_ZERO,
                               &storage_memory_handle);
    if (status != D991_MEMORY_OK) return NULL;
    return d991_memory_internal_pointer(&memory_pool, storage_memory_handle);
}

static void storage_release(void *context, void *memory, size_t size)
{
    (void)context;
    (void)memory;
    (void)size;
    if (storage_memory_handle == D991_MEMORY_HANDLE_INVALID) return;
    (void)d991_memory_free(&memory_pool, storage_memory_handle);
    storage_memory_handle = D991_MEMORY_HANDLE_INVALID;
}

static void refresh_storage_status(const char *message)
{
    calc_storage_info_t info;
    calc_storage_program_info_t programs[CALCULATOR_UI_STORAGE_PROGRAM_CAPACITY];
    uint32_t ids[CALCULATOR_UI_STORAGE_PROGRAM_CAPACITY];
    uint16_t bytes[CALCULATOR_UI_STORAGE_PROGRAM_CAPACITY];
    const char *names[CALCULATOR_UI_STORAGE_PROGRAM_CAPACITY];
    size_t count = 0u;
    size_t index;
    memset(&info, 0, sizeof(info));
    if (eeprom_present &&
        calculator_storage_inspect(&storage, &info) == CALC_STORAGE_ERROR_IO) {
        eeprom_present = false;
    }
    if (eeprom_present) {
        calc_storage_status_t status = calculator_storage_kv_list(
            &storage, programs, CALCULATOR_UI_STORAGE_PROGRAM_CAPACITY, &count);
        if (status == CALC_STORAGE_ERROR_IO) eeprom_present = false;
        if (status != CALC_STORAGE_OK) count = 0u;
    }
    for (index = 0u; index < count; ++index) {
        ids[index] = programs[index].program_id;
        bytes[index] = programs[index].data_bytes;
        names[index] = programs[index].name;
    }
    calculator_ui_set_storage_status(&ui, eeprom_present, info.calculator_data,
                                     info.extension_data, message);
    (void)calculator_ui_set_storage_programs(&ui, ids, bytes, names,
                                             (uint8_t)count);
}

static void process_storage_action(calculator_ui_action_t action)
{
    calc_storage_status_t status = CALC_STORAGE_OK;
    if (action == CALCULATOR_UI_ACTION_STORAGE_REFRESH ||
        action == CALCULATOR_UI_ACTION_STORAGE_PROGRAMS) {
        refresh_storage_status(NULL);
        return;
    }
    if (action != CALCULATOR_UI_ACTION_STORAGE_CLEAR_CALCULATOR &&
        action != CALCULATOR_UI_ACTION_STORAGE_CLEAR_EXTENSIONS &&
        action != CALCULATOR_UI_ACTION_STORAGE_CLEAR_ALL &&
        action != CALCULATOR_UI_ACTION_STORAGE_CLEAR_PROGRAM) {
        return;
    }
    if (!eeprom_present) {
        refresh_storage_status("EEPROM unavailable");
        return;
    }
    if (action == CALCULATOR_UI_ACTION_STORAGE_CLEAR_CALCULATOR ||
        action == CALCULATOR_UI_ACTION_STORAGE_CLEAR_ALL) {
        calculator_engine_init(&controller.engine);
    }
    if (action == CALCULATOR_UI_ACTION_STORAGE_CLEAR_CALCULATOR) {
        status = calculator_storage_erase(&storage, CALC_STORAGE_ERASE_CALCULATOR);
    } else if (action == CALCULATOR_UI_ACTION_STORAGE_CLEAR_EXTENSIONS) {
        status = calculator_storage_erase(&storage, CALC_STORAGE_ERASE_EXTENSIONS);
    } else if (action == CALCULATOR_UI_ACTION_STORAGE_CLEAR_ALL) {
        status = calculator_storage_erase(&storage, CALC_STORAGE_ERASE_ALL);
    } else {
        status = calculator_storage_kv_erase_program(
            &storage, calculator_ui_selected_storage_program(&ui));
    }
    if (status == CALC_STORAGE_ERROR_IO) eeprom_present = false;
    refresh_storage_status(status == CALC_STORAGE_OK ? "Done" : "Storage error");
}

static void render(void)
{
    calculator_ui_render_with_font(&lcd, &ui, font_provider);
    (void)refresh_lcd(false);
    redraw = false;
}

static void schedule_storage_save(calculator_ui_action_t action)
{
    if (!eeprom_present || action == CALCULATOR_UI_ACTION_NONE ||
        action == CALCULATOR_UI_ACTION_POWER_OFF ||
        action == CALCULATOR_UI_ACTION_STORAGE_REFRESH ||
        action == CALCULATOR_UI_ACTION_STORAGE_PROGRAMS ||
        action == CALCULATOR_UI_ACTION_STORAGE_CLEAR_PROGRAM ||
        action == CALCULATOR_UI_ACTION_STORAGE_CLEAR_CALCULATOR ||
        action == CALCULATOR_UI_ACTION_STORAGE_CLEAR_EXTENSIONS ||
        action == CALCULATOR_UI_ACTION_STORAGE_CLEAR_ALL) {
        return;
    }
    storage_save_pending = true;
    storage_save_time = stm32_board_millis() + STORAGE_SAVE_DELAY_MS;
}

static void handle_keypad_event(void *context, uint8_t row, uint8_t column, bool pressed)
{
    calculator_ui_action_t action;
    bool compute_boost;
    uint32_t now_ms;
    (void)context;
    {
        d991_native_input_event_t native_event = {
            ((uint32_t)row << 16u) | ((uint32_t)column << 8u) |
                (pressed ? 1u : 0u), HAL_GetTick()
        };
        (void)d991_native_task_post_event(&native_event);
        d991_rtos_wake_native();
    }
    now_ms = stm32_board_millis();
    if (!direction_repeat_dispatching) {
        /* Input task also mutates the repeat state (repeat_poll). */
        taskENTER_CRITICAL();
        d991_keypad_repeat_update(&direction_repeat, row, column, pressed,
                                  now_ms);
        taskEXIT_CRITICAL();
    }
    ++d991_debug_matrix_events;
    d991_debug_matrix_last = ((uint32_t)row << 8u) | column |
                             (pressed ? 0x00010000u : 0u);
    d991_debug_matrix_last_ms = now_ms;
    if (pressed) ++d991_debug_matrix_pressed_events;
    if (pressed && !extension_active) startup_last_input_ms = now_ms;
    /* The Shift held across reset is swallowed below; it must NOT be
     * disarmed by other key presses, or a late first Shift press would
     * latch the UI modifier (SHIFT icon on, MENU opens setup). */
    if (row == 0u && column == 0u) {
        extension_shift_down = pressed;
        if (pressed) {
            /* Swallow the boot Shift's first press so the UI modifier never
             * latches. The swallow expires after 3 s so a normal later
             * Shift press still toggles. */
            if (boot_shift_pending && now_ms < 3000u) return;
        } else if (boot_shift_pending && now_ms < 3000u) {
            /* Releasing the boot Shift must not open the sequential
             * SHIFT+MENU window, or the first MENU press after boot would
             * enter setup instead of the menu. */
            boot_shift_pending = false;
        } else {
            shift_last_released_ms = now_ms;
        }
    }
    /* Handle Shift+MENU at the board layer so the combination is reliable
     * even if the UI modifier state is consumed by another screen. The
     * sequential window counts from the Shift release, not the press, so a
     * normal hold does not expire it. */
    if (pressed && (extension_shift_down ||
                    (uint32_t)(now_ms - shift_last_released_ms) < 500u) &&
        row == 0u && column == 4u &&
        !extension_active && !video_active) {
        ui.shift = true;
        ui.alpha = false;
        ui.screen = CALCULATOR_UI_SCREEN_SETUP;
        ui.setup_index = 0u;
        ui.setup_scroll = 0u;
        ui.shift = false;
        redraw = true;
        return;
    }
    if (pressed && extension_shift_down && row == 5u && column == 4u) {
        power_off = true;
        return;
    }
    if (pressed && extension_shift_down && row == 5u && column == 2u) {
        stm32_board_system_reset();
        return;
    }
    if (video_active) {
        if (!pressed) return;
        if (row == 8u && column == 4u) {
            video_paused = !video_paused;
            video_osd_until = now_ms + 2500u;
            redraw = true;
        } else if (row == 0u && column == 3u) {
            video_speed_index = video_speed_index < 2u ? video_speed_index + 1u : 2u;
            video_osd_until = now_ms + 2500u;
            redraw = true;
        } else if (row == 1u && column == 2u) {
            video_speed_index = video_speed_index > 0u ? video_speed_index - 1u : 0u;
            video_osd_until = now_ms + 2500u;
            redraw = true;
        } else if (row == 1u && column == 3u) {
            uint32_t step = video_source_fps * 5u;
            video_seek_pending += (int32_t)step;
            video_osd_progress = true;
            video_osd_until = now_ms + 2500u;
        } else if (row == 0u && column == 2u) {
            uint32_t step = video_source_fps * 5u;
            video_seek_pending -= (int32_t)step;
            video_osd_progress = true;
            video_osd_until = now_ms + 2500u;
        } else if ((row == 0u && column == 4u) ||
                   (row == 5u && column == 4u)) {
            finish_extension(D991_VM_CANCELLED);
        }
        if (video_active && video_osd_until != 0u) {
            video_draw_osd();
            (void)refresh_lcd(false);
        }
        return;
    }
    if (doom_active) {
        d991_system_key_action_t system_action = d991_system_key_filter(
            &extension_system_keys, row, column, pressed);
        if (system_action == D991_SYSTEM_KEY_MENU) {
            extension_cancel_requested = true;
            return;
        }
        if (system_action == D991_SYSTEM_KEY_POWER_OFF) {
            power_off = true;
            return;
        }
        if (system_action == D991_SYSTEM_KEY_RESET) {
            stm32_board_system_reset();
        }
        if (system_action != D991_SYSTEM_KEY_FORWARD) return;
        doom_nano_key(doom_state_pointer(), row, column, pressed);
        return;
    }
    if (extension_active) {
        d991_system_key_action_t system_action = d991_system_key_filter(
            &extension_system_keys, row, column, pressed);
        uint8_t next;
        if (system_action == D991_SYSTEM_KEY_MENU) {
            extension_cancel_requested = true;
            return;
        }
        if (system_action == D991_SYSTEM_KEY_POWER_OFF) {
            power_off = true;
            return;
        }
        if (system_action == D991_SYSTEM_KEY_RESET) {
            stm32_board_system_reset();
        }
        if (system_action != D991_SYSTEM_KEY_FORWARD) return;
        next = (uint8_t)((extension_input_head + 1u) % D991_VM_INPUT_QUEUE_CAPACITY);
        if (next != extension_input_tail) {
            extension_input[extension_input_head].code =
                (pressed ? 0x00010000u : 0u) | ((uint32_t)row << 8u) | column;
            extension_input[extension_input_head].timestamp_ms = now_ms;
            extension_input_head = next;
            ++d991_debug_extension_key_events;
            d991_debug_extension_key_last = ((uint32_t)row << 8u) |
                                            column | (pressed ? 0x10000u : 0u);
            d991_debug_extension_queue_head = extension_input_head;
            d991_debug_extension_queue_tail = extension_input_tail;
        } else {
            /* A lost transition can corrupt an extension state machine. */
            extension_input_overflow = true;
            extension_cancel_requested = true;
        }
        return;
    }
    if (!pressed || !calculator_ui_handle_matrix_key(&ui, row, column)) return;
    calculator_ui_set_cursor_visible(&ui, true);
    cursor_wake_pending = true;
    compute_boost = ui.pending_action == CALCULATOR_UI_ACTION_EVALUATE ||
                    ui.pending_action == CALCULATOR_UI_ACTION_SOLVE ||
                    ui.pending_action == CALCULATOR_UI_ACTION_ADVANCED_EVALUATE;
    if (compute_boost) (void)apply_clock_mode(D991_CLOCK_COMPUTE);
    (void)xSemaphoreTake(engine_mutex, portMAX_DELAY);
    action = calculator_controller_process(&controller);
    xSemaphoreGive(engine_mutex);
    if (compute_boost) (void)apply_clock_mode(D991_CLOCK_IDLE);
    if (action == CALCULATOR_UI_ACTION_POWER_OFF) {
        power_off = true;
    } else if (action == CALCULATOR_UI_ACTION_RESET) {
        stm32_board_system_reset();
    } else if (action == CALCULATOR_UI_ACTION_FREQUENCY_CHANGED) {
        if (apply_clock_mode(D991_CLOCK_IDLE)) {
            (void)d991_frequency_config_save(ui.idle_frequency_mhz,
                                              ui.compute_frequency_mhz);
        }
    } else if (action == CALCULATOR_UI_ACTION_SETUP_CHANGED) {
        (void)d991_lcd_set_contrast(&lcd, ui.contrast);
    } else if (action == CALCULATOR_UI_ACTION_APP_CHANGED &&
               ui.app >= CALCULATOR_UI_BUILTIN_APP_COUNT) {
        uint32_t visible_index = ui.app - CALCULATOR_UI_BUILTIN_APP_COUNT;
        uint32_t loader_index;
        d991_program_package_t package;
        uint32_t programs = visible_program_count();
        if (visible_program_at(visible_index, &loader_index, &package)) {
            pending_program = loader_index;
            pending_program_valid = true;
            calculator_ui_set_result(&ui, "Running...");
        } else if (visible_index >= programs &&
                   visible_index - programs < native_loader.count) {
            pending_program = program_loader.count + visible_index - programs;
            pending_program_valid = true;
            calculator_ui_set_result(&ui, "Running...");
        } else if (doom_registered_now() &&
                   visible_index == programs + native_loader.count) {
            /* Sentinel index past the TF packages and native entries. */
            pending_program = program_loader.count + native_loader.count;
            pending_program_valid = true;
            calculator_ui_set_result(&ui, "Running...");
        }
    } else if (action == CALCULATOR_UI_ACTION_VIDEO_OPEN) {
        uint32_t index;
        bool found = false;
        if (!tf_boot_unlocked) {
            calculator_ui_set_error(&ui, "请用SHIFT+RESET开机");
            redraw = true;
            return;
        }
        if (!program_loader.mounted) {
            scan_extensions();
        } else {
            /* A boot scan still in flight must converge before the video
             * page reads the registry snapshot. */
            finish_active_extension_scan();
        }
        if (ui.screen != CALCULATOR_UI_SCREEN_VIDEO_FILES) {
            uint32_t videos = video_count();
            ui.video_count = videos > UINT8_MAX ? UINT8_MAX : (uint8_t)videos;
            ui.video_index = 0u;
            if (ui.video_count == 0u) {
                calculator_ui_set_error(&ui, "无视频文件");
                redraw = true;
                return;
            }
            ui.screen = CALCULATOR_UI_SCREEN_VIDEO_FILES;
            redraw = true;
            return;
        }
        uint32_t wanted = ui.video_index;
        for (index = 0u; index < program_loader.count; ++index) {
            d991_program_package_t package;
            if (d991_program_loader_get(index, &package) &&
                package.program_id == D991_VIDEO_PROGRAM_ID) {
                if (wanted != 0u) { --wanted; continue; }
                pending_program = index;
                pending_program_valid = true;
                found = true;
                break;
            }
        }
        if (!found) calculator_ui_set_error(&ui, "无视频文件");
    } else {
        process_storage_action(action);
    }
    schedule_storage_save(action);
    redraw = true;
}

static void keypad_event(void *context, uint8_t row, uint8_t column, bool pressed)
{
    d991_native_input_event_t event;
    size_t depth;
    (void)context;
    event.code = ((uint32_t)row << 16u) | ((uint32_t)column << 8u) |
                 (pressed ? 1u : 0u);
    event.timestamp_ms = stm32_board_millis();
    (void)d991_input_queue_push(&input_queue, &event);
    depth = d991_input_queue_count(&input_queue);
    if (depth > d991_debug_input_queue_depth_max) {
        d991_debug_input_queue_depth_max = (uint32_t)depth;
    }
    d991_debug_input_queue_dropped = d991_input_queue_dropped(&input_queue);
}

static void direction_repeat_event(void *context, uint8_t row,
                                   uint8_t column, bool pressed)
{
    (void)context;
    direction_repeat_dispatching = true;
    keypad_event(NULL, row, column, pressed);
    direction_repeat_dispatching = false;
}

static bool extension_input_poll(bool presses_only, extension_input_event_t *result)
{
    while (extension_input_tail != extension_input_head) {
        extension_input_event_t event = extension_input[extension_input_tail];
        extension_input_tail = (uint8_t)((extension_input_tail + 1u) %
                                         D991_VM_INPUT_QUEUE_CAPACITY);
        d991_debug_extension_queue_tail = extension_input_tail;
        if (!presses_only || (event.code & 0x00010000u) != 0u) {
            if (result != NULL) {
                *result = event;
                ++d991_debug_extension_poll_events;
                d991_debug_extension_poll_last = event.code;
            }
            return true;
        }
    }
    return false;
}

static void vm_write_u32(d991_program_vm_t *vm, uint32_t address, uint32_t value)
{
    vm->ram[address] = (uint8_t)value;
    vm->ram[address + 1u] = (uint8_t)(value >> 8u);
    vm->ram[address + 2u] = (uint8_t)(value >> 16u);
    vm->ram[address + 3u] = (uint8_t)(value >> 24u);
}

static void format_i32(int32_t value, char *text)
{
    char reverse[11];
    uint32_t magnitude;
    uint8_t count = 0u;
    uint8_t index = 0u;
    if (value < 0) {
        text[index++] = '-';
        magnitude = 0u - (uint32_t)value;
    } else {
        magnitude = (uint32_t)value;
    }
    do {
        reverse[count++] = (char)('0' + magnitude % 10u);
        magnitude /= 10u;
    } while (magnitude != 0u);
    while (count != 0u) text[index++] = reverse[--count];
    text[index] = '\0';
}

static d991_program_vm_status_t vm_push(d991_program_vm_t *vm, int32_t value)
{
    if (vm->stack_count >= vm->stack_capacity) {
        return D991_VM_ERROR_STACK;
    }
    vm->stack[vm->stack_count++] = value;
    return D991_VM_OK;
}

static bool vm_pop(d991_program_vm_t *vm, int32_t *value)
{
    if (vm == NULL || value == NULL || vm->stack_count == 0u) return false;
    *value = vm->stack[--vm->stack_count];
    return true;
}

static bool vm_ram_range(const d991_program_vm_t *vm, uint32_t address,
                         uint32_t length)
{
    return vm != NULL && address <= vm->ram_size && length <= vm->ram_size - address;
}

static d991_program_vm_status_t vm_system_call(void *context,
                                                d991_program_vm_t *vm,
                                                uint8_t call)
{
    (void)context;
    if (vm == NULL) return D991_VM_ERROR_ARGUMENT;
    if (call == D991_VM_SYSTEM_DOCUMENT_VIEW) {
        int32_t address;
        if (!vm_pop(vm, &address) || address < 0 ||
            !vm_ram_range(vm, (uint32_t)address,
                          D991_VM_DOCUMENT_REQUEST_SIZE)) {
            return vm_push(vm, -1);
        }
        return vm_push(vm, calculator_ui_document_view_request(
            &extension_document_view, &lcd, vm->ram + (uint32_t)address,
            D991_VM_DOCUMENT_REQUEST_SIZE) ? 1 : -1);
    }
    if (call == D991_VM_SYSTEM_CANVAS_POWER) {
        int32_t x, y, base_address, base_length, exponent_address;
        int32_t exponent_length, black, text_flags;
        calculator_ui_text_font_t text_font = CALCULATOR_UI_TEXT_FONT_AUTO;
        calculator_ui_document_metrics_t metrics;
        char saved_base;
        char saved_exponent;
        if (!vm_pop(vm, &text_flags) || !vm_pop(vm, &black) ||
            !vm_pop(vm, &exponent_length) || !vm_pop(vm, &exponent_address) ||
            !vm_pop(vm, &base_length) || !vm_pop(vm, &base_address) ||
            !vm_pop(vm, &y) || !vm_pop(vm, &x)) return D991_VM_ERROR_STACK;
        if (base_address < 0 || exponent_address < 0 || base_length <= 0 ||
            exponent_length <= 0 ||
            !vm_ram_range(vm, (uint32_t)base_address, (uint32_t)base_length + 1u) ||
            !vm_ram_range(vm, (uint32_t)exponent_address,
                          (uint32_t)exponent_length + 1u) ||
            text_flags < 0 ||
            (text_flags & ~D991_VM_CANVAS_TEXT_FLAGS_MASK) != 0 ||
            (text_flags & (D991_VM_CANVAS_TEXT_FONT_MIXED |
                           D991_VM_CANVAS_TEXT_FONT_COMPACT_ASCII)) ==
                (D991_VM_CANVAS_TEXT_FONT_MIXED |
                 D991_VM_CANVAS_TEXT_FONT_COMPACT_ASCII)) return vm_push(vm, -1);
        if ((text_flags & D991_VM_CANVAS_TEXT_FONT_MIXED) != 0) {
            text_font = CALCULATOR_UI_TEXT_FONT_MIXED;
        } else if ((text_flags & D991_VM_CANVAS_TEXT_FONT_COMPACT_ASCII) != 0) {
            text_font = CALCULATOR_UI_TEXT_FONT_COMPACT_ASCII;
        }
        saved_base = (char)vm->ram[(uint32_t)base_address + (uint32_t)base_length];
        saved_exponent = (char)vm->ram[(uint32_t)exponent_address +
                                       (uint32_t)exponent_length];
        vm->ram[(uint32_t)base_address + (uint32_t)base_length] = '\0';
        vm->ram[(uint32_t)exponent_address + (uint32_t)exponent_length] = '\0';
        if (text_font == CALCULATOR_UI_TEXT_FONT_AUTO &&
            (calculator_ui_text_contains_non_ascii(
                 (char *)vm->ram + (uint32_t)base_address) ||
             calculator_ui_text_contains_non_ascii(
                 (char *)vm->ram + (uint32_t)exponent_address))) {
            text_font = CALCULATOR_UI_TEXT_FONT_MIXED;
        }
        if (!calculator_ui_math_power_measure(
                (char *)vm->ram + (uint32_t)base_address,
                (char *)vm->ram + (uint32_t)exponent_address,
                font_provider, text_font, &metrics)) {
            vm->ram[(uint32_t)base_address + (uint32_t)base_length] =
                (uint8_t)saved_base;
            vm->ram[(uint32_t)exponent_address + (uint32_t)exponent_length] =
                (uint8_t)saved_exponent;
            return vm_push(vm, -1);
        }
        if (extension_document_view.phase != CALCULATOR_UI_DOCUMENT_IDLE) {
            int16_t mapped_x;
            int16_t mapped_y;
            if (!calculator_ui_document_view_map_text(
                    &extension_document_view, (int16_t)x, (int16_t)y,
                    metrics.width, metrics.height, &mapped_x, &mapped_y)) {
                vm->ram[(uint32_t)base_address + (uint32_t)base_length] =
                    (uint8_t)saved_base;
                vm->ram[(uint32_t)exponent_address + (uint32_t)exponent_length] =
                    (uint8_t)saved_exponent;
                return vm_push(vm, 1);
            }
            x = mapped_x;
            y = mapped_y;
        }
        calculator_ui_math_power_draw(
            &lcd, (int16_t)x, (int16_t)y,
            (char *)vm->ram + (uint32_t)base_address,
            (char *)vm->ram + (uint32_t)exponent_address,
            font_provider, text_font, black != 0);
        vm->ram[(uint32_t)base_address + (uint32_t)base_length] =
            (uint8_t)saved_base;
        vm->ram[(uint32_t)exponent_address + (uint32_t)exponent_length] =
            (uint8_t)saved_exponent;
        return vm_push(vm, 1);
    }
    if (call == D991_VM_SYSTEM_CANVAS_LATEX) {
        int32_t x;
        int32_t y;
        int32_t address;
        int32_t length;
        int32_t black;
        int32_t text_flags;
        calculator_ui_text_font_t text_font = CALCULATOR_UI_TEXT_FONT_AUTO;
        calculator_ui_latex_metrics_t metrics;
        calculator_ui_latex_error_t error;
        calculator_ui_latex_status_t status;
        uint8_t saved;
        if (!vm_pop(vm, &text_flags) || !vm_pop(vm, &black) ||
            !vm_pop(vm, &length) || !vm_pop(vm, &address) ||
            !vm_pop(vm, &y) || !vm_pop(vm, &x)) return D991_VM_ERROR_STACK;
        if (address < 0 || length <= 0 ||
            length > (int32_t)CALCULATOR_UI_LATEX_MAX_INPUT ||
            !vm_ram_range(vm, (uint32_t)address, (uint32_t)length + 1u) ||
            text_flags < 0 ||
            (text_flags & ~D991_VM_CANVAS_TEXT_FLAGS_MASK) != 0 ||
            (text_flags & (D991_VM_CANVAS_TEXT_FONT_MIXED |
                           D991_VM_CANVAS_TEXT_FONT_COMPACT_ASCII)) ==
                (D991_VM_CANVAS_TEXT_FONT_MIXED |
                 D991_VM_CANVAS_TEXT_FONT_COMPACT_ASCII)) return vm_push(vm, -1);
        if ((text_flags & D991_VM_CANVAS_TEXT_FONT_MIXED) != 0) {
            text_font = CALCULATOR_UI_TEXT_FONT_MIXED;
        } else if ((text_flags & D991_VM_CANVAS_TEXT_FONT_COMPACT_ASCII) != 0) {
            text_font = CALCULATOR_UI_TEXT_FONT_COMPACT_ASCII;
        }
        saved = vm->ram[(uint32_t)address + (uint32_t)length];
        vm->ram[(uint32_t)address + (uint32_t)length] = '\0';
        if (text_font == CALCULATOR_UI_TEXT_FONT_AUTO &&
            calculator_ui_text_contains_non_ascii(
                (char *)vm->ram + (uint32_t)address)) {
            text_font = CALCULATOR_UI_TEXT_FONT_MIXED;
        }
        status = calculator_ui_latex_parse(
            &extension_latex, (char *)vm->ram + (uint32_t)address, &error);
        if (status == CALCULATOR_UI_LATEX_OK) {
            status = calculator_ui_latex_measure(&extension_latex, font_provider,
                                                  text_font, &metrics);
        }
        if (status != CALCULATOR_UI_LATEX_OK) {
            vm->ram[(uint32_t)address + (uint32_t)length] = saved;
            return vm_push(vm, -(int32_t)status);
        }
        if (extension_document_view.phase != CALCULATOR_UI_DOCUMENT_IDLE) {
            int16_t mapped_x;
            int16_t mapped_y;
            if (!calculator_ui_document_view_map_text(
                    &extension_document_view, (int16_t)x, (int16_t)y,
                    metrics.width, metrics.height, &mapped_x, &mapped_y)) {
                vm->ram[(uint32_t)address + (uint32_t)length] = saved;
                return vm_push(vm, 1);
            }
            x = mapped_x;
            y = mapped_y;
        }
        calculator_ui_latex_draw(&lcd, (int16_t)x, (int16_t)y,
                                 &extension_latex, font_provider, text_font,
                                 black != 0);
        vm->ram[(uint32_t)address + (uint32_t)length] = saved;
        return vm_push(vm, 1);
    }
    if (call == D991_VM_SYSTEM_MEMORY_ALLOC) {
        int32_t size;
        int32_t flags;
        d991_memory_handle_t handle;
        if (!vm_pop(vm, &flags) || !vm_pop(vm, &size) || size <= 0 ||
            d991_memory_alloc(&memory_pool, (size_t)size, (uint32_t)flags,
                              &handle) != D991_MEMORY_OK) {
            return vm_push(vm, -1);
        }
        return vm_push(vm, (int32_t)handle);
    }
    if (call == D991_VM_SYSTEM_MEMORY_FREE) {
        int32_t raw_handle;
        if (!vm_pop(vm, &raw_handle) || raw_handle <= 0 ||
            d991_memory_free(&memory_pool, (uint32_t)raw_handle) !=
                D991_MEMORY_OK) return vm_push(vm, -1);
        return vm_push(vm, 1);
    }
    if (call == D991_VM_SYSTEM_MEMORY_SIZE) {
        int32_t raw_handle;
        size_t size;
        if (!vm_pop(vm, &raw_handle) || raw_handle <= 0 ||
            d991_memory_size(&memory_pool, (uint32_t)raw_handle, &size) !=
                D991_MEMORY_OK || size > INT32_MAX) return vm_push(vm, -1);
        return vm_push(vm, (int32_t)size);
    }
    if (call == D991_VM_SYSTEM_MEMORY_READ ||
        call == D991_VM_SYSTEM_MEMORY_WRITE) {
        int32_t raw_handle;
        int32_t offset;
        int32_t address;
        int32_t length;
        d991_memory_status_t memory_status;
        if (!vm_pop(vm, &length) || !vm_pop(vm, &address) ||
            !vm_pop(vm, &offset) || !vm_pop(vm, &raw_handle) ||
            raw_handle <= 0 || offset < 0 || address < 0 || length < 0 ||
            length > (int32_t)D991_MEMORY_TRANSFER_MAX ||
            !vm_ram_range(vm, (uint32_t)address, (uint32_t)length)) {
            return vm_push(vm, -1);
        }
        if (call == D991_VM_SYSTEM_MEMORY_READ) {
            memory_status = d991_memory_read(
                &memory_pool, (uint32_t)raw_handle, (size_t)offset,
                vm->ram + (uint32_t)address, (size_t)length);
        } else {
            memory_status = d991_memory_write(
                &memory_pool, (uint32_t)raw_handle, (size_t)offset,
                vm->ram + (uint32_t)address, (size_t)length);
        }
        return vm_push(vm, memory_status == D991_MEMORY_OK ? length : -1);
    }
    if (call == D991_VM_SYSTEM_CALC_EVAL) {
        char text[CALCULATOR_UI_RESULT_CAPACITY];
        if (vm->stack_count == 0u) return D991_VM_ERROR_STACK;
        if (vm->stack_count >= 2u) {
            int32_t length_value;
            int32_t address_value;
            double result;
            char saved;
            calc_status_t status;
            (void)vm_pop(vm, &length_value);
            (void)vm_pop(vm, &address_value);
            if (length_value <= 0 || address_value < 0 ||
                !vm_ram_range(vm, (uint32_t)address_value,
                              (uint32_t)length_value + 1u)) {
                return vm_push(vm, -1);
            }
            saved = (char)vm->ram[(uint32_t)address_value + (uint32_t)length_value];
            vm->ram[(uint32_t)address_value + (uint32_t)length_value] = '\0';
            (void)xSemaphoreTake(engine_mutex, portMAX_DELAY);
            status = calculator_engine_eval_real(
                &controller.engine, (char *)vm->ram + (uint32_t)address_value,
                false, 0.0, &result);
            xSemaphoreGive(engine_mutex);
            vm->ram[(uint32_t)address_value + (uint32_t)length_value] = (uint8_t)saved;
            if (status != CALC_OK ||
                calculator_engine_format_real(result, text, sizeof(text)) != CALC_OK) {
                return vm_push(vm, -(int32_t)status - 1);
            }
            (void)vm_push(vm, 1);
        } else {
            format_i32(vm->stack[vm->stack_count - 1u], text);
        }
        calculator_ui_set_result(&ui, text);
        render();
        return D991_VM_OK;
    }
    if (call == D991_VM_SYSTEM_DRAW_TEXT) {
        char text[CALCULATOR_UI_RESULT_CAPACITY];
        uint32_t address;
        uint32_t length;
        if (vm->stack_count < 2u) return D991_VM_ERROR_STACK;
        length = (uint32_t)vm->stack[--vm->stack_count];
        address = (uint32_t)vm->stack[--vm->stack_count];
        if (length == 0u || length >= sizeof(text) ||
            !vm_ram_range(vm, address, length)) {
            return D991_VM_ERROR_FORMAT;
        }
        memcpy(text, vm->ram + address, length);
        text[length] = '\0';
        calculator_ui_set_result(&ui, text);
        render();
        return D991_VM_OK;
    }
    if (call == D991_VM_SYSTEM_READ_KEY) {
        extension_input_event_t event;
        int32_t key = -1;
        if (extension_input_poll(true, &event)) {
            key = (int32_t)(((event.code >> 8u) & 0xffu) * D991_KEYPAD_COLUMNS +
                            (event.code & 0xffu));
        }
        return vm_push(vm, key);
    }
    if (call == D991_VM_SYSTEM_READ_RESOURCE) {
        uint32_t offset;
        uint32_t address;
        uint32_t length;
        int32_t result = -1;
        if (vm->stack_count < 3u) return D991_VM_ERROR_STACK;
        length = (uint32_t)vm->stack[--vm->stack_count];
        address = (uint32_t)vm->stack[--vm->stack_count];
        offset = (uint32_t)vm->stack[--vm->stack_count];
        if (!vm_ram_range(vm, address, length)) {
            return D991_VM_ERROR_FORMAT;
        }
        if (offset <= vm->package.resource_length &&
            length <= vm->package.resource_length - offset &&
            d991_program_loader_read_resource(&vm->package, offset,
                                               vm->ram + address, length)) {
            result = (int32_t)length;
        }
        return vm_push(vm, result);
    }
    if (call == D991_VM_SYSTEM_KV_GET || call == D991_VM_SYSTEM_KV_SET) {
        uint32_t key;
        uint32_t address;
        uint32_t length;
        size_t loaded = 0u;
        int32_t result = -1;
        calc_storage_status_t status = CALC_STORAGE_ERROR_IO;
        if (vm->stack_count < 3u) return D991_VM_ERROR_STACK;
        length = (uint32_t)vm->stack[--vm->stack_count];
        address = (uint32_t)vm->stack[--vm->stack_count];
        key = (uint32_t)vm->stack[--vm->stack_count];
        if (key >= CALC_STORAGE_KV_KEY_COUNT ||
            length > CALC_STORAGE_KV_VALUE_CAPACITY ||
            !vm_ram_range(vm, address, length)) {
            return D991_VM_ERROR_FORMAT;
        }
        if (eeprom_present) {
            if (call == D991_VM_SYSTEM_KV_GET) {
                status = calculator_storage_kv_get(
                    &storage, vm->package.program_id, (uint8_t)key,
                    vm->ram + address, length, &loaded);
                if (status == CALC_STORAGE_OK) result = (int32_t)loaded;
            } else {
                status = calculator_storage_kv_set_named(
                    &storage, vm->package.program_id, vm->package.display_name,
                    (uint8_t)key, vm->ram + address, length);
                if (status == CALC_STORAGE_OK) result = 1;
            }
            if (status == CALC_STORAGE_ERROR_IO) eeprom_present = false;
        }
        return vm_push(vm, result);
    }
    if (call == D991_VM_SYSTEM_CLOCK_SET) {
        int32_t profile;
        d991_clock_mode_t mode;
        uint32_t hz;
        if (!vm_pop(vm, &profile)) return D991_VM_ERROR_STACK;
        if (profile < 0 || profile >= D991_EXTENSION_CLOCK_PROFILE_COUNT) {
            return D991_VM_ERROR_FORMAT;
        }
        if (extension_uart_active) {
            stm32_board_uart_close();
            extension_uart_active = false;
        }
        if (d991_extension_spi_close(&extension_service) != D991_EXTENSION_OK) {
            return D991_VM_ERROR_IO;
        }
        mode = (profile == D991_EXTENSION_CLOCK_120_MHZ ||
                profile == D991_EXTENSION_CLOCK_240_MHZ) ?
               D991_CLOCK_COMPUTE : D991_CLOCK_IDLE;
        if (!apply_clock_mode(mode)) return D991_VM_ERROR_IO;
        hz = configured_frequency(mode) * 1000000u;
        return vm_push(vm, (int32_t)hz);
    }
    if (call == D991_VM_SYSTEM_MATH_EXEC ||
        call == D991_VM_SYSTEM_STRING_FORMAT ||
        call == D991_VM_SYSTEM_BIGINT_EXEC) {
        d991_program_vm_status_t status;
        (void)apply_clock_mode(D991_CLOCK_COMPUTE);
        status = d991_vm_services_call(&vm_services, vm, call);
        (void)apply_clock_mode(D991_CLOCK_IDLE);
        return status;
    }
    if (call == D991_VM_SYSTEM_INPUT_POLL) {
        extension_input_event_t event;
        return vm_push(vm, extension_input_poll(false, &event) ?
                           (int32_t)event.code : -1);
    }
    if (call == D991_VM_SYSTEM_INPUT_STATE) {
        int32_t address;
        uint64_t state = 0u;
        uint8_t row;
        if (!vm_pop(vm, &address)) return D991_VM_ERROR_STACK;
        if (address < 0 || !vm_ram_range(vm, (uint32_t)address, 8u)) {
            return vm_push(vm, -1);
        }
        /* Input task mutates stable_columns during scans; take a
         * consistent 9-byte snapshot. */
        taskENTER_CRITICAL();
        for (row = 0u; row < D991_KEYPAD_ROWS; ++row) {
            state |= (uint64_t)(keypad.stable_columns[row] & 0x3fu) << (row * 6u);
        }
        taskEXIT_CRITICAL();
        for (row = 0u; row < 8u; ++row) {
            vm->ram[(uint32_t)address + row] = (uint8_t)(state >> (row * 8u));
        }
        return vm_push(vm, 8);
    }
    if (call == D991_VM_SYSTEM_TIME_MILLIS) {
        return vm_push(vm, (int32_t)stm32_board_millis());
    }
    if (call == D991_VM_SYSTEM_INPUT_POLL_TIMED) {
        extension_input_event_t event;
        int32_t address;
        if (!vm_pop(vm, &address)) return D991_VM_ERROR_STACK;
        if (address < 0 || !vm_ram_range(vm, (uint32_t)address, 8u)) {
            return vm_push(vm, -1);
        }
        if (!extension_input_poll(false, &event)) return vm_push(vm, 0);
        vm_write_u32(vm, (uint32_t)address, event.code);
        vm_write_u32(vm, (uint32_t)address + 4u, event.timestamp_ms);
        return vm_push(vm, 1);
    }
    if (call == D991_VM_SYSTEM_BASIC_IME) {
        d991_basic_ime_state_t state;
        int32_t address;
        if (!vm_pop(vm, &address) || address < 0 ||
            !vm_ram_range(vm, (uint32_t)address, sizeof(state))) {
            return vm_push(vm, -1);
        }
        memcpy(&state, vm->ram + (uint32_t)address, sizeof(state));
        if (!d991_basic_ime_process(&state)) return vm_push(vm, -1);
        memcpy(vm->ram + (uint32_t)address, &state, sizeof(state));
        return vm_push(vm, 1);
    }
    if (call == D991_VM_SYSTEM_FILE_READ) {
        int32_t path_address, path_length, offset, address, length;
        char path[128];
        int32_t result = -1;
        if (!vm_pop(vm, &length) || !vm_pop(vm, &address) ||
            !vm_pop(vm, &offset) || !vm_pop(vm, &path_length) ||
            !vm_pop(vm, &path_address)) return D991_VM_ERROR_STACK;
        if (path_address >= 0 && path_length > 0 &&
            (uint32_t)path_length < sizeof(path) && offset >= 0 && address >= 0 &&
            length >= 0 && vm_ram_range(vm, (uint32_t)path_address,
                                        (uint32_t)path_length) &&
            vm_ram_range(vm, (uint32_t)address, (uint32_t)length)) {
            memcpy(path, vm->ram + (uint32_t)path_address, (uint32_t)path_length);
            path[path_length] = '\0';
            if (d991_program_loader_read_shared(path, (uint32_t)offset,
                                                vm->ram + (uint32_t)address,
                                                (uint32_t)length)) result = length;
        }
        return vm_push(vm, result);
    }
    if (call == D991_VM_SYSTEM_EXTENSION_COUNT) {
        return vm_push(vm, program_loader.mounted ? (int32_t)program_loader.count : 0);
    }
    if (call == D991_VM_SYSTEM_EXTENSION_INFO) {
        int32_t index;
        int32_t address;
        int32_t capacity;
        d991_program_package_t package;
        size_t length;
        if (!vm_pop(vm, &capacity) || !vm_pop(vm, &address) ||
            !vm_pop(vm, &index) || index < 0 || address < 0 || capacity <= 0 ||
            !vm_ram_range(vm, (uint32_t)address, (uint32_t)capacity) ||
            !d991_program_loader_get((uint32_t)index, &package)) {
            return vm_push(vm, -1);
        }
        length = strlen(package.display_name);
        if (length >= (size_t)capacity) length = (size_t)capacity - 1u;
        memcpy(vm->ram + (uint32_t)address, package.display_name, length);
        vm->ram[(uint32_t)address + length] = '\0';
        return vm_push(vm, (int32_t)package.program_id);
    }
    if (call == D991_VM_SYSTEM_EXTENSION_OPEN) {
        int32_t program_id;
        uint32_t index;
        d991_program_package_t package;
        if (!vm_pop(vm, &program_id) || program_id <= 0 ||
            !program_loader.mounted) return vm_push(vm, -1);
        for (index = 0u; index < program_loader.count; ++index) {
            if (d991_program_loader_get(index, &package) &&
                package.program_id == (uint32_t)program_id) {
                extension_handoff_program_id = (uint32_t)program_id;
                extension_handoff_pending = true;
                return vm_push(vm, 1);
            }
        }
        return vm_push(vm, -1);
    }
    if (call == D991_VM_SYSTEM_CANVAS_PRESENT) {
        uint32_t started = stm32_board_millis();
        d991_lcd_result_t result = refresh_lcd(true);
        uint32_t elapsed = stm32_board_millis() - started;
        ++d991_debug_extension_present_count;
        d991_debug_extension_present_ms = elapsed;
        if (elapsed > d991_debug_extension_present_max_ms) {
            d991_debug_extension_present_max_ms = elapsed;
        }
        return vm_push(vm, result == D991_LCD_OK ? 1 : -1);
    }
    if (call == D991_VM_SYSTEM_CANVAS_CLEAR) {
        int32_t black;
        if (!vm_pop(vm, &black)) return D991_VM_ERROR_STACK;
        d991_lcd_clear_buffer(&lcd, black != 0);
        return vm_push(vm, 1);
    }
    if (call == D991_VM_SYSTEM_CANVAS_PIXEL) {
        int32_t x, y, black;
        if (!vm_pop(vm, &black) || !vm_pop(vm, &y) || !vm_pop(vm, &x)) {
            return D991_VM_ERROR_STACK;
        }
        if (extension_document_view.phase != CALCULATOR_UI_DOCUMENT_IDLE) {
            int16_t mapped_x;
            int16_t mapped_y;
            if (!calculator_ui_document_view_map_pixel(
                    &extension_document_view, (int16_t)x, (int16_t)y,
                    &mapped_x, &mapped_y)) return vm_push(vm, 1);
            x = mapped_x;
            y = mapped_y;
        }
        return vm_push(vm, x >= 0 && y >= 0 &&
            d991_lcd_set_graphics_pixel(&lcd, (uint16_t)x, (uint8_t)y,
                                        black != 0) ? 1 : 0);
    }
    if (call == D991_VM_SYSTEM_CANVAS_LINE) {
        int32_t x0, y0, x1, y1, black;
        if (!vm_pop(vm, &black) || !vm_pop(vm, &y1) || !vm_pop(vm, &x1) ||
            !vm_pop(vm, &y0) || !vm_pop(vm, &x0)) return D991_VM_ERROR_STACK;
        if (extension_document_view.phase != CALCULATOR_UI_DOCUMENT_IDLE) {
            int16_t mx0;
            int16_t my0;
            int16_t mx1;
            int16_t my1;
            if (!calculator_ui_document_view_map_line(
                    &extension_document_view, (int16_t)x0, (int16_t)y0,
                    (int16_t)x1, (int16_t)y1, &mx0, &my0, &mx1, &my1)) {
                return vm_push(vm, 1);
            }
            x0 = mx0; y0 = my0; x1 = mx1; y1 = my1;
        }
        d991_lcd_draw_line(&lcd, (int16_t)x0, (int16_t)y0,
                           (int16_t)x1, (int16_t)y1, black != 0);
        return vm_push(vm, 1);
    }
    if (call == D991_VM_SYSTEM_CANVAS_RECT) {
        int32_t x, y, width, height, black;
        if (!vm_pop(vm, &black) || !vm_pop(vm, &height) ||
            !vm_pop(vm, &width) || !vm_pop(vm, &y) || !vm_pop(vm, &x)) {
            return D991_VM_ERROR_STACK;
        }
        if (width < 0 || height < 0 || width > UINT16_MAX || height > UINT16_MAX) {
            return vm_push(vm, -1);
        }
        if (extension_document_view.phase != CALCULATOR_UI_DOCUMENT_IDLE) {
            int16_t mapped_x;
            int16_t mapped_y;
            if (!calculator_ui_document_view_map_rect(
                    &extension_document_view, (int16_t)x, (int16_t)y,
                    (uint16_t)width, (uint16_t)height,
                    &mapped_x, &mapped_y)) return vm_push(vm, 1);
            x = mapped_x;
            y = mapped_y;
        }
        d991_lcd_fill_rect(&lcd, (int16_t)x, (int16_t)y,
                           (uint16_t)width, (uint16_t)height, black != 0);
        return vm_push(vm, 1);
    }
    if (call == D991_VM_SYSTEM_CANVAS_TEXT || call == D991_VM_SYSTEM_UI_TITLE) {
        int32_t address, length, x = 2, y = 12, black = 1, text_flags = 0;
        calculator_ui_text_font_t text_font = CALCULATOR_UI_TEXT_FONT_AUTO;
        char saved;
        if (call == D991_VM_SYSTEM_CANVAS_TEXT) {
            if (!vm_pop(vm, &text_flags) || !vm_pop(vm, &black) ||
                !vm_pop(vm, &length) || !vm_pop(vm, &address) ||
                !vm_pop(vm, &y) || !vm_pop(vm, &x)) return D991_VM_ERROR_STACK;
        } else if (!vm_pop(vm, &length) || !vm_pop(vm, &address)) {
            return D991_VM_ERROR_STACK;
        }
        if (address < 0 || length <= 0 ||
            !vm_ram_range(vm, (uint32_t)address, (uint32_t)length + 1u)) {
            return vm_push(vm, -1);
        }
        if (text_flags < 0 ||
            (text_flags & ~D991_VM_CANVAS_TEXT_FLAGS_MASK) != 0 ||
            (text_flags & (D991_VM_CANVAS_TEXT_FONT_MIXED |
                           D991_VM_CANVAS_TEXT_FONT_COMPACT_ASCII)) ==
                (D991_VM_CANVAS_TEXT_FONT_MIXED |
                 D991_VM_CANVAS_TEXT_FONT_COMPACT_ASCII)) {
            return vm_push(vm, -1);
        }
        if ((text_flags & D991_VM_CANVAS_TEXT_FONT_MIXED) != 0) {
            text_font = CALCULATOR_UI_TEXT_FONT_MIXED;
        } else if ((text_flags & D991_VM_CANVAS_TEXT_FONT_COMPACT_ASCII) != 0) {
            text_font = CALCULATOR_UI_TEXT_FONT_COMPACT_ASCII;
        }
        saved = (char)vm->ram[(uint32_t)address + (uint32_t)length];
        vm->ram[(uint32_t)address + (uint32_t)length] = '\0';
        if (call == D991_VM_SYSTEM_CANVAS_TEXT &&
            extension_document_view.phase != CALCULATOR_UI_DOCUMENT_IDLE) {
            calculator_ui_text_metrics_t metrics;
            int16_t mapped_x;
            int16_t mapped_y;
            bool mapped;
            if (!calculator_ui_document_view_text_visible(
                    &extension_document_view)) {
                vm->ram[(uint32_t)address + (uint32_t)length] = (uint8_t)saved;
                return vm_push(vm, 1);
            }
            if (!calculator_ui_text_measure(
                    (char *)vm->ram + (uint32_t)address, font_provider,
                    text_font, true, &metrics)) {
                vm->ram[(uint32_t)address + (uint32_t)length] = (uint8_t)saved;
                return vm_push(vm, -1);
            }
            mapped = calculator_ui_document_view_map_text(
                &extension_document_view, (int16_t)x, (int16_t)y,
                metrics.width, metrics.height, &mapped_x, &mapped_y);
            if (!mapped) {
                vm->ram[(uint32_t)address + (uint32_t)length] = (uint8_t)saved;
                return vm_push(vm, 1);
            }
            x = mapped_x;
            y = mapped_y;
        }
        if (call == D991_VM_SYSTEM_UI_TITLE) {
            d991_lcd_clear_buffer(&lcd, false);
            d991_lcd_draw_line(&lcd, 0, 14, 191, 14, true);
        }
        calculator_ui_draw_extension_text_mode(&lcd, (int16_t)x, (int16_t)y,
            (char *)vm->ram + (uint32_t)address, font_provider,
            text_font, black != 0,
            (text_flags & D991_VM_CANVAS_TEXT_OPAQUE) != 0);
        vm->ram[(uint32_t)address + (uint32_t)length] = (uint8_t)saved;
        return vm_push(vm, 1);
    }
    if (call == D991_VM_SYSTEM_CANVAS_BLIT) {
        int32_t x, y, width, height, address, stride, transparent, black;
        uint32_t bytes;
        if (!vm_pop(vm, &black) || !vm_pop(vm, &transparent) ||
            !vm_pop(vm, &stride) || !vm_pop(vm, &address) ||
            !vm_pop(vm, &height) || !vm_pop(vm, &width) ||
            !vm_pop(vm, &y) || !vm_pop(vm, &x)) return D991_VM_ERROR_STACK;
        if (width < 0 || height < 0 || stride < 0 || address < 0 ||
            width > UINT16_MAX || height > UINT16_MAX ||
            ((uint32_t)height != 0u &&
             (uint32_t)stride > UINT32_MAX / (uint32_t)height)) {
            return vm_push(vm, -1);
        }
        bytes = (uint32_t)stride * (uint32_t)height;
        if (!vm_ram_range(vm, (uint32_t)address, bytes)) return vm_push(vm, -1);
        if (extension_document_view.phase != CALCULATOR_UI_DOCUMENT_IDLE) {
            int16_t mapped_x;
            int16_t mapped_y;
            if (!calculator_ui_document_view_map_rect(
                    &extension_document_view, (int16_t)x, (int16_t)y,
                    (uint16_t)width, (uint16_t)height,
                    &mapped_x, &mapped_y)) return vm_push(vm, 1);
            x = mapped_x;
            y = mapped_y;
        }
        d991_lcd_blit_1bpp(&lcd, (int16_t)x, (int16_t)y,
                           (uint16_t)width, (uint16_t)height,
                           vm->ram + (uint32_t)address, (size_t)stride,
                           transparent != 0, black != 0);
        return vm_push(vm, 1);
    }
    if (call == D991_VM_SYSTEM_UART_CONFIGURE) {
        int32_t baudrate;
        if (!vm_pop(vm, &baudrate)) return D991_VM_ERROR_STACK;
        if (d991_extension_spi_close(&extension_service) != D991_EXTENSION_OK) {
            return vm_push(vm, 0);
        }
        stm32_board_uart_close();
        (void)d991_extension_gpio_configure(
            &extension_service, D991_EXTENSION_GPIO_PB6,
            D991_EXTENSION_GPIO_INPUT_FLOATING);
        (void)d991_extension_gpio_configure(
            &extension_service, D991_EXTENSION_GPIO_PB7,
            D991_EXTENSION_GPIO_INPUT_FLOATING);
        extension_uart_active = baudrate > 0 &&
                                stm32_board_uart_configure((uint32_t)baudrate);
        return vm_push(vm, extension_uart_active ? 1 : 0);
    }
    if (call == D991_VM_SYSTEM_UART_WRITE || call == D991_VM_SYSTEM_UART_READ) {
        int32_t address, length;
        uint32_t transferred = 0u;
        if (!vm_pop(vm, &length) || !vm_pop(vm, &address)) return D991_VM_ERROR_STACK;
        if (!extension_uart_active || address < 0 || length < 0 ||
            length > (int32_t)D991_VM_UART_TRANSFER_MAX ||
            !vm_ram_range(vm, (uint32_t)address, (uint32_t)length)) {
            return vm_push(vm, -1);
        }
        if (call == D991_VM_SYSTEM_UART_WRITE) {
            if (length != 0 &&
                stm32_board_uart_write(vm->ram[(uint32_t)address])) {
                transferred = 1u;
            }
        } else {
            while (transferred < (uint32_t)length &&
                   stm32_board_uart_read(vm->ram + (uint32_t)address + transferred)) {
                ++transferred;
            }
        }
        return vm_push(vm, (int32_t)transferred);
    }
    if (call == D991_VM_SYSTEM_UART_CLOSE) {
        stm32_board_uart_close();
        extension_uart_active = false;
        return vm_push(vm, 1);
    }
    if (d991_extension_vm_handles(call)) {
        if (extension_uart_active && call == D991_VM_SYSTEM_SPI_CONFIGURE) {
            stm32_board_uart_close();
            extension_uart_active = false;
        }
        if (extension_uart_active && call == D991_VM_SYSTEM_CLOCK_SET) {
            stm32_board_uart_close();
            extension_uart_active = false;
        }
        if (extension_uart_active &&
            (call == D991_VM_SYSTEM_GPIO_CONFIGURE ||
             call == D991_VM_SYSTEM_GPIO_WRITE ||
             call == D991_VM_SYSTEM_GPIO_READ)) {
            uint32_t required = call == D991_VM_SYSTEM_GPIO_READ ? 1u : 2u;
            if (vm->stack_count >= required) {
                uint32_t pin_position = vm->stack_count - required;
                if (vm->stack[pin_position] == D991_EXTENSION_GPIO_PB6 ||
                    vm->stack[pin_position] == D991_EXTENSION_GPIO_PB7) {
                    stm32_board_uart_close();
                    extension_uart_active = false;
                }
            }
        }
        return d991_extension_vm_call(&extension_service, vm, call);
    }
    return D991_VM_ERROR_PERMISSION;
}

static uint32_t visible_program_count(void)
{
    uint32_t index;
    uint32_t count = 0u;
    d991_program_package_t package;
    for (index = 0u; index < program_loader.count; ++index) {
        if (d991_program_loader_get(index, &package) &&
            package.program_id != D991_VIDEO_PROGRAM_ID) {
            ++count;
        }
    }
    return count;
}

static bool visible_program_at(uint32_t visible_index, uint32_t *loader_index,
                               d991_program_package_t *package)
{
    uint32_t index;
    uint32_t current = 0u;
    d991_program_package_t candidate;
    if (loader_index == NULL || package == NULL) return false;
    for (index = 0u; index < program_loader.count; ++index) {
        if (!d991_program_loader_get(index, &candidate) ||
            candidate.program_id == D991_VIDEO_PROGRAM_ID) continue;
        if (current == visible_index) {
            *loader_index = index;
            *package = candidate;
            return true;
        }
        ++current;
    }
    return false;
}

static uint32_t video_count(void)
{
    uint32_t index;
    uint32_t count = 0u;
    d991_program_package_t package;
    for (index = 0u; index < program_loader.count; ++index) {
        if (d991_program_loader_get(index, &package) &&
            package.program_id == D991_VIDEO_PROGRAM_ID) {
            ++count;
        }
    }
    return count;
}

static bool video_name_provider(void *context, uint32_t index, char *name,
                                size_t capacity)
{
    d991_program_package_t package;
    size_t length;
    (void)context;
    if (name == NULL || capacity == 0u || !program_loader.mounted) return false;
    /* Video packages are intentionally hidden from the normal menu; map the
     * requested video ordinal directly through the loader snapshot. */
    {
        uint32_t candidate_index;
        uint32_t current = 0u;
        for (candidate_index = 0u; candidate_index < program_loader.count;
             ++candidate_index) {
            if (!d991_program_loader_get(candidate_index, &package) ||
                package.program_id != D991_VIDEO_PROGRAM_ID) continue;
            if (current++ == index) {
                length = strlen(package.display_name);
                if (length >= capacity) length = capacity - 1u;
                memcpy(name, package.display_name, length);
                name[length] = '\0';
                return true;
            }
        }
    }
    return false;
}

static bool extension_name_provider(void *context, uint32_t index, char *name,
                                    size_t capacity)
{
    d991_program_package_t package;
    size_t length;
    uint32_t loader_index;
    uint32_t programs = visible_program_count();
    (void)context;
    if (name == NULL || capacity == 0u) return false;
    if (index >= programs) {
        d991_native_package_t native;
        uint32_t native_index = index - programs;
        if (native_index < native_loader.count &&
            d991_native_loader_get(native_index, &native)) {
            length = strlen(native.display_name); if (length >= capacity) length = capacity - 1u;
            memcpy(name, native.display_name, length); name[length] = '\0'; return true;
        }
        if (doom_registered_now() &&
            native_index == native_loader.count) {
            length = strlen("DOOM"); if (length >= capacity) length = capacity - 1u;
            memcpy(name, "DOOM", length); name[length] = '\0'; return true;
        }
        return false;
    }
    if (!visible_program_at(index, &loader_index, &package)) return false;
    length = strlen(package.display_name);
    if (length >= capacity) length = capacity - 1u;
    memcpy(name, package.display_name, length);
    name[length] = '\0';
    return true;
}

static bool extension_icon_provider(void *context, uint32_t index,
                                    uint8_t *pixels, size_t capacity,
                                    uint8_t *width, uint8_t *height,
                                    uint8_t *stride)
{
    d991_program_package_t package;
    (void)context;
    uint32_t loader_index;
    if (pixels == NULL || width == NULL || height == NULL || stride == NULL ||
        !visible_program_at(index, &loader_index, &package)) return false;
    if (package.program_id == 0x4354524cu) {
        const calculator_extension_menu_icon_t *icon =
            &calculator_extension_menu_icons[CALCULATOR_EXTENSION_MENU_ICON_COUNT - 1u];
        size_t bytes = (size_t)icon->stride * icon->height;
        if (capacity < bytes) return false;
        memcpy(pixels, icon->pixels, bytes);
        *width = icon->width;
        *height = icon->height;
        *stride = icon->stride;
        return true;
    }
    return false;
}

static void finish_extension(d991_program_vm_status_t status)
{
    bool was_video = video_active;
    if (doom_active) {
        DoomState *doom_state = doom_state_pointer();
        doom_active = false;
        if (doom_state != NULL) {
            memset(doom_state, 0, doom_nano_state_size());
        }
    }
    if (native_extension_active) {
        d991_native_task_cancel();
        native_extension_active = false;
    }
    video_active = false;
    video_frame = 0u;
    video_frame_count = 0u;
    video_resource_frame_base = 0u;
    video_source_fps = 30u;
    video_speed_index = 1u;
    video_paused = false;
    video_osd_until = 0u;
    video_osd_progress = false;
    video_seek_pending = 0;
    d991_extension_status_t service_status = D991_EXTENSION_OK;
    stm32_board_uart_close();
    extension_uart_active = false;
    /* The service and runtime may not exist yet if an extension could start
     * before the background startup reached their stages; skip then. */
    if (extension_service_ready) {
        service_status = d991_extension_service_reset(&extension_service);
    }
    if (service_status != D991_EXTENSION_OK) {
        extension_service_faulted = true;
        if (status == D991_VM_HALTED || status == D991_VM_CANCELLED) {
            status = D991_VM_ERROR_IO;
        }
    } else {
        extension_service_faulted = false;
    }
    restore_normal_sysclk();
    d991_program_loader_close_code_stream();
    if (runtime_ready) d991_program_runtime_release(&program_runtime);
    d991_memory_pool_reset(&memory_pool);
    runtime_memory_handle = D991_MEMORY_HANDLE_INVALID;
    runtime_memory_in_ccm = false;
    extension_active = false;
    d991_keypad_repeat_init(&direction_repeat);
    extension_cancel_requested = false;
    extension_input_overflow = false;
    d991_system_keys_init(&extension_system_keys);
    extension_shift_down = false;
    extension_input_head = 0u;
    extension_input_tail = 0u;
    extension_handoff_pending = false;
    ui.app = CALCULATOR_UI_APP_CALCULATE;
    ui.screen = was_video && status == D991_VM_CANCELLED ?
                CALCULATOR_UI_SCREEN_SETUP : CALCULATOR_UI_SCREEN_CALCULATE;
    if (status == D991_VM_CANCELLED && !was_video) {
        calculator_ui_set_result(&ui, "Program cancelled");
    } else if (status != D991_VM_HALTED) {
        calculator_ui_set_error(&ui, d991_program_vm_status_text(status));
    } else if (strcmp(ui.result, "Running...") == 0) {
        calculator_ui_set_result(&ui, "Program finished");
    }
    calculator_ui_set_cursor_visible(&ui, true);
    cursor_wake_pending = true;
    redraw = true;
}

/* Common per-launch state reset shared by every extension entry path. */
static void extension_input_reset(void)
{
    extension_input_head = 0u;
    extension_input_tail = 0u;
    extension_cancel_requested = false;
    extension_input_overflow = false;
    d991_system_keys_init(&extension_system_keys);
    d991_keypad_repeat_init(&direction_repeat);
    calculator_ui_document_view_init(&extension_document_view);
}

static void start_extension(uint32_t index)
{
    d991_program_package_reader_t reader;
    d991_program_vm_status_t status;
    if (!runtime_ready || !extension_service_ready) {
        calculator_ui_set_error(&ui, startup_extension_failed ?
                                "Extensions unavailable" :
                                "Extensions initializing");
        redraw = true;
        return;
    }
    if (extension_service_faulted) {
        if (d991_extension_service_reset(&extension_service) != D991_EXTENSION_OK) {
            restore_normal_sysclk();
            calculator_ui_set_error(&ui, "Extension hardware fault; reset required");
            redraw = true;
            return;
        }
        extension_service_faulted = false;
        restore_normal_sysclk();
    }
    if (!program_loader.mounted || index >= program_loader.count ||
        !d991_program_loader_get(index, &active_package)) {
        calculator_ui_set_error(&ui, "Extension unavailable");
        redraw = true;
        return;
    }
    if (active_package.program_id == D991_VIDEO_PROGRAM_ID) {
        if (!video_prepare_resource()) {
            calculator_ui_set_error(&ui, "Video resource invalid");
            redraw = true;
            return;
        }
        extension_active = true;
        video_active = true;
        video_frame = 0u;
        video_speed_index = 1u;
        video_paused = false;
        video_osd_until = 0u;
        video_osd_progress = false;
        video_seek_pending = 0;
        video_next_ms = stm32_board_millis();
        d991_lcd_clear_buffer(&lcd, false);
        redraw = false;
        return;
    }
    /* The scan registered this entry from metadata alone; enforce the full
     * payload CRC once, at the moment the package actually executes. */
    if (!d991_program_loader_verify_package(&active_package)) {
        calculator_ui_set_error(&ui, "Extension CRC failed");
        redraw = true;
        return;
    }
    if (!d991_program_runtime_bind_streamed_config(
            &program_runtime, &extension_vm_storage, extension_stack_storage,
            D991_EXTENSION_STACK_WORDS, extension_calls_storage,
            D991_EXTENSION_CALL_DEPTH, extension_ram_storage,
            sizeof(extension_ram_storage), active_package.code_length,
            active_package.ram_size, active_package.stack_words,
            active_package.call_depth)) {
        calculator_ui_set_error(&ui, "Extension memory request too large");
        redraw = true;
        return;
    }
    if (!d991_program_loader_open_code_stream(&active_package, &reader)) {
        d991_program_runtime_release(&program_runtime);
        calculator_ui_set_error(&ui, "Extension read failed");
        redraw = true;
        return;
    }
    if (!apply_clock_mode(D991_CLOCK_IDLE)) {
        d991_program_loader_close_code_stream();
        d991_program_runtime_release(&program_runtime);
        restore_normal_sysclk();
        calculator_ui_set_error(&ui, "Extension clock unavailable");
        redraw = true;
        return;
    }
    active_package.code_offset = 0u;
    status = d991_program_vm_start(program_runtime.vm, &active_package, &reader,
                                   vm_system_call, NULL);
    if (status != D991_VM_OK) {
        d991_program_loader_close_code_stream();
        d991_program_runtime_release(&program_runtime);
        restore_normal_sysclk();
        calculator_ui_set_error(&ui, d991_program_vm_status_text(status));
        redraw = true;
        return;
    }
    extension_input_reset();
    extension_active = true;
    d991_lcd_clear_buffer(&lcd, false);
    (void)refresh_lcd(true);
    redraw = false;
}

static void start_native_extension(uint32_t native_index)
{
    d991_native_package_t package; d991_native_runtime_config_t runtime_config;
    d991_native_task_config_t task_config;
    memset(&runtime_config, 0, sizeof(runtime_config));
    if (!d991_native_loader_get(native_index, &package) ||
        !d991_native_loader_prepare_runtime(&package, &runtime_config)) {
        calculator_ui_set_error(&ui, "Native extension unavailable"); redraw = true; return;
    }
    runtime_config.resolve_import = d991_native_lcd_adapter_resolve_import;
    runtime_config.resolve_context = &native_lcd_adapter;
    runtime_config.target_mask = D991_NATIVE_TARGET_STM32F407;
    runtime_config.allocate = extension_allocate; runtime_config.release = extension_release;
    runtime_config.memory_context = NULL; runtime_config.api = &native_api;
    memset(&task_config, 0, sizeof(task_config)); task_config.runtime = runtime_config;
    task_config.canvas = &native_canvas; task_config.close_reader = (void (*)(void *))d991_native_loader_close_reader;
    task_config.millis = native_api.millis; task_config.millis_context = native_api.context;
    /* LCD transfers are part of render and can take several milliseconds on
     * the compatible 8080 bus. Keep the watchdog budget bounded but above a
     * valid full refresh time. */
    task_config.step_budget_ms = 50u;
    if (!d991_native_task_submit(&task_config)) { d991_native_loader_close_reader(); calculator_ui_set_error(&ui, "Native extension rejected"); redraw = true; } else {
        native_extension_active = true;
        extension_active = true;
        extension_cancel_requested = false;
        d991_lcd_clear_buffer(&lcd, false);
        redraw = false;
        d991_rtos_wake_native();
    }
}

static void start_doom(void)
{
    DoomState *state;
    if (extension_service_faulted) {
        if (d991_extension_service_reset(&extension_service) != D991_EXTENSION_OK) {
            restore_normal_sysclk();
            calculator_ui_set_error(&ui, "Extension hardware fault; reset required");
            redraw = true;
            return;
        }
        extension_service_faulted = false;
        restore_normal_sysclk();
    }
    state = extension_allocate(NULL, doom_nano_state_size());
    if (state == NULL) {
        calculator_ui_set_error(&ui, "Extension memory request too large");
        redraw = true;
        return;
    }
    if (!apply_clock_mode(D991_CLOCK_COMPUTE)) {
        extension_release(NULL, state, doom_nano_state_size());
        restore_normal_sysclk();
        calculator_ui_set_error(&ui, "Extension clock unavailable");
        redraw = true;
        return;
    }
    extension_input_reset();
    doom_nano_init(state, stm32_board_millis());
    extension_active = true;
    doom_active = true;
    d991_lcd_clear_buffer(&lcd, false);
    doom_nano_frame(state, stm32_board_millis(), lcd.framebuffer);
    state->next_frame_ms = stm32_board_millis() + 16u;
    (void)refresh_lcd(true);
    redraw = false;
}

static void process_extension(void)
{
    d991_program_vm_status_t status;
    uint32_t started_ms;
    uint32_t elapsed_ms;
    if (!extension_active) return;
    if (native_extension_active) {
        if (extension_cancel_requested) {
            finish_extension(D991_VM_CANCELLED);
        } else if (d991_native_task_has_failed()) {
            finish_extension(D991_VM_ERROR_IO);
        }
        return;
    }
    if (extension_input_overflow) {
        finish_extension(D991_VM_ERROR_IO);
        return;
    }
    if (extension_cancel_requested) {
        finish_extension(D991_VM_CANCELLED);
        return;
    }
    if (doom_active) {
        process_doom();
        return;
    }
    if (video_active) {
        process_video();
        return;
    }
    if (extension_handoff_pending) {
        uint32_t index;
        d991_program_package_t package;
        uint32_t requested_id = extension_handoff_program_id;
        extension_handoff_pending = false;
        finish_extension(D991_VM_CANCELLED);
        for (index = 0u; index < program_loader.count; ++index) {
            if (d991_program_loader_get(index, &package) &&
                package.program_id == requested_id) {
                pending_program = index;
                pending_program_valid = true;
                break;
            }
        }
        return;
    }
    /* Input and result pages are idle, including slices that only poll keys. */
    (void)apply_clock_mode(D991_CLOCK_IDLE);
    started_ms = stm32_board_millis();
    status = d991_program_vm_run_slice(program_runtime.vm,
                                       D991_VM_SLICE_INSTRUCTIONS, NULL, NULL);
    elapsed_ms = stm32_board_millis() - started_ms;
    d991_debug_extension_slice_ms = elapsed_ms;
    ++d991_debug_extension_slice_count;
    if (elapsed_ms > d991_debug_extension_slice_max_ms) {
        d991_debug_extension_slice_max_ms = elapsed_ms;
    }
    if (status != D991_VM_YIELDED) finish_extension(status);
}

static void scan_extensions_finalize(void)
{
    uint32_t programs;
    uint32_t videos;
    uint32_t natives;
    if (program_loader.mounted) d991_native_loader_scan(&native_loader);
    programs = program_loader.mounted ? visible_program_count() : 0u;
    natives = program_loader.mounted ? native_loader.count : 0u;
    videos = program_loader.mounted ? video_count() : 0u;
    /* The built-in DOOM entry lives in the same registry window as the TF
     * extensions (doom_registered_now) and only materializes after a
     * SHIFT+RESET boot scan. */
    (void)calculator_ui_set_extension_provider(
        &ui, programs + natives + (doom_registered_now() ? 1u : 0u),
        extension_name_provider, NULL);
    (void)calculator_ui_set_extension_icon_provider(
        &ui, extension_icon_provider, NULL);
    ui.video_count = videos > UINT8_MAX ? UINT8_MAX : (uint8_t)videos;
    (void)calculator_ui_set_video_name_provider(
        &ui, video_name_provider, NULL);
}

/* Converge a running incremental boot scan synchronously; no-op otherwise.
 * Used by paths that read the registry snapshot and cannot tolerate a scan
 * still in flight (video file page, SWD bridge rescan). */
static void finish_active_extension_scan(void)
{
    if (!d991_program_loader_scan_active()) return;
    while (d991_program_loader_scan_step(4u)) { }
    d991_program_loader_scan_finish();
    scan_extensions_finalize();
    redraw = true;
}

static void scan_extensions(void)
{
    /* Synchronous begin+drain+finish. Begin itself converges any in-flight
     * incremental scan first, so this stays safe to call at any point. */
    if (d991_program_loader_scan_begin(&program_loader)) {
        while (d991_program_loader_scan_step(4u)) { }
        d991_program_loader_scan_finish();
    }
    scan_extensions_finalize();
}

static bool open_tf_font_from_candidates(void)
{
    static const char *const paths[] = {
        "0:/D991/FONTS/VonwaonBitmap12.vwf",
        "0:/Program/Fonts/VonwaonBitmap12.vwf",
        /* Some calculator cards ship with only the D991 directory and do
         * not contain the optional FONTS subdirectory. */
        "0:/D991/VonwaonBitmap12.vwf"
    };
    size_t index;
    for (index = 0u; index < sizeof(paths) / sizeof(paths[0]); ++index) {
        if (d991_tf_font_open(&tf_font, paths[index], font_provider)) return true;
    }
    return false;
}

static void process_startup_stage(void)
{
    ++d991_debug_startup_stage_count;
    d991_debug_startup_stage = (uint32_t)startup_stage;
    switch (startup_stage) {
    case STARTUP_STAGE_MINIMAL:
        startup_stage = STARTUP_STAGE_MEMORY_POOL;
        break;
    case STARTUP_STAGE_MEMORY_POOL:
        /* Input, display and the calculator engine never touch the pool, so
         * it can be brought up here; extensions, storage and VM memory
         * syscalls are all later stages or post-ready paths. */
        startup_pool_ok = d991_memory_pool_init(
            &memory_pool, internal_pool_storage.bytes,
            sizeof(internal_pool_storage.bytes), &psram);
        if (startup_pool_ok) {
#if D991_ENABLE_RTOS
            d991_memory_pool_set_lock(&memory_pool, memory_pool_lock_enter,
                                      memory_pool_lock_exit, NULL);
#endif
        } else {
            /* Degraded: extensions and storage are unavailable, the
             * calculator keeps running. */
            startup_extension_failed = true;
        }
        startup_stage = STARTUP_STAGE_PSRAM;
        break;
    case STARTUP_STAGE_PSRAM: {
#if D991_CHECK_PSRAM
        d991_psram_bus_t psram_bus;
        stm32_board_psram_bus(&psram_bus);
        /* PSRAM is optional on this board; probe/self-test failure simply
         * leaves the memory pool running with internal SRAM only. */
        if (psram_bus.transfer != NULL && psram_bus.select != NULL &&
            psram_bus.delay_us != NULL) {
            if (d991_psram_create(&psram, &psram_bus)) {
                if (d991_psram_probe(&psram)) (void)d991_psram_self_test(&psram);
                else stm32_board_psram_release();
            }
        }
#endif
        startup_stage = STARTUP_STAGE_SD;
        break;
    }
    case STARTUP_STAGE_SD: {
#if D991_CHECK_SD
        d991_sd_spi_bus_t sd_bus;
        /* Cheap bus binding only; the card mount (and its retry timeouts)
         * happens on demand through FatFs disk_initialize when TF is first
         * needed, and the SD card must not be touched on a normal boot. */
        stm32_board_sd_bus(&sd_bus);
        (void)d991_sd_spi_init(&d991_tf_card, &sd_bus);
#endif
        startup_stage = STARTUP_STAGE_RUNTIME;
        break;
    }
    case STARTUP_STAGE_RUNTIME: {
        d991_runtime_allocator_t allocator = {
            .context = NULL,
            .allocate = extension_allocate,
            .release = extension_release
        };
        /* Failure only locks out extensions; the calculator keeps running. */
        if (!startup_pool_ok ||
            !d991_program_runtime_create(&program_runtime, &allocator)) {
            startup_extension_failed = true;
        }
        runtime_ready = !startup_extension_failed;
        /* The native adapter and VM services bind before any extension can
         * start; the Native task itself polls nothing until a submission. */
        d991_native_lcd_adapter_bind(&native_lcd_adapter, &lcd, &native_api,
                                     &native_canvas);
        d991_native_lcd_adapter_set_calculator_engine(&native_lcd_adapter,
                                                      &controller.engine);
        native_lcd_adapter.millis = native_millis;
#if D991_ENABLE_RTOS
        d991_native_lcd_adapter_set_engine_guard(&native_lcd_adapter,
                                                 engine_lock_enter,
                                                 engine_lock_exit, NULL);
#endif
        vm_services.engine = &controller.engine;
        startup_stage = STARTUP_STAGE_EXTENSION;
        break;
    }
    case STARTUP_STAGE_EXTENSION:
        stm32_board_extension_backend(&extension_backend);
        if (d991_extension_service_init(&extension_service,
                                        &extension_backend) ==
            D991_EXTENSION_OK) {
            extension_service_ready = true;
        } else {
            startup_extension_failed = true;
        }
        startup_stage = STARTUP_STAGE_STORAGE;
        break;
    case STARTUP_STAGE_STORAGE:
        if (!startup_storage_scanned) {
            startup_storage_scanned = true;
            d991_debug_startup_scan_sysclk_mhz = stm32_board_sysclk_mhz();
            /* Normal boot leaves TF untouched. A SHIFT boot only mounts and
             * opens the first source directory here; candidates then advance
             * a few per legacy iteration and the extension menu populates
             * when the scan drains (legacy_loop_iteration). */
            if (tf_boot_unlocked) {
                (void)d991_program_loader_scan_begin(&program_loader);
            }
            break;
        }
#if D991_CHECK_EEPROM
        if (startup_pool_ok) {
            stm32_board_eeprom(&eeprom);
            eeprom_present = program_loader.mounted &&
                             eeprom.read(eeprom.context, 0u, &storage_probe_byte, 1u);
            if (eeprom_present) {
                calc_storage_allocator_t allocator =
                    { NULL, storage_allocate, storage_release };
                calculator_24cxx_make_storage_backend(&storage_backend, &eeprom);
                calculator_storage_init(&storage, &storage_backend, &allocator);
                /* Never replace a state while the user is actively editing. */
                if (ui.expression[0] == '\0') {
                    (void)xSemaphoreTake(engine_mutex, portMAX_DELAY);
                    (void)calculator_storage_load(&storage, &controller.engine);
                    xSemaphoreGive(engine_mutex);
                }
            }
            refresh_storage_status(NULL);
        }
#endif
        startup_stage = STARTUP_STAGE_FONT_CLOCK;
        break;
    case STARTUP_STAGE_FONT_CLOCK: {
        uint32_t saved_idle_mhz = 0u;
        uint32_t saved_compute_mhz = 0u;
        if (program_loader.mounted && open_tf_font_from_candidates())
            font_provider = d991_tf_font_provider(&tf_font);
        if (extension_service_ready) {
            (void)d991_extension_clock_set(&extension_service,
                                           D991_EXTENSION_CLOCK_30_MHZ);
        }
        if (program_loader.mounted &&
            d991_frequency_config_load(&saved_idle_mhz, &saved_compute_mhz)) {
            ui.idle_frequency_mhz = (uint8_t)saved_idle_mhz;
            ui.compute_frequency_mhz = (uint8_t)saved_compute_mhz;
            ui.frequency_mhz = ui.idle_frequency_mhz;
        } else {
            ui.idle_frequency_mhz = STM32_BOARD_BASE_MHZ;
            ui.compute_frequency_mhz = 160u;
            ui.frequency_mhz = ui.idle_frequency_mhz;
        }
        (void)apply_clock_mode(D991_CLOCK_IDLE);
        startup_stage = STARTUP_STAGE_DONE;
        d991_debug_startup_stage = (uint32_t)startup_stage;
        startup_checks_pending = false;
        redraw = true;
        break;
    }
    default:
        startup_checks_pending = false;
        break;
    }
}

static void shutdown(void)
{
    if (extension_active) finish_extension(D991_VM_CANCELLED);
    if (extension_service_ready) {
        (void)d991_extension_service_reset(&extension_service);
    }
    if (eeprom_present) {
        calc_storage_status_t save_status;
        (void)xSemaphoreTake(engine_mutex, portMAX_DELAY);
        save_status = calculator_storage_save(&storage, &controller.engine);
        xSemaphoreGive(engine_mutex);
        if (save_status == CALC_STORAGE_ERROR_IO) {
            eeprom_present = false;
        }
    }
    storage_save_pending = false;
    d991_tf_font_close(&tf_font);
    d991_program_loader_unmount();
    /* The loader unmount deliberately keeps the card initialized for fast
     * rescans; shutdown is the point where the state must be dropped before
     * SPI2 itself is released. */
    d991_sd_spi_unmount(&d991_tf_card);
    stm32_board_sd_release();
    d991_memory_pool_reset(&memory_pool);
    if (psram.bus.select != NULL) {
        d991_psram_quiesce(&psram);
    }
    stm32_board_psram_release();
    keypad.bus.release_rows(keypad.bus.context);
    (void)d991_lcd_enter_sleep(&lcd);
    stm32_board_delay_ms(2u);
    stm32_board_enter_standby();
}

static void input_iteration(void *context)
{
    (void)context;
    d991_keypad_scan(&keypad, keypad_event, NULL);
    taskENTER_CRITICAL();
    d991_keypad_repeat_poll(&direction_repeat, stm32_board_millis(),
                            direction_repeat_event, NULL);
    taskEXIT_CRITICAL();
}
static void display_iteration(void *context)
{
    (void)context;
    if (redraw && !extension_active) render();
}
static void storage_iteration(void *context)
{
    (void)context;
    /* SD/SPI bus bring-up moved into the startup state machine (SD stage);
     * card mount happens on demand through FatFs. This task only flushes
     * deferred engine saves to the EEPROM and never blocks. */
    if (!storage_save_pending ||
        (int32_t)(stm32_board_millis() - storage_save_time) < 0) return;
    storage_save_pending = false;
    {
        calc_storage_status_t save_status;
        (void)xSemaphoreTake(engine_mutex, portMAX_DELAY);
        save_status = calculator_storage_save(&storage, &controller.engine);
        xSemaphoreGive(engine_mutex);
        if (save_status == CALC_STORAGE_ERROR_IO) {
            eeprom_present = false;
            refresh_storage_status("EEPROM unavailable");
            redraw = true;
        }
    }
}

static void legacy_loop_iteration(void *context)
{
    (void)context;
#if !D991_ENABLE_RTOS
    input_iteration(NULL);
    display_iteration(NULL);
    storage_iteration(NULL);
#endif
    {
        d991_native_input_event_t event;
        /* Keep press transitions visually distinct. Draining the entire
         * backlog under the state mutex lets Display observe only the final
         * cursor position, which looks like a missed key followed by a
         * double step. One event per cycle releases the mutex between states. */
        if (d991_input_queue_pop(&input_queue, &event)) {
            uint32_t latency_ms = stm32_board_millis() - event.timestamp_ms;
            if (latency_ms > d991_debug_input_event_latency_max_ms) {
                d991_debug_input_event_latency_max_ms = latency_ms;
            }
            handle_keypad_event(NULL, (uint8_t)(event.code >> 16u),
                                (uint8_t)(event.code >> 8u),
                                (event.code & 1u) != 0u);
        }
    }
    if (power_off) shutdown();
    /* A host may submit the first file immediately after reset.  The deferred
     * startup scan can leave program_loader.mounted false for a few ticks;
     * mount it before servicing a write so the bridge does not reject a valid
     * request with the transient 0x101 error. */
    if (d991_swd_bridge.magic == D991_SWD_BRIDGE_MAGIC &&
        d991_swd_bridge.status == D991_SWD_BRIDGE_STATUS_BUSY &&
        d991_swd_bridge.command == D991_SWD_BRIDGE_COMMAND_WRITE &&
        !program_loader.mounted && !extension_active) {
        scan_extensions();
    }
    if (d991_swd_bridge_process(program_loader.mounted, extension_active) &&
        d991_swd_bridge.command == D991_SWD_BRIDGE_COMMAND_FORMAT &&
        d991_swd_bridge.status == D991_SWD_BRIDGE_STATUS_DONE) {
        scan_extensions();
        if (!program_loader.mounted) stm32_board_sd_release();
        redraw = true;
    }
    if (d991_swd_bridge.command == D991_SWD_BRIDGE_COMMAND_WRITE &&
        d991_swd_bridge.status != D991_SWD_BRIDGE_STATUS_IDLE) {
        char transfer_status[32];
        if (d991_swd_bridge.status == D991_SWD_BRIDGE_STATUS_BUSY) {
            uint32_t done = d991_swd_bridge.offset + d991_swd_bridge.length;
            uint32_t percent = d991_swd_bridge.total == 0u ? 0u :
                               (done * 100u) / d991_swd_bridge.total;
            (void)snprintf(transfer_status, sizeof(transfer_status),
                           "TF %lu%%", (unsigned long)percent);
        } else if (d991_swd_bridge.status == D991_SWD_BRIDGE_STATUS_DONE) {
            strcpy(transfer_status, "TF 写入完成");
        } else {
            (void)snprintf(transfer_status, sizeof(transfer_status),
                           "TF 错误 %lu", (unsigned long)d991_swd_bridge.error);
        }
        calculator_ui_set_result(&ui, transfer_status);
        redraw = true;
    }
    if (pending_program_valid && !extension_active) {
        uint32_t index = pending_program;
        pending_program_valid = false;
        if (doom_registered_now() &&
            index == program_loader.count + native_loader.count) {
            start_doom();
        } else if (index >= program_loader.count &&
                   index - program_loader.count < native_loader.count) {
            start_native_extension(index - program_loader.count);
        } else {
            start_extension(index);
        }
    }
    process_extension();
    if (cursor_wake_pending) {
        cursor_wake_pending = false;
        cursor_time = stm32_board_millis();
    }
    if ((uint32_t)(stm32_board_millis() - cursor_time) >= 500u) {
        cursor_time += 500u;
        calculator_ui_set_cursor_visible(&ui, !ui.cursor_visible);
        redraw = true;
    }
    /* Incremental SHIFT-boot scan: advance a few candidates per iteration,
     * unconditionally of the startup-stage input-idle gate so the scan is
     * never stalled, and finalize (native scan + provider registration) the
     * moment it drains. Keys keep flowing through the block above. */
    if (d991_program_loader_scan_active()) {
        if (!d991_program_loader_scan_step(4u)) {
            d991_program_loader_scan_finish();
            scan_extensions_finalize();
            redraw = true;
        }
    }
    if (startup_checks_pending && !extension_active &&
        (int32_t)(stm32_board_millis() - startup_checks_due) >= 0 &&
        (uint32_t)(stm32_board_millis() - startup_last_input_ms) >= 250u) {
        process_startup_stage();
        startup_checks_due = stm32_board_millis() + 1u;
    }
    if (!extension_active) {
        stm32_board_idle();
        stm32_board_delay_ms(1u);
    }
}

int main(void)
{
    d991_lcd_bus_t lcd_bus;
    d991_keypad_bus_t keypad_bus;

    stm32_board_init();
    /* Step one after reset: the screen. LCD reset/init is the longest fixed
     * boot operation (hardware reset waits) and lights the display first. */
    stm32_board_lcd_bus(&lcd_bus);
    if (d991_lcd_create(&lcd, &lcd_bus) != D991_LCD_OK) {
        stm32_board_enter_standby();
    }
    (void)d991_lcd_init(&lcd);
    /* Step two: keypad and the input path. */
    stm32_board_keypad_bus(&keypad_bus);
    if (!d991_keypad_create(&keypad, &keypad_bus)) {
        stm32_board_enter_standby();
    }
    d991_keypad_repeat_init(&direction_repeat);
    d991_input_queue_init(&input_queue);
    /* Sample the physical Shift key while rows are already configured. TF is
     * intentionally initialized only for an explicit Shift+reset boot. */
    keypad.bus.select_row(keypad.bus.context, 0u);
    keypad.bus.settle(keypad.bus.context);
    tf_boot_unlocked = (keypad.bus.read_columns(keypad.bus.context) & (1u << 0u)) != 0u;
    /* The held Shift will later surface as a normal matrix press event; mark
     * it so handle_keypad_event consumes it without latching the UI state. */
    boot_shift_pending = tf_boot_unlocked;
    keypad.bus.release_rows(keypad.bus.context);
    /* Step three: what the screen shows. The builtin font renders the main
     * calculator view from the first Display-task tick; TF fonts replace it
     * later in the startup state machine. */
    font_provider = calculator_ui_builtin_zh_font();
    calculator_ui_init(&ui);
    /* Apply the contrast setting from the UI (default 37 / 0x25). */
    (void)d991_lcd_set_contrast(&lcd, ui.contrast);
    calculator_controller_init(&controller, &ui);
    /* The extension service reset uses its 30 MHz compatibility profile. On
     * F407 that profile is implemented as a low safe clock, so restore the
     * dedicated boot clock before the deferred TF scan. The scan, storage
     * probe, and package validation run at 160 MHz; SPI2 data transfers use
     * the board-level conservative DIV16 profile after card initialization. */
    (void)stm32_board_set_sysclk(STM32_BOARD_BOOT_MHZ);
    redraw = true;
    cursor_time = stm32_board_millis();
    /* Everything not needed by screen/keypad/input/display runs one short
     * stage at a time on Legacy via process_startup_stage(): memory pool,
     * PSRAM, SD binding, program runtime, extension service, TF scan,
     * EEPROM, font and frequency restore. The 250 ms input-idle gate in the
     * legacy loop keeps the calculator responsive while the user types. */
    startup_checks_pending = true;
    startup_checks_due = cursor_time + 1u;
    startup_stage = STARTUP_STAGE_MINIMAL;
    startup_storage_scanned = false;
    startup_extension_failed = false;
    startup_pool_ok = false;
    startup_last_input_ms = cursor_time;
    d991_debug_startup_stage = (uint32_t)startup_stage;
    d991_debug_startup_stage_count = 0u;

#if D991_ENABLE_RTOS
    /* FreeRTOS critical sections keep BASEPRI raised before the scheduler
     * starts. Create mutexes only after all HAL tick-dependent boot work. */
    engine_mutex = xSemaphoreCreateMutexStatic(&engine_mutex_storage);
    memory_pool_mutex = xSemaphoreCreateMutexStatic(&memory_pool_mutex_storage);
    if (engine_mutex == NULL || memory_pool_mutex == NULL) {
        stm32_board_enter_standby();
    }
    d991_rtos_set_input_hook(input_iteration, NULL);
    d991_rtos_set_display_hook(display_iteration, NULL);
    d991_rtos_set_storage_hook(storage_iteration, NULL);
    d991_rtos_set_legacy_hook(legacy_loop_iteration, NULL);
    d991_rtos_start();
    for (;;) { }
#else
    for (;;) { legacy_loop_iteration(NULL); }
#endif
}
