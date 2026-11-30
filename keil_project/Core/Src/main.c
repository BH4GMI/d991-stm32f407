#include "stm32_board.h"
#include "main.h"
#include "stm32f4xx_hal_flash.h"
#include "stm32f4xx_hal_flash_ex.h"

#include "calculator_controller.h"
#ifdef D991_QEMU_BOARD
#include "qemu_board.h"
#endif
#include "calculator_storage.h"
#include "d991_flash_storage.h"
#include "calculator_ui.h"
#include "calculator_ui_render.h"
#include "calculator_ui_zh_font.h"
#include "d991_keypad.h"
#include "d991_lcd.h"
#include "d991_native_task.h"
#include "d991_sched.h"
#include "d991_input_queue.h"
#include "d991_native_lcd_adapter.h"
#include "d991_power_policy.h"
#include "d991_shutdown_animation.h"

/* ROM-resident native extensions linked directly into the firmware (run from
 * Flash, context allocated at launch).  Currently just the control-engineering
 * app.  Incremented here when more are added.  There is no TF card: the
 * extension list contains only these built-in apps. */
#define BUILTIN_NATIVE_COUNT 1u
/* The UI starts the single registered extension directly and has no chooser
 * page, so the build must never register more than one. */
_Static_assert(BUILTIN_NATIVE_COUNT <= 1u,
               "at most one ROM native extension can be registered");
/* Provided by driver/control_native/control_native.c (linked into the image). */
extern const d991_native_descriptor_t *d991_native_descriptor(void);
extern bool d991_control_needs_poll(const d991_native_context_t *context);
#include "d991_psram.h"
#include "d991_memory_pool.h"
#include "d991_system_keys.h"
#include "calculator_extension_menu_icons_generated.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

extern char D991_NATIVE_EXEC_START[];
extern char D991_NATIVE_EXEC_END[];
extern char D991_NATIVE_EXEC_CAPACITY[];

#define D991_INTERNAL_POOL_SIZE (32u * 1024u)
/* The original 48 KiB CCM extension region now shares its budget with a
 * properly sized Native stack. No startup/other task stack is reduced. */
#define D991_EXTENSION_RAM_SIZE (40u * 1024u)
/* The installed panel requires an address triplet before each data byte;
 * contiguous mode was hardware-tested and produced a blank framebuffer. */
#define D991_LCD_REFRESH_MODE D991_LCD_REFRESH_COMPATIBLE
#define STORAGE_SAVE_DELAY_MS 2000u
#define STORAGE_SETTINGS_SAVE_DELAY_MS 750u
/* Optional PSRAM bring-up check. Defining it to 0 keeps the code compiled but
 * skips the probe at boot; a missing or slow PSRAM simply leaves the memory
 * pool running with internal SRAM only. There is no TF card: the internal
 * Flash calculator-state store is the only persistent backend and the
 * extension list holds only ROM-resident built-in apps. */
#ifndef D991_CHECK_PSRAM
#define D991_CHECK_PSRAM 1
#endif

static d991_lcd_t lcd;
static d991_native_lcd_adapter_t native_lcd_adapter;
static d991_native_api_t native_api;
static d991_native_canvas_t native_canvas;
/* Text/LaTeX renderer context for native extensions (zh font). */
static d991_native_text_context_t native_text_context;
static uint32_t native_millis(void *context) { (void)context; return HAL_GetTick(); }
static d991_keypad_t keypad;
static d991_keypad_repeat_t direction_repeat;
static d991_input_queue_t input_queue;
static calculator_ui_t ui;
static calculator_controller_t controller;
static const calculator_ui_font_provider_t *font_provider;
static calc_storage_backend_t storage_backend;
static d991_flash_storage_t internal_flash_storage;
static calculator_storage_t storage;
static d991_psram_t psram;
static d991_memory_pool_t memory_pool;
static union {
    max_align_t alignment;
    uint8_t bytes[D991_INTERNAL_POOL_SIZE];
} internal_pool_storage;
static uint8_t extension_ram_storage[D991_EXTENSION_RAM_SIZE]
    __attribute__((section(".ccm_noinit"), aligned(32)));
static d991_memory_handle_t runtime_memory_handle = D991_MEMORY_HANDLE_INVALID;
static bool runtime_memory_in_ccm;
static d991_memory_handle_t storage_memory_handle = D991_MEMORY_HANDLE_INVALID;
/* The compact matrix bank can live alongside a transient numeric job. */
static d991_memory_handle_t numeric_job_memory_handles[2];
static bool storage_available;
static bool redraw;
static bool cursor_wake_pending;
static bool frame_has_blinking_caret;
static bool power_off;
static uint32_t last_key_activity_ms;
static const uint32_t auto_power_off_ms = 3u * 60u * 1000u;
static bool storage_save_pending;
static uint32_t storage_save_time;
static bool pending_builtin_native;
static bool extension_active;
static bool native_extension_active;
static bool extension_cancel_requested;
static uint32_t cursor_time;
static d991_system_key_state_t extension_system_keys;

#ifndef D991_QEMU_BOARD
static bool internal_flash_read(void *context, uint32_t address,
                                uint8_t *data, size_t length)
{
    (void)context;
    if (data == NULL || address < D991_FLASH_STORAGE_SLOT0_BASE ||
        address > D991_FLASH_STORAGE_END ||
        length > (size_t)(D991_FLASH_STORAGE_END - address)) return false;
    memcpy(data, (const void *)(uintptr_t)address, length);
    return true;
}

static bool internal_flash_erase_slot(void *context, uint8_t slot)
{
    FLASH_EraseInitTypeDef erase = {0};
    uint32_t sector_error = 0xffffffffu;
    HAL_StatusTypeDef status;
    (void)context;
    if (slot >= D991_FLASH_STORAGE_SECTOR_COUNT) return false;
    if (HAL_FLASH_Unlock() != HAL_OK) return false;
    erase.TypeErase = FLASH_TYPEERASE_SECTORS;
    erase.Sector = slot == 0u ? FLASH_SECTOR_1 : FLASH_SECTOR_2;
    erase.NbSectors = 1u;
    erase.VoltageRange = FLASH_VOLTAGE_RANGE_3;
    status = HAL_FLASHEx_Erase(&erase, &sector_error);
    (void)HAL_FLASH_Lock();
    return status == HAL_OK && sector_error == 0xffffffffu;
}

static bool internal_flash_program(void *context, uint32_t address,
                                   const uint8_t *data, size_t length)
{
    (void)context;
    if (data == NULL || address < D991_FLASH_STORAGE_SLOT0_BASE ||
        address > D991_FLASH_STORAGE_END ||
        length > (size_t)(D991_FLASH_STORAGE_END - address) ||
        (address & 3u) != 0u ||
        (length & 3u) != 0u) return false;
    if (HAL_FLASH_Unlock() != HAL_OK) return false;
    for (size_t offset = 0u; offset < length; offset += sizeof(uint32_t)) {
        uint32_t word;
        memcpy(&word, data + offset, sizeof(word));
        /* The snapshot writer only programs erased storage. An all-ones
         * word is already present and needs no programming pulse. */
        if (word != UINT32_MAX &&
            HAL_FLASH_Program(FLASH_TYPEPROGRAM_WORD, address + (uint32_t)offset,
                              word) != HAL_OK) {
            (void)HAL_FLASH_Lock();
            return false;
        }
    }
    (void)HAL_FLASH_Lock();
    return true;
}
#endif
uint32_t d991_debug_extension_key_events;
uint32_t d991_debug_extension_key_last;
uint32_t d991_debug_matrix_events;
uint32_t d991_debug_matrix_pressed_events;
uint32_t d991_debug_matrix_last;
uint32_t d991_debug_matrix_last_ms;
#ifdef D991_QEMU_BOARD
uint32_t d991_qemu_last_press;
#endif
uint32_t d991_debug_input_queue_depth_max;
uint32_t d991_debug_input_queue_dropped;
uint32_t d991_debug_input_event_latency_max_ms;
uint32_t d991_debug_memory_pool_internal_used;
uint32_t d991_debug_memory_pool_internal_high_water;
uint32_t d991_debug_memory_pool_external_used;
uint32_t d991_debug_memory_pool_external_high_water;
uint32_t d991_debug_memory_pool_owner_internal[D991_MEMORY_OWNER_COUNT];
uint32_t d991_debug_memory_pool_owner_external[D991_MEMORY_OWNER_COUNT];
uint32_t d991_debug_memory_pool_owner_allocations[D991_MEMORY_OWNER_COUNT];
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
static bool startup_checks_pending;
static uint32_t startup_checks_due;
typedef enum {
    STARTUP_STAGE_PSRAM = 2,
    STARTUP_STAGE_NATIVE,
    STARTUP_STAGE_CLOCK = 5,
    STARTUP_STAGE_DONE
} startup_stage_t;
static startup_stage_t startup_stage;
static bool startup_pool_ok;
uint32_t d991_debug_boot_first_frame_ms;
uint32_t d991_debug_boot_restored_contrast_ms;
uint32_t d991_debug_boot_ready_ms;
uint32_t d991_debug_startup_scan_sysclk_mhz;
uint32_t d991_debug_startup_stage;
uint32_t d991_debug_startup_stage_count;
static uint32_t memory_pool_stats_sample_ms;
static uint32_t memory_pool_sampled_generation;

/* Runtime-adjustable system clock: the idle scene runs at the configured base
 * frequency and evaluation boosts to the compute frequency. There is no TF
 * card, so the frequencies are session settings (defaults below) rather than
 * a persisted card file. */
typedef enum {
    D991_CLOCK_IDLE = 0,
    D991_CLOCK_COMPUTE
} d991_clock_mode_t;

static uint32_t clock_activity_ms;
static uint32_t clock_compute_ms;
static bool clock_compute_valid;
static bool clock_quiet;

static uint32_t configured_frequency(d991_clock_mode_t mode)
{
    uint32_t mhz = mode == D991_CLOCK_COMPUTE ?
                   ui.compute_frequency_mhz : ui.idle_frequency_mhz;
    if (mhz == 0u) {
        mhz = mode == D991_CLOCK_COMPUTE ? 160u : STM32_BOARD_BASE_MHZ;
    }
    return mhz;
}

static bool apply_clock_mode(d991_clock_mode_t mode)
{
    uint32_t now = stm32_board_millis();
    uint32_t mhz;
    clock_quiet = false;
    clock_activity_ms = now;
    if (mode == D991_CLOCK_COMPUTE) {
        clock_compute_ms = now;
        clock_compute_valid = true;
    }
    mhz = d991_ui_power_target(configured_frequency(D991_CLOCK_IDLE),
        configured_frequency(D991_CLOCK_COMPUTE), ui.quiet_frequency_mhz, 0u,
        clock_compute_valid ? now - clock_compute_ms : UINT32_MAX,
        controller.solve_job_active || controller.calculus_job_active);
    return stm32_board_set_sysclk(mhz);
}

static void control_work_clock(void)
{
    (void)apply_clock_mode(D991_CLOCK_COMPUTE);
}

static void settle_work_clock(void)
{
    uint32_t now = stm32_board_millis();
    uint32_t activity_age = now - clock_activity_ms;
    uint32_t compute_age = clock_compute_valid ? now - clock_compute_ms : UINT32_MAX;
    bool job_active = controller.solve_job_active || controller.calculus_job_active;
    uint32_t mhz = d991_ui_power_target(configured_frequency(D991_CLOCK_IDLE),
        configured_frequency(D991_CLOCK_COMPUTE), ui.quiet_frequency_mhz,
        activity_age, compute_age, job_active);
    bool applied = stm32_board_set_sysclk(mhz);
    clock_quiet = applied && activity_age >= 250u && compute_age >= 40u && !job_active;
    /* Expire the lease explicitly so tick rollover cannot revive it. */
    if (clock_compute_valid && now - clock_compute_ms >= 40u)
        clock_compute_valid = false;
}

static void restore_normal_sysclk(void)
{
    (void)apply_clock_mode(D991_CLOCK_IDLE);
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
    status = d991_memory_alloc_owned(&memory_pool, size, D991_MEMORY_ZERO,
        D991_MEMORY_OWNER_EXTENSION_RUNTIME, &runtime_memory_handle);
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
    status = d991_memory_alloc_owned(&memory_pool, size, D991_MEMORY_ZERO,
        D991_MEMORY_OWNER_STORAGE, &storage_memory_handle);
    if (status != D991_MEMORY_OK) return NULL;
    return d991_memory_internal_pointer(&memory_pool, storage_memory_handle);
}

static void *numeric_job_workspace_allocate(void *context, size_t size,
                                            size_t alignment)
{
    void *memory;
    d991_memory_handle_t *slot = NULL;
    (void)context;
    if (!startup_pool_ok || size == 0u || alignment == 0u ||
        alignment > D991_MEMORY_INTERNAL_PAGE_SIZE ||
        D991_MEMORY_INTERNAL_PAGE_SIZE % alignment != 0u) return NULL;
    for (size_t index = 0u; index < sizeof(numeric_job_memory_handles) /
             sizeof(numeric_job_memory_handles[0]); ++index) {
        if (numeric_job_memory_handles[index] == D991_MEMORY_HANDLE_INVALID) {
            slot = &numeric_job_memory_handles[index];
            break;
        }
    }
    if (slot == NULL || d991_memory_alloc_owned(&memory_pool, size, D991_MEMORY_ZERO,
            D991_MEMORY_OWNER_NUMERIC_JOB, slot) != D991_MEMORY_OK) return NULL;
    memory = d991_memory_internal_pointer(&memory_pool, *slot);
    if (memory == NULL || (uintptr_t)memory % alignment != 0u) {
        (void)d991_memory_free(&memory_pool, *slot);
        *slot = D991_MEMORY_HANDLE_INVALID;
        return NULL;
    }
    return memory;
}

static void numeric_job_workspace_release(void *context, void *memory,
                                          size_t size)
{
    (void)context;
    (void)size;
    if (memory == NULL) return;
    for (size_t index = 0u; index < sizeof(numeric_job_memory_handles) /
             sizeof(numeric_job_memory_handles[0]); ++index) {
        d991_memory_handle_t *slot = &numeric_job_memory_handles[index];
        if (*slot == D991_MEMORY_HANDLE_INVALID ||
            d991_memory_internal_pointer(&memory_pool, *slot) != memory) continue;
        if (d991_memory_free(&memory_pool, *slot) == D991_MEMORY_OK)
            *slot = D991_MEMORY_HANDLE_INVALID;
        return;
    }
}

static void sample_memory_pool_stats(void)
{
    uint8_t owner;
    if (!startup_pool_ok) return;
    /* Allocations advance the generation, including an allocate/free pair
     * between samples. A free or reset without allocations lowers usage. */
    if (memory_pool_sampled_generation == memory_pool.generation_seed &&
        d991_debug_memory_pool_internal_used == memory_pool.internal_bytes_used &&
        d991_debug_memory_pool_external_used == memory_pool.external_bytes_used) return;
    memory_pool_sampled_generation = memory_pool.generation_seed;
    d991_debug_memory_pool_internal_used = memory_pool.internal_bytes_used;
    d991_debug_memory_pool_internal_high_water = memory_pool.internal_high_water;
    d991_debug_memory_pool_external_used = memory_pool.external_bytes_used;
    d991_debug_memory_pool_external_high_water = memory_pool.external_high_water;
    for (owner = 0u; owner < D991_MEMORY_OWNER_COUNT; ++owner) {
        d991_memory_owner_stats_t owner_stats;
        if (d991_memory_pool_owner_stats(&memory_pool, owner, &owner_stats)) {
            d991_debug_memory_pool_owner_internal[owner] =
                owner_stats.internal_bytes_used;
            d991_debug_memory_pool_owner_external[owner] =
                owner_stats.external_bytes_used;
            d991_debug_memory_pool_owner_allocations[owner] =
                owner_stats.allocation_count;
        }
    }
}

#ifdef D991_QEMU_BOARD
static void qemu_diagnostics_snapshot(d991_qemu_diagnostics_t *diagnostics)
{
    d991_sched_diagnostics_t sched;
    if (diagnostics == NULL) return;
    memset(diagnostics, 0, sizeof(*diagnostics));
    if (d991_sched_get_diagnostics(&sched)) {
        diagnostics->stack_free_words = sched.stack_free_words;
        diagnostics->stack_reserved_words = sched.stack_reserved_words;
        diagnostics->stack_used_words = sched.stack_used_words;
    }
    diagnostics->input_queue_depth =
        (uint32_t)d991_input_queue_count(&input_queue);
    diagnostics->input_queue_dropped = d991_input_queue_dropped(&input_queue);
    diagnostics->extension_queue_depth = 0u;
    diagnostics->matrix_event_count = d991_debug_matrix_events;
    diagnostics->matrix_last_event = d991_debug_matrix_last;
    diagnostics->matrix_last_press = d991_qemu_last_press;
    diagnostics->pool_internal_used = d991_debug_memory_pool_internal_used;
    diagnostics->pool_internal_high_water =
        d991_debug_memory_pool_internal_high_water;
    diagnostics->pool_external_used = d991_debug_memory_pool_external_used;
    diagnostics->pool_external_high_water =
        d991_debug_memory_pool_external_high_water;
    diagnostics->native_active = native_extension_active;
    diagnostics->stack_overflow = d991_debug_stack_overflow != 0u;
}
#endif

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
    memset(&info, 0, sizeof(info));
    if (storage_available &&
        calculator_storage_inspect(&storage, &info) == CALC_STORAGE_ERROR_IO) {
        storage_available = false;
    }
    calculator_ui_set_storage_status(&ui, storage_available, info.calculator_data,
                                     message);
}

static void process_storage_action(calculator_ui_action_t action)
{
    calc_storage_status_t status = CALC_STORAGE_OK;
    bool reset_calculator =
        action == CALCULATOR_UI_ACTION_STORAGE_CLEAR_CALCULATOR ||
        action == CALCULATOR_UI_ACTION_STORAGE_CLEAR_ALL;
    if (action == CALCULATOR_UI_ACTION_STORAGE_REFRESH) {
        refresh_storage_status(NULL);
        return;
    }
    if (action != CALCULATOR_UI_ACTION_STORAGE_CLEAR_CALCULATOR &&
        action != CALCULATOR_UI_ACTION_STORAGE_CLEAR_ALL) {
        return;
    }
    if (!storage_available) {
        refresh_storage_status("存储不可用");
        return;
    }
    if (reset_calculator) {
        storage_save_pending = false;
        calculator_engine_init(&controller.engine);
        memset(controller.functions, 0, sizeof(controller.functions));
        calculator_controller_restore_display_settings(&controller);
        (void)d991_lcd_set_contrast(&lcd, ui.contrast);
    }
    if (action == CALCULATOR_UI_ACTION_STORAGE_CLEAR_CALCULATOR) {
        status = calculator_storage_erase(&storage, CALC_STORAGE_ERASE_CALCULATOR);
    } else {
        status = calculator_storage_erase(&storage, CALC_STORAGE_ERASE_ALL);
    }
    if (status == CALC_STORAGE_OK && reset_calculator) {
        status = calculator_storage_save_with_functions(&storage,
            &controller.engine, &controller.functions[0][0]);
    }
    if (status == CALC_STORAGE_ERROR_IO) storage_available = false;
    refresh_storage_status(status == CALC_STORAGE_OK ? "Done" : "Storage error");
}

static void render(void)
{
    bool was_blinking = frame_has_blinking_caret;
    frame_has_blinking_caret = calculator_ui_render_with_font(&lcd, &ui, font_provider);
    if (frame_has_blinking_caret && !was_blinking) cursor_time = stm32_board_millis();
    (void)refresh_lcd(false);
    redraw = false;
}

static void run_calculator_benchmark(void)
{
    static const char *const expressions[] = {
        "12.34*56.78+123.456/0.25", "1/3", "sqrt(2)", "sin(30)+cos(45)"
    };
    static calculator_engine_t engine;
    double reference[sizeof(expressions) / sizeof(expressions[0])];
    const unsigned rates[] = {ui.quiet_frequency_mhz, ui.idle_frequency_mhz,
                              ui.compute_frequency_mhz};
    ui.benchmark_state = 2u;
    render();
    bool ok = true;
    for (unsigned i = 0; i < 3u && ok; ++i) {
        calculator_engine_init(&engine);
        ok = stm32_board_set_sysclk(rates[i]);
        if (!ok) break;
        uint32_t start = stm32_board_millis();
        for (unsigned repeat = 0; repeat < 8u && ok; ++repeat) {
            for (unsigned j = 0; j < sizeof(expressions) / sizeof(expressions[0]); ++j) {
                double value;
                ok = calculator_engine_eval_real_cw_detailed(&engine, expressions[j],
                         false, 0.0, &value, NULL) == CALC_OK;
                if (ok && i == 0u && repeat == 0u) reference[j] = value;
                if (!ok || value != reference[j]) {
                    ok = false;
                    break;
                }
            }
        }
        ui.benchmark_mhz[i] = (uint8_t)rates[i];
        uint32_t elapsed = stm32_board_millis() - start;
        ui.benchmark_ms[i] = elapsed != 0u ? elapsed : 1u;
    }
    clock_compute_valid = false;
    (void)apply_clock_mode(D991_CLOCK_IDLE);
    ui.benchmark_state = ok ? 3u : 4u;
}

static void schedule_storage_save(calculator_ui_action_t action)
{
    if (!storage_available || action == CALCULATOR_UI_ACTION_NONE ||
        action == CALCULATOR_UI_ACTION_POWER_OFF ||
        action == CALCULATOR_UI_ACTION_RESET ||
        (action == CALCULATOR_UI_ACTION_APP_CHANGED &&
         ui.app >= CALCULATOR_UI_BUILTIN_APP_COUNT) ||
        action == CALCULATOR_UI_ACTION_NUMERIC_JOB_CANCEL ||
        action == CALCULATOR_UI_ACTION_STORAGE_REFRESH ||
        action == CALCULATOR_UI_ACTION_STORAGE_CLEAR_CALCULATOR ||
        action == CALCULATOR_UI_ACTION_STORAGE_CLEAR_ALL ||
        (action == CALCULATOR_UI_ACTION_EQUATION_SOLVE_EXECUTE &&
         controller.solve_job_active) ||
        (action == CALCULATOR_UI_ACTION_EVALUATE &&
         (controller.solve_job_active || controller.calculus_job_active))) {
        return;
    }
    const bool settings_changed = action == CALCULATOR_UI_ACTION_SETUP_CHANGED ||
        action == CALCULATOR_UI_ACTION_FREQUENCY_CHANGED ||
        action == CALCULATOR_UI_ACTION_RESET_SETTINGS_DATA ||
        action == CALCULATOR_UI_ACTION_RESET_ALL;
    const uint32_t deadline = stm32_board_millis() +
        (settings_changed ? STORAGE_SETTINGS_SAVE_DELAY_MS : STORAGE_SAVE_DELAY_MS);
    if (settings_changed || !storage_save_pending ||
        (int32_t)(deadline - storage_save_time) < 0) {
        storage_save_time = deadline;
    }
    storage_save_pending = true;
}

static void flush_storage_save(void)
{
    if (!storage_available || !storage_save_pending) return;
    storage_save_pending = false;
    (void)apply_clock_mode(D991_CLOCK_IDLE);
    if (calculator_storage_save_with_functions(&storage, &controller.engine,
            &controller.functions[0][0]) == CALC_STORAGE_ERROR_IO) {
        storage_available = false;
        refresh_storage_status("存储不可用");
        redraw = true;
    }
}

static void handle_keypad_event(uint8_t row, uint8_t column, bool pressed)
{
    calculator_ui_action_t action;
    bool compute_boost;
    uint32_t now_ms;
    now_ms = stm32_board_millis();
    last_key_activity_ms = now_ms;
    if (pressed) (void)apply_clock_mode(D991_CLOCK_IDLE);
    ++d991_debug_matrix_events;
    d991_debug_matrix_last = ((uint32_t)row << 8u) | column |
                             (pressed ? 0x00010000u : 0u);
    d991_debug_matrix_last_ms = now_ms;
    if (pressed) ++d991_debug_matrix_pressed_events;
#ifdef D991_QEMU_BOARD
    if (pressed) d991_qemu_last_press = d991_debug_matrix_last;
#endif
    if (extension_active) {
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
            flush_storage_save();
            stm32_board_system_reset();
        }
        if (system_action != D991_SYSTEM_KEY_FORWARD) return;
        /* Built-in native apps consume their own event queue. */
        {
            d991_native_input_event_t native_event = {
                ((uint32_t)row << 16u) | ((uint32_t)column << 8u) |
                    (pressed ? 1u : 0u), now_ms
            };
            ++d991_debug_extension_key_events;
            d991_debug_extension_key_last = ((uint32_t)row << 8u) |
                                            column | (pressed ? 0x10000u : 0u);
            if (d991_native_task_post_event(&native_event))
                d991_sched_wake_native();
        }
        return;
    }
    if (!pressed || !calculator_ui_handle_matrix_key(&ui, row, column)) return;
    /* The reset command restarts the controller, so save before processing it. */
    if (ui.pending_action == CALCULATOR_UI_ACTION_RESET) flush_storage_save();
    calculator_ui_set_cursor_visible(&ui, true);
    cursor_wake_pending = true;
    compute_boost = ui.pending_action == CALCULATOR_UI_ACTION_EVALUATE ||
                    ui.pending_action == CALCULATOR_UI_ACTION_SOLVE ||
                    ui.pending_action == CALCULATOR_UI_ACTION_ADVANCED_EVALUATE ||
                    ui.pending_action == CALCULATOR_UI_ACTION_EQUATION_SOLVE_EXECUTE;
    if (compute_boost) (void)apply_clock_mode(D991_CLOCK_COMPUTE);
    action = calculator_controller_process(&controller);
    if (!controller.solve_job_active && !controller.calculus_job_active &&
        (compute_boost || action == CALCULATOR_UI_ACTION_NUMERIC_JOB_CANCEL))
        (void)apply_clock_mode(D991_CLOCK_IDLE);
    if (action == CALCULATOR_UI_ACTION_POWER_OFF) {
        power_off = true;
    } else if (action == CALCULATOR_UI_ACTION_RESET) {
        stm32_board_system_reset();
    } else if (action == CALCULATOR_UI_ACTION_BENCHMARK) {
        run_calculator_benchmark();
    } else if (action == CALCULATOR_UI_ACTION_FREQUENCY_CHANGED) {
        (void)apply_clock_mode(D991_CLOCK_IDLE);
    } else if (action == CALCULATOR_UI_ACTION_SETUP_CHANGED ||
               action == CALCULATOR_UI_ACTION_RESET_SETTINGS_DATA ||
               action == CALCULATOR_UI_ACTION_RESET_ALL) {
        if (action != CALCULATOR_UI_ACTION_SETUP_CHANGED)
            (void)apply_clock_mode(D991_CLOCK_IDLE);
        (void)d991_lcd_set_contrast(&lcd, ui.contrast);
    } else if (action == CALCULATOR_UI_ACTION_APP_CHANGED &&
               ui.app >= CALCULATOR_UI_BUILTIN_APP_COUNT) {
        /* The extension list holds only ROM-resident built-in apps. */
        uint32_t visible_index = ui.app - CALCULATOR_UI_BUILTIN_APP_COUNT;
        if (visible_index < BUILTIN_NATIVE_COUNT) {
            pending_builtin_native = true;
            calculator_ui_set_result(&ui, "Running...");
        }
    } else {
        process_storage_action(action);
    }
    schedule_storage_save(action);
    redraw = true;
}

static void enqueue_keypad_event(uint8_t row, uint8_t column, bool pressed,
                                 uint32_t now)
{
    d991_native_input_event_t event;
    size_t depth;
    event.code = ((uint32_t)row << 16u) | ((uint32_t)column << 8u) |
                 (pressed ? 1u : 0u);
    event.timestamp_ms = now;
    (void)d991_input_queue_push(&input_queue, &event);
    depth = d991_input_queue_count(&input_queue);
    if (depth > d991_debug_input_queue_depth_max) {
        d991_debug_input_queue_depth_max = (uint32_t)depth;
    }
    d991_debug_input_queue_dropped = d991_input_queue_dropped(&input_queue);
}

static void keypad_event(void *context, uint8_t row, uint8_t column, bool pressed)
{
    (void)context;
    uint32_t now = stm32_board_millis();
    /* A debounced physical transition owns repeat state. Generated events
     * reach the same queue, but never start or prolong their own timer. */
    d991_keypad_repeat_update(&direction_repeat, row, column, pressed, now);
    enqueue_keypad_event(row, column, pressed, now);
}

static void direction_repeat_event(void *context, uint8_t row,
                                   uint8_t column, bool pressed)
{
    (void)context;
    enqueue_keypad_event(row, column, pressed, stm32_board_millis());
}

static bool extension_name_provider(void *context, uint32_t index, char *name,
                                    size_t capacity)
{
    static const char builtin_name[] = "\xe6\x8e\xa7\xe5\x88\xb6\xe5\xb7\xa5\xe7\xa8\x8b"; /* 控制工程 */
    (void)context;
    if (name == NULL || capacity < sizeof(builtin_name) ||
        index >= BUILTIN_NATIVE_COUNT) return false;
    memcpy(name, builtin_name, sizeof(builtin_name));
    return true;
}

static bool extension_icon_provider(void *context, uint32_t index,
                                    uint8_t *pixels, size_t capacity,
                                    uint8_t *width, uint8_t *height,
                                    uint8_t *stride)
{
    const calculator_extension_menu_icon_t *icon;
    size_t bytes;
    (void)context;
    if (index >= BUILTIN_NATIVE_COUNT || pixels == NULL || width == NULL ||
        height == NULL || stride == NULL) return false;
    /* Built-in control-engineering extension reuses the CTRL menu icon. */
    icon = &calculator_extension_menu_icons[CALCULATOR_EXTENSION_MENU_ICON_COUNT - 1u];
    bytes = (size_t)icon->stride * icon->height;
    if (capacity < bytes) return false;
    memcpy(pixels, icon->pixels, bytes);
    *width = icon->width; *height = icon->height; *stride = icon->stride;
    return true;
}

static void register_builtin_extensions(void)
{
    (void)calculator_ui_set_extension_provider(
        &ui, BUILTIN_NATIVE_COUNT, extension_name_provider, NULL);
    (void)calculator_ui_set_extension_icon_provider(
        &ui, extension_icon_provider, NULL);
}

static void reset_direction_repeat(void)
{
    uint32_t irq = d991_sched_enter_critical();
    d991_keypad_repeat_init(&direction_repeat);
    d991_sched_exit_critical(irq);
}

/* Tear down the running built-in extension and return to the calculator.
 * `failed` distinguishes a runtime fault (show an error) from the normal
 * MENU/AC exit (silent return). */
static void finish_extension(bool failed)
{
    if (native_extension_active) {
        d991_native_task_cancel();
        native_extension_active = false;
    }
    restore_normal_sysclk();
    /* The runtime releases its own context on cancel. Calculator allocations
     * such as the Decimal matrix bank outlive a visit to this app. */
    extension_active = false;
    reset_direction_repeat();
    extension_cancel_requested = false;
    d991_system_keys_init(&extension_system_keys);
    ui.app = CALCULATOR_UI_APP_CALCULATE;
    ui.screen = CALCULATOR_UI_SCREEN_CALCULATE;
    if (!failed) {
        /* MENU is the normal return key for an extension. Resume the
         * calculator without leaving a cancellation result on its screen. */
        calculator_ui_clear_message(&ui);
        ui.result[0] = '\0';
        ui.result_valid = false;
        ui.error = false;
    } else {
        calculator_ui_set_error(&ui, "Extension failed");
    }
    calculator_ui_set_cursor_visible(&ui, true);
    cursor_wake_pending = true;
    redraw = true;
}

/* Launch the ROM-resident control-engineering native extension.  The
 * descriptor is linked into the firmware, the context (~17.7 KiB) is
 * allocated at runtime through extension_allocate() (CCM extension region or
 * internal SRAM pool) and freed on shutdown. */
static void start_builtin_native_extension(void)
{
    d991_native_runtime_config_t runtime_config;
    d991_native_task_config_t task_config;
    memset(&runtime_config, 0, sizeof(runtime_config));
    runtime_config.target_mask = D991_NATIVE_TARGET_STM32F407;
    runtime_config.allocate = extension_allocate;
    runtime_config.release = extension_release;
    runtime_config.memory_context = NULL;
    runtime_config.api = &native_api;
    memset(&task_config, 0, sizeof(task_config));
    task_config.runtime = runtime_config;
    task_config.canvas = &native_canvas;
    task_config.millis = native_api.millis;
    task_config.millis_context = native_api.context;
    /* LCD transfers are part of render and can take several milliseconds on
     * the compatible 8080 bus. Keep the watchdog budget bounded but above a
     * valid full refresh time. */
    task_config.step_budget_ms = 50u;
    task_config.builtin_descriptor = d991_native_descriptor();
    task_config.builtin_needs_poll = d991_control_needs_poll;
    if (!d991_native_task_submit(&task_config)) {
        calculator_ui_set_error(&ui, "\xe5\x86\x85\xe5\xad\x98\xe4\xb8\x8d\xe8\xb6\xb3\xef\xbc\x8c\xe6\x97\xa0\xe6\xb3\x95\xe5\x90\xaf\xe5\x8a\xa8\xe6\x8e\xa7\xe5\x88\xb6\xe5\xb7\xa5\xe7\xa8\x8b"); /* 内存不足，无法启动控制工程 */
        redraw = true;
    } else {
        native_extension_active = true;
        extension_active = true;
        extension_cancel_requested = false;
        d991_system_keys_init(&extension_system_keys);
        reset_direction_repeat();
        d991_lcd_clear_buffer(&lcd, false);
        redraw = false;
        d991_sched_wake_native();
    }
}

static void process_extension(void)
{
    if (!extension_active) return;
    if (extension_cancel_requested) {
        finish_extension(false);
    } else if (d991_native_task_has_failed()) {
        finish_extension(true);
    }
}

static bool restore_boot_settings(void)
{
    d991_debug_startup_scan_sysclk_mhz = stm32_board_sysclk_mhz();
    startup_pool_ok = d991_memory_pool_init(
        &memory_pool, internal_pool_storage.bytes,
        sizeof(internal_pool_storage.bytes), &psram);
    if (!startup_pool_ok) return false;
    calculator_controller_set_workspace_allocator(&controller,
        numeric_job_workspace_allocate, numeric_job_workspace_release, NULL);

    calc_storage_allocator_t allocator = { NULL, storage_allocate, storage_release };
    d991_flash_storage_ops_t flash_ops = {
        NULL, internal_flash_read, internal_flash_erase_slot, internal_flash_program
    };
    storage_available = d991_flash_storage_init(&internal_flash_storage,
        &flash_ops, NULL, &storage_backend);
    bool restored = false;
    if (storage_available) {
        calculator_storage_init(&storage, &storage_backend, &allocator);
        if (calculator_storage_load_with_functions(&storage,
                &controller.engine, &controller.functions[0][0]) == CALC_STORAGE_OK) {
            calculator_controller_clear_power_cycle_memories(&controller);
            calculator_controller_restore_display_settings(&controller);
            restored = true;
        }
    }
    refresh_storage_status(NULL);
    return restored;
}

static void process_startup_stage(void)
{
    ++d991_debug_startup_stage_count;
    d991_debug_startup_stage = (uint32_t)startup_stage;
    switch (startup_stage) {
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
        startup_stage = STARTUP_STAGE_NATIVE;
        break;
    }
    case STARTUP_STAGE_NATIVE:
        /* The native adapter binds before any extension can start; the
         * Native step itself polls nothing until a submission. */
        d991_native_lcd_adapter_bind(&native_lcd_adapter, &lcd, &native_api,
                                     &native_canvas);
        d991_native_lcd_adapter_set_calculator_engine(&native_lcd_adapter,
                                                      &controller.engine);
        native_lcd_adapter.millis = native_millis;
        /* Wire the native text/LaTeX renderer so canvas_text and canvas_latex
         * draw UTF-8 (Chinese labels / Routh LaTeX) via the zh font. */
        native_text_context.lcd = &lcd;
        native_text_context.font = calculator_ui_builtin_zh_font();
        d991_native_lcd_adapter_set_text_renderer(&native_lcd_adapter,
            d991_native_lcd_adapter_render_extension_text, &native_text_context);
        startup_stage = STARTUP_STAGE_CLOCK;
        break;
    case STARTUP_STAGE_CLOCK:
        (void)apply_clock_mode(D991_CLOCK_IDLE);
        startup_stage = STARTUP_STAGE_DONE;
        d991_debug_startup_stage = (uint32_t)startup_stage;
        startup_checks_pending = false;
        d991_debug_boot_ready_ms = stm32_board_millis();
        redraw = true;
        break;
    default:
        startup_checks_pending = false;
        break;
    }
}

/* Show the fixed power-off card before saving state, so it never waits for
 * Flash. The panel holds the image while the MCU sleeps through the delay. */
static void play_power_off_animation(void)
{
    uint8_t frame[D991_LCD_FRAMEBUFFER_SIZE];
    uint8_t steps = d991_shutdown_animation_steps();
    for (uint8_t step = 0u; step < steps; ++step) {
        if (!d991_shutdown_animation_decode(step, frame, sizeof(frame))) return;
        memcpy(lcd.framebuffer, frame, sizeof(frame));
        (void)refresh_lcd(true);
#ifdef D991_QEMU_BOARD
        d991_qemu_diagnostics_t diagnostics;
        qemu_diagnostics_snapshot(&diagnostics);
        d991_qemu_publish(&ui, false, false, false, &diagnostics);
#endif
        (void)stm32_board_set_sysclk(STM32_BOARD_QUIET_CORE_MHZ);
        stm32_board_delay_ms(d991_shutdown_animation_delay_ms(step));
    }
}

static void shutdown(void)
{
#ifndef D991_QEMU_BOARD
    /* Keep the HAL tick for saving and panel sleep, with no further key scans. */
    uint32_t irq = d991_sched_enter_critical();
    d991_sched_set_input(NULL, NULL);
    d991_sched_exit_critical(irq);
    keypad.bus.release_rows(keypad.bus.context);
#endif
    if (extension_active) finish_extension(false);
    play_power_off_animation();
    if (storage_available) {
        calc_storage_status_t save_status;
        (void)stm32_board_set_sysclk(configured_frequency(D991_CLOCK_IDLE));
        /* CW clears user, matrix and vector memories when powered off. */
        calculator_controller_clear_power_cycle_memories(&controller);
        save_status = calculator_storage_save_with_functions(&storage,
            &controller.engine, &controller.functions[0][0]);
        if (save_status == CALC_STORAGE_ERROR_IO) {
            storage_available = false;
        }
    }
    storage_save_pending = false;
    d991_memory_pool_reset(&memory_pool);
    if (psram.bus.select != NULL) {
        d991_psram_quiesce(&psram);
    }
    stm32_board_psram_release();
    (void)stm32_board_set_sysclk(STM32_BOARD_QUIET_CORE_MHZ);
    (void)d991_lcd_enter_sleep(&lcd);
#ifdef D991_QEMU_BOARD
    d991_qemu_diagnostics_t diagnostics;
    qemu_diagnostics_snapshot(&diagnostics);
    d991_qemu_publish(&ui, true, false, true, &diagnostics);
#endif
    stm32_board_enter_standby();
}

static bool input_iteration(void *context)
{
    (void)context;
    /* SysTick 中断体:只产出事件到输入环,界面状态由 Legacy 消费。中断里
     * 不需要(也不能)再关中断,这里没有临界区。 */
    d991_keypad_scan(&keypad, keypad_event, NULL);
    if (direction_repeat.active) {
        d991_keypad_repeat_poll(&direction_repeat, stm32_board_millis(),
                                direction_repeat_event, NULL);
    }
#ifdef D991_QEMU_BOARD
    if (d991_qemu_display_pending()) return true;
#endif
    return d991_input_queue_count(&input_queue) != 0u;
}
static void display_iteration(void *context)
{
    (void)context;
    if (redraw && !extension_active) {
        uint32_t activity = clock_activity_ms;
        (void)apply_clock_mode(D991_CLOCK_IDLE);
        render();
        /* Cursor blinking needs a fast transfer, not a new typing lease. */
        clock_activity_ms = activity;
    }
#ifdef D991_QEMU_BOARD
    d991_qemu_diagnostics_t diagnostics;
    qemu_diagnostics_snapshot(&diagnostics);
    d991_qemu_publish(&ui, power_off, extension_active,
                     !startup_checks_pending && d991_input_queue_count(&input_queue) == 0u,
                     &diagnostics);
#endif
}
static void storage_iteration(void *context)
{
    (void)context;
    /* Write only at the scheduled deadline. */
    if (extension_active || !storage_save_pending ||
        (int32_t)(stm32_board_millis() - storage_save_time) < 0) return;
    flush_storage_save();
}

static void legacy_loop_iteration(void *context)
{
    (void)context;
    {
        d991_native_input_event_t event;
        /* Keep press transitions visually distinct: one event per cycle, so
         * the render step sees every intermediate cursor state instead of
         * only the final one. */
        if (!startup_checks_pending && d991_input_queue_pop(&input_queue, &event)) {
            uint32_t latency_ms = stm32_board_millis() - event.timestamp_ms;
            if (latency_ms > d991_debug_input_event_latency_max_ms) {
                d991_debug_input_event_latency_max_ms = latency_ms;
            }
            handle_keypad_event((uint8_t)(event.code >> 16u),
                                (uint8_t)(event.code >> 8u),
                                (event.code & 1u) != 0u);
        }
    }
    if (!startup_checks_pending &&
        (uint32_t)(stm32_board_millis() - last_key_activity_ms) >= auto_power_off_ms &&
        d991_input_queue_count(&input_queue) == 0u) {
        (void)apply_clock_mode(D991_CLOCK_IDLE);
        power_off = true;
    }
    if (power_off) shutdown();
    if (pending_builtin_native && !extension_active) {
        pending_builtin_native = false;
        flush_storage_save();
        start_builtin_native_extension();
    }
    process_extension();
    if (!extension_active &&
        (controller.solve_job_active || controller.calculus_job_active)) {
        bool completed;
        completed = calculator_controller_poll(&controller);
        if (completed) {
            (void)apply_clock_mode(D991_CLOCK_IDLE);
            if (controller.scalar_result_valid)
                schedule_storage_save(CALCULATOR_UI_ACTION_EVALUATE);
            redraw = true;
        }
    }
    if ((uint32_t)(stm32_board_millis() - memory_pool_stats_sample_ms) >= 100u) {
        memory_pool_stats_sample_ms = stm32_board_millis();
        sample_memory_pool_stats();
    }
    if (cursor_wake_pending) {
        cursor_wake_pending = false;
        cursor_time = stm32_board_millis();
    }
    if (frame_has_blinking_caret && !extension_active &&
        (uint32_t)(stm32_board_millis() - cursor_time) >= 500u) {
        cursor_time += 500u;
        calculator_ui_set_cursor_visible(&ui, !ui.cursor_visible);
        redraw = true;
    }
    if (startup_checks_pending && !extension_active &&
        (int32_t)(stm32_board_millis() - startup_checks_due) >= 0) {
        process_startup_stage();
        startup_checks_due = stm32_board_millis() + 1u;
    }
    /* 主循环交给 Rust 的 d991_sched_run():它按节拍调度各步,并在无事可做
     * 时统一 WFI,因此这里不再需要 idle/delay。 */
    if (!startup_checks_pending && !clock_quiet) settle_work_clock();
}

static uint32_t idle_before(uint32_t now, uint32_t deadline, uint32_t limit)
{
    int32_t remaining = (int32_t)(deadline - now);
    if (remaining <= 0) return 0u;
    return (uint32_t)remaining < limit ? (uint32_t)remaining : limit;
}

static uint32_t foreground_idle_delay(uint32_t now)
{
    if (!clock_quiet || redraw || startup_checks_pending ||
        pending_builtin_native || d991_input_queue_count(&input_queue) != 0u) return 0u;
#ifdef D991_QEMU_BOARD
    if (d991_qemu_display_pending()) return 0u;
#endif
    uint32_t delay = idle_before(now, memory_pool_stats_sample_ms + 100u, 100u);
    delay = idle_before(now, last_key_activity_ms + auto_power_off_ms, delay);
    if (storage_save_pending && !extension_active)
        delay = idle_before(now, storage_save_time, delay);
    if (frame_has_blinking_caret && !extension_active)
        delay = idle_before(now, cursor_time + 500u, delay);
    return delay;
}

int main(void)
{
    d991_lcd_bus_t lcd_bus;
    d991_keypad_bus_t keypad_bus;

    /* 第一件事:把未使用的主栈填成图案。之后无论启动阶段还是主循环,
     * 用掉多少栈都能在 d991_sched_get_diagnostics() 里读出来。 */
    d991_sched_stack_guard_init();
    stm32_board_init();
    d991_control_set_work_hook(control_work_clock);
    /* Set the saved contrast during LCD power-up so the first visible frame
     * does not need a second contrast change. */
    stm32_board_lcd_bus(&lcd_bus);
    if (d991_lcd_create(&lcd, &lcd_bus) != D991_LCD_OK) {
        stm32_board_enter_standby();
    }
    /* Present the first calculator frame at the board's boot clock, before
     * starting keypad, scheduler and deferred startup services. */
    font_provider = calculator_ui_builtin_zh_font();
    calculator_ui_init(&ui);
    register_builtin_extensions();
    calculator_controller_init(&controller, &ui);
    bool restored = restore_boot_settings();
    frame_has_blinking_caret = calculator_ui_render_with_font(&lcd, &ui, font_provider);
    if (d991_lcd_init_at_contrast(&lcd, ui.contrast) == D991_LCD_OK) {
        d991_debug_boot_first_frame_ms = stm32_board_millis();
        if (restored)
            d991_debug_boot_restored_contrast_ms = d991_debug_boot_first_frame_ms;
    }

    stm32_board_keypad_bus(&keypad_bus);
    if (!d991_keypad_create(&keypad, &keypad_bus)) {
        (void)d991_lcd_enter_sleep(&lcd);
        stm32_board_enter_standby();
    }
    d991_keypad_repeat_init(&direction_repeat);
    d991_input_queue_init(&input_queue);
    cursor_time = stm32_board_millis();
    last_key_activity_ms = cursor_time;
    /* Everything not needed by screen/keypad/input/display runs one short
     * stage at a time on Legacy via process_startup_stage(): memory pool,
     * PSRAM, native adapter and the restored clock. */
    startup_checks_pending = true;
    startup_checks_due = cursor_time + 1u;
    startup_stage = STARTUP_STAGE_PSRAM;
    d991_debug_startup_stage = (uint32_t)startup_stage;
    d991_debug_startup_stage_count = 0u;

    d991_sched_set_input(input_iteration, NULL);
    d991_sched_set_display(display_iteration, NULL);
    d991_sched_set_storage(storage_iteration, NULL);
    d991_sched_set_legacy(legacy_loop_iteration, NULL);
    d991_sched_set_idle_delay(foreground_idle_delay);
    d991_sched_run();
}
