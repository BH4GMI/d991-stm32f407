cmake_minimum_required(VERSION 3.20)
project(D991_F407 C ASM)

option(D991_QEMU_BOARD "Build the current firmware with the QEMU board backend" OFF)

set(D991_BOARD_SOURCE Core/Src/stm32_board.c)
set(D991_IRQ_SOURCE Core/Src/stm32f4xx_it.c)
set(D991_LINKER_SCRIPT "${CMAKE_CURRENT_SOURCE_DIR}/STM32F407VGTx_FLASH.ld")
if(D991_QEMU_BOARD)
    set(D991_QEMU_PLATFORM "${CMAKE_CURRENT_SOURCE_DIR}/../pc_simulator/qemu")
    set(D991_BOARD_SOURCE "${D991_QEMU_PLATFORM}/qemu_board.c")
    set(D991_IRQ_SOURCE "${D991_QEMU_PLATFORM}/firmware/qemu_interrupts.c")
    # MPS2 supplies enough RAM for the F407 application's CCM reservation.
    # The QEMU STM32F405 model has only 128 KiB of writable SRAM.
    file(READ "${D991_LINKER_SCRIPT}" D991_QEMU_LINKER)
    string(REPLACE "0x10000000" "0x20028000" D991_QEMU_LINKER "${D991_QEMU_LINKER}")
    string(REPLACE "LENGTH = 128K" "LENGTH = 160K" D991_QEMU_LINKER "${D991_QEMU_LINKER}")
    string(REPLACE "0x0800" "0x0000" D991_QEMU_LINKER "${D991_QEMU_LINKER}")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${D991_LINKER_SCRIPT}")
    set(D991_LINKER_SCRIPT "${CMAKE_CURRENT_BINARY_DIR}/D991_QEMU.ld")
    file(GENERATE OUTPUT "${D991_LINKER_SCRIPT}" CONTENT "${D991_QEMU_LINKER}")
endif()

# --- Rust 静态库(d991-ffi)-------------------------------------------------
# 固件的可移植核心层(engine/storage/vm/ui)由 Rust 实现,经 C ABI 静态库链入。
find_program(CARGO_EXECUTABLE
    NAMES cargo cargo.exe
    HINTS "$ENV{USERPROFILE}/.cargo/bin" ENV PATH
    DOC "Path to the cargo executable"
    REQUIRED)

set(D991_RUST_WORKSPACE "${CMAKE_CURRENT_SOURCE_DIR}/../rust")
set(D991_RUST_TARGET_DIR "${D991_RUST_WORKSPACE}/target")
set(D991_RUST_ARM_LIB "${D991_RUST_TARGET_DIR}/thumbv7em-none-eabihf/release/libd991_ffi.a")
file(GLOB_RECURSE D991_RUST_SOURCES CONFIGURE_DEPENDS
    "${D991_RUST_WORKSPACE}/Cargo.toml"
    "${D991_RUST_WORKSPACE}/crates/*/Cargo.toml"
    "${D991_RUST_WORKSPACE}/crates/*/src/*.rs"
    "${D991_RUST_WORKSPACE}/.cargo/config.toml")
add_custom_command(
    OUTPUT "${D991_RUST_ARM_LIB}"
    COMMAND ${CMAKE_COMMAND} -E env "CARGO_TARGET_DIR=${D991_RUST_TARGET_DIR}"
            "${CARGO_EXECUTABLE}" build
            --manifest-path "${D991_RUST_WORKSPACE}/Cargo.toml"
            --package d991-ffi --target thumbv7em-none-eabihf --release
            --features control-trim
    DEPENDS ${D991_RUST_SOURCES}
    WORKING_DIRECTORY "${D991_RUST_WORKSPACE}"
    COMMENT "Building Rust d991-ffi static library (thumbv7em-none-eabihf)")
add_custom_target(d991_rust_ffi_arm DEPENDS "${D991_RUST_ARM_LIB}")

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

set(D991_COMMON_INCLUDES
    Core/Inc
    Drivers/CMSIS/Core/Include
    Drivers/CMSIS/Device/ST/STM32F4xx/Include
    Drivers/STM32F4xx_HAL_Driver/Inc
    ../driver
)

set(D991_COMMON_COMPILE_OPTIONS
    -mcpu=cortex-m4 -mthumb -mfpu=fpv4-sp-d16 -mfloat-abi=hard
    -ffunction-sections -fdata-sections -fno-common
    $<$<COMPILE_LANGUAGE:C>:-O3>
)

function(d991_configure_firmware target map_name)
    target_include_directories(${target} PRIVATE ${D991_COMMON_INCLUDES})
    target_compile_definitions(${target} PRIVATE USE_HAL_DRIVER STM32F407xx)
    target_compile_options(${target} PRIVATE ${D991_COMMON_COMPILE_OPTIONS})
    target_link_options(${target} PRIVATE
        -mcpu=cortex-m4 -mthumb -mfpu=fpv4-sp-d16 -mfloat-abi=hard
        -T${D991_LINKER_SCRIPT}
        -Wl,--gc-sections
        -Wl,-Map=${CMAKE_CURRENT_BINARY_DIR}/${map_name}.map
        --specs=nano.specs --specs=nosys.specs
    )
    set_property(TARGET ${target} APPEND PROPERTY LINK_DEPENDS "${D991_LINKER_SCRIPT}")
    set_target_properties(${target} PROPERTIES SUFFIX ".elf")
endfunction()

add_executable(D991_F407
    Core/Src/main.c
    ${D991_BOARD_SOURCE}
    ${D991_IRQ_SOURCE}
    Core/Src/stm32f4xx_hal_msp.c
    Core/Src/stm32_syscalls.c
    Drivers/CMSIS/Device/ST/STM32F4xx/Source/Templates/gcc/startup_stm32f407xx.s
    Drivers/CMSIS/Device/ST/STM32F4xx/Source/Templates/system_stm32f4xx.c
    ../driver/d991_lcd.c
    ../driver/d991_lcd_stm32f407_hal.c
    ../driver/d991_shutdown_animation.c
    ../driver/d991_keypad_stm32f407_hal.c
    ../driver/d991_psram.c
    ../driver/d991_native_task.c
    ../driver/d991_native_lcd_adapter.c
    ../driver/d991_native_calculator_adapter.c
    ../driver/control_native/control_native.c
    ../driver/control_native/control_native_doc.c
    ../driver/control_native/control_native_course.c
    ../driver/calculator_formula.c
    ../driver/calculator_ui.c
    ../driver/calculator_controller.c
    ../driver/calculator_ui_font.c
    ../driver/calculator_ui_latin_font.c
    ../driver/calculator_ui_small_ascii_font.c
    ../driver/calculator_ui_text_engine.c
    ../driver/calculator_ui_view.c
    ../driver/calculator_ui_math_layout.c
    ../driver/calculator_ui_math_text.c
    ../driver/calculator_ui_latex.c
    ../driver/calculator_ui_document_view.c
    ../driver/calculator_ui_render.c
    ../driver/calculator_ui_zh_font.c
    ../driver/calculator_ui_zh9_font.c
    Drivers/STM32F4xx_HAL_Driver/Src/stm32f4xx_hal.c
    Drivers/STM32F4xx_HAL_Driver/Src/stm32f4xx_hal_cortex.c
    _cube_f4/Drivers/STM32F4xx_HAL_Driver/Src/stm32f4xx_hal_dma.c
    Drivers/STM32F4xx_HAL_Driver/Src/stm32f4xx_hal_flash.c
    Drivers/STM32F4xx_HAL_Driver/Src/stm32f4xx_hal_flash_ex.c
    Drivers/STM32F4xx_HAL_Driver/Src/stm32f4xx_hal_gpio.c
    Drivers/STM32F4xx_HAL_Driver/Src/stm32f4xx_hal_pwr.c
    Drivers/STM32F4xx_HAL_Driver/Src/stm32f4xx_hal_pwr_ex.c
    Drivers/STM32F4xx_HAL_Driver/Src/stm32f4xx_hal_rcc.c
    Drivers/STM32F4xx_HAL_Driver/Src/stm32f4xx_hal_rcc_ex.c
)

# Control-engineering native extension (linked into the firmware, runs from
# Flash).  Its headers (d991_native_api.h is resolved via ../driver) and the
# control_lib public header live under driver/control_native; the algorithms
# themselves are the Rust d991-control crate inside libd991_ffi.a.
target_include_directories(D991_F407 PRIVATE
    ../driver/control_native
    ../driver/control_native/include
)
# control_lib Mason capacities are trimmed to the embedded image to keep the
# per-instance context (~17.7 KiB) inside the SRAM pool.  The CLIB_MAX_*
# defines below MUST stay in sync with the embedded-trim feature of
# rust/crates/d991-control (enabled via --features control-trim above), or the
# C and Rust sides disagree on clib_mason_result_t's layout.
# -Os mirrors the source build (-Os), keeping the added Flash footprint small.
set_source_files_properties(
    ../driver/control_native/control_native.c
    ../driver/control_native/control_native_doc.c
    ../driver/control_native/control_native_course.c
    PROPERTIES COMPILE_DEFINITIONS
    "CLIB_MAX_PATHS=16;CLIB_MAX_LOOPS=16;CLIB_MAX_TERMS=32;CLIB_MAX_NODES=10;CLIB_MAX_EDGES=24"
    COMPILE_OPTIONS "-Os"
)
d991_configure_firmware(D991_F407 D991_F407)
if(D991_QEMU_BOARD)
    set_target_properties(D991_F407 PROPERTIES OUTPUT_NAME "D991_F407_QEMU")
    target_compile_definitions(D991_F407 PRIVATE D991_QEMU_BOARD=1)
    target_include_directories(D991_F407 PRIVATE
        "${D991_QEMU_PLATFORM}" "${D991_QEMU_PLATFORM}/firmware")
    target_sources(D991_F407 PRIVATE
        "${D991_QEMU_PLATFORM}/firmware/qemu_console.c"
        "${D991_QEMU_PLATFORM}/firmware/qemu_semihost.c")
endif()
add_dependencies(D991_F407 d991_rust_ffi_arm)
target_link_libraries(D991_F407 PRIVATE "${D991_RUST_ARM_LIB}")
target_link_libraries(D991_F407 PRIVATE m)
# Advanced pages format vectors, regressions, tables, and intervals with
# snprintf("%g"). nano.specs omits newlib's floating-point formatter unless
# this entry point is explicitly retained.
target_link_options(D991_F407 PRIVATE -u _printf_float)
set_target_properties(D991_F407 PROPERTIES SUFFIX ".elf")

find_program(ARM_OBJCOPY arm-none-eabi-objcopy REQUIRED)
find_program(ARM_SIZE arm-none-eabi-size REQUIRED)
if(D991_QEMU_BOARD)
    add_custom_command(TARGET D991_F407 POST_BUILD
        COMMAND ${ARM_SIZE} $<TARGET_FILE:D991_F407>)
else()
add_custom_command(TARGET D991_F407 POST_BUILD
    COMMAND ${ARM_OBJCOPY} -O ihex $<TARGET_FILE:D991_F407> ${CMAKE_CURRENT_BINARY_DIR}/D991_F407.hex
    COMMAND ${ARM_OBJCOPY} -O binary $<TARGET_FILE:D991_F407> ${CMAKE_CURRENT_BINARY_DIR}/D991_F407.bin
    COMMAND ${ARM_SIZE} $<TARGET_FILE:D991_F407>
)
endif()

add_executable(D991_LCD_TEST
    Core/Src/main_lcd_test.c
    Core/Src/stm32f4xx_it_lcd_test.c
    Core/Src/stm32f4xx_hal_msp.c
    Drivers/CMSIS/Device/ST/STM32F4xx/Source/Templates/gcc/startup_stm32f407xx.s
    Drivers/CMSIS/Device/ST/STM32F4xx/Source/Templates/system_stm32f4xx.c
    ../driver/d991_lcd.c
    ../driver/d991_lcd_stm32f407_hal.c
    Drivers/STM32F4xx_HAL_Driver/Src/stm32f4xx_hal.c
    Drivers/STM32F4xx_HAL_Driver/Src/stm32f4xx_hal_cortex.c
    Drivers/STM32F4xx_HAL_Driver/Src/stm32f4xx_hal_flash.c
    Drivers/STM32F4xx_HAL_Driver/Src/stm32f4xx_hal_flash_ex.c
    Drivers/STM32F4xx_HAL_Driver/Src/stm32f4xx_hal_gpio.c
    Drivers/STM32F4xx_HAL_Driver/Src/stm32f4xx_hal_pwr.c
    Drivers/STM32F4xx_HAL_Driver/Src/stm32f4xx_hal_pwr_ex.c
    Drivers/STM32F4xx_HAL_Driver/Src/stm32f4xx_hal_rcc.c
    Drivers/STM32F4xx_HAL_Driver/Src/stm32f4xx_hal_rcc_ex.c
)
d991_configure_firmware(D991_LCD_TEST D991_LCD_TEST)
target_link_libraries(D991_LCD_TEST PRIVATE m)
add_custom_command(TARGET D991_LCD_TEST POST_BUILD
    COMMAND ${ARM_OBJCOPY} -O ihex $<TARGET_FILE:D991_LCD_TEST> ${CMAKE_CURRENT_BINARY_DIR}/D991_LCD_TEST.hex
    COMMAND ${ARM_OBJCOPY} -O binary $<TARGET_FILE:D991_LCD_TEST> ${CMAKE_CURRENT_BINARY_DIR}/D991_LCD_TEST.bin
    COMMAND ${ARM_SIZE} $<TARGET_FILE:D991_LCD_TEST>
)

add_executable(D991_LCD_IO_TOGGLE
    Core/Src/main_lcd_io_toggle_test.c
    Core/Src/stm32f4xx_it_lcd_test.c
    Core/Src/stm32f4xx_hal_msp.c
    Drivers/CMSIS/Device/ST/STM32F4xx/Source/Templates/gcc/startup_stm32f407xx.s
    Drivers/CMSIS/Device/ST/STM32F4xx/Source/Templates/system_stm32f4xx.c
    Drivers/STM32F4xx_HAL_Driver/Src/stm32f4xx_hal.c
    Drivers/STM32F4xx_HAL_Driver/Src/stm32f4xx_hal_cortex.c
    Drivers/STM32F4xx_HAL_Driver/Src/stm32f4xx_hal_flash.c
    Drivers/STM32F4xx_HAL_Driver/Src/stm32f4xx_hal_flash_ex.c
    Drivers/STM32F4xx_HAL_Driver/Src/stm32f4xx_hal_gpio.c
    Drivers/STM32F4xx_HAL_Driver/Src/stm32f4xx_hal_pwr.c
    Drivers/STM32F4xx_HAL_Driver/Src/stm32f4xx_hal_pwr_ex.c
    Drivers/STM32F4xx_HAL_Driver/Src/stm32f4xx_hal_rcc.c
    Drivers/STM32F4xx_HAL_Driver/Src/stm32f4xx_hal_rcc_ex.c
)
d991_configure_firmware(D991_LCD_IO_TOGGLE D991_LCD_IO_TOGGLE)
target_link_libraries(D991_LCD_IO_TOGGLE PRIVATE m)
add_custom_command(TARGET D991_LCD_IO_TOGGLE POST_BUILD
    COMMAND ${ARM_OBJCOPY} -O ihex $<TARGET_FILE:D991_LCD_IO_TOGGLE> ${CMAKE_CURRENT_BINARY_DIR}/D991_LCD_IO_TOGGLE.hex
    COMMAND ${ARM_OBJCOPY} -O binary $<TARGET_FILE:D991_LCD_IO_TOGGLE> ${CMAKE_CURRENT_BINARY_DIR}/D991_LCD_IO_TOGGLE.bin
    COMMAND ${ARM_SIZE} $<TARGET_FILE:D991_LCD_IO_TOGGLE>
)

add_executable(D991_CONTRAST_TEST
    Core/Src/main_contrast_test.c
    Core/Src/stm32f4xx_it_lcd_test.c
    Core/Src/stm32f4xx_hal_msp.c
    Drivers/CMSIS/Device/ST/STM32F4xx/Source/Templates/gcc/startup_stm32f407xx.s
    Drivers/CMSIS/Device/ST/STM32F4xx/Source/Templates/system_stm32f4xx.c
    ../driver/d991_lcd.c
    ../driver/d991_lcd_stm32f407_hal.c
    ../driver/d991_keypad_stm32f407_hal.c
    ../driver/third_party/stm32_fonts/font8.c
    Drivers/STM32F4xx_HAL_Driver/Src/stm32f4xx_hal.c
    Drivers/STM32F4xx_HAL_Driver/Src/stm32f4xx_hal_cortex.c
    Drivers/STM32F4xx_HAL_Driver/Src/stm32f4xx_hal_flash.c
    Drivers/STM32F4xx_HAL_Driver/Src/stm32f4xx_hal_flash_ex.c
    Drivers/STM32F4xx_HAL_Driver/Src/stm32f4xx_hal_gpio.c
    Drivers/STM32F4xx_HAL_Driver/Src/stm32f4xx_hal_pwr.c
    Drivers/STM32F4xx_HAL_Driver/Src/stm32f4xx_hal_pwr_ex.c
    Drivers/STM32F4xx_HAL_Driver/Src/stm32f4xx_hal_rcc.c
    Drivers/STM32F4xx_HAL_Driver/Src/stm32f4xx_hal_rcc_ex.c
)
d991_configure_firmware(D991_CONTRAST_TEST D991_CONTRAST_TEST)
target_include_directories(D991_CONTRAST_TEST PRIVATE ../driver/third_party/stm32_fonts)
target_link_libraries(D991_CONTRAST_TEST PRIVATE m)
# keypad 扫描逻辑已迁 Rust(d991_ui::keypad),与主固件一样链入 libd991_ffi.a。
add_dependencies(D991_CONTRAST_TEST d991_rust_ffi_arm)
target_link_libraries(D991_CONTRAST_TEST PRIVATE "${D991_RUST_ARM_LIB}")
add_custom_command(TARGET D991_CONTRAST_TEST POST_BUILD
    COMMAND ${ARM_OBJCOPY} -O ihex $<TARGET_FILE:D991_CONTRAST_TEST> ${CMAKE_CURRENT_BINARY_DIR}/D991_CONTRAST_TEST.hex
    COMMAND ${ARM_OBJCOPY} -O binary $<TARGET_FILE:D991_CONTRAST_TEST> ${CMAKE_CURRENT_BINARY_DIR}/D991_CONTRAST_TEST.bin
    COMMAND ${ARM_SIZE} $<TARGET_FILE:D991_CONTRAST_TEST>
)
