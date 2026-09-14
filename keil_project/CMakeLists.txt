cmake_minimum_required(VERSION 3.20)
project(D991_F407 C ASM)

option(D991_ENABLE_RTOS "Enable the FreeRTOS scheduler handoff" ON)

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
    target_compile_definitions(${target} PRIVATE USE_HAL_DRIVER STM32F407xx D991_ENABLE_RTOS=$<BOOL:${D991_ENABLE_RTOS}>)
    target_compile_options(${target} PRIVATE ${D991_COMMON_COMPILE_OPTIONS})
    target_link_options(${target} PRIVATE
        -mcpu=cortex-m4 -mthumb -mfpu=fpv4-sp-d16 -mfloat-abi=hard
        -T${CMAKE_CURRENT_SOURCE_DIR}/STM32F407VGTx_FLASH.ld
        -Wl,--gc-sections
        -Wl,-Map=${CMAKE_CURRENT_BINARY_DIR}/${map_name}.map
        --specs=nano.specs --specs=nosys.specs
    )
    set_target_properties(${target} PROPERTIES SUFFIX ".elf")
endfunction()

add_executable(D991_F407
    Core/Src/main.c
    Core/Src/stm32_board.c
    Core/Src/stm32f4xx_it.c
    Core/Src/stm32f4xx_hal_msp.c
    Core/Src/calculator_storage_tf.c
    Core/Src/d991_frequency_config.c
    Core/Src/d991_program_loader.c
    Core/Src/d991_native_loader.c
    Core/Src/d991_rtos.c
    Core/Src/d991_tf_font.c
    Core/Src/d991_tf_format.c
    Core/Src/d991_swd_bridge.c
    Core/Src/fatfs_diskio.c
    Core/Src/stm32_syscalls.c
    Drivers/CMSIS/Device/ST/STM32F4xx/Source/Templates/gcc/startup_stm32f407xx.s
    Drivers/CMSIS/Device/ST/STM32F4xx/Source/Templates/system_stm32f4xx.c
    ../driver/d991_lcd.c
    ../driver/d991_lcd_stm32f407_hal.c
    ../driver/d991_keypad.c
    ../driver/d991_keypad_stm32f407_hal.c
    ../driver/d991_sd_spi.c
    ../driver/d991_psram.c
    ../driver/d991_native_task.c
    ../driver/d991_native_lcd_adapter.c
    ../driver/d991_native_calculator_adapter.c
    ../driver/doom_nano/doom_nano.c
    ../driver/doom_nano/doom_nano_data.c
    ../third_party/FreeRTOS-Kernel/tasks.c
    ../third_party/FreeRTOS-Kernel/queue.c
    ../third_party/FreeRTOS-Kernel/list.c
    ../third_party/FreeRTOS-Kernel/portable/GCC/ARM_CM4F/port.c
    ../driver/d991_extension_service.c
    ../driver/d991_extension_vm.c
    ../driver/calculator_formula.c
    ../driver/calculator_ui.c
    ../driver/calculator_controller.c
    ../driver/calculator_storage_24cxx.c
    ../driver/calculator_ui_font.c
    ../driver/calculator_ui_latin_font.c
    ../driver/calculator_ui_latin12_font.c
    ../driver/calculator_ui_large_ascii_font.c
    ../driver/calculator_ui_small_ascii_font.c
    ../driver/calculator_ui_text_engine.c
    ../driver/calculator_ui_math_layout.c
    ../driver/calculator_ui_latex.c
    ../driver/calculator_ui_document_view.c
    ../driver/calculator_ui_render.c
    ../driver/calculator_ui_zh_font.c
    Drivers/STM32F4xx_HAL_Driver/Src/stm32f4xx_hal.c
    Drivers/STM32F4xx_HAL_Driver/Src/stm32f4xx_hal_cortex.c
    _cube_f4/Drivers/STM32F4xx_HAL_Driver/Src/stm32f4xx_hal_dma.c
    Drivers/STM32F4xx_HAL_Driver/Src/stm32f4xx_hal_flash.c
    Drivers/STM32F4xx_HAL_Driver/Src/stm32f4xx_hal_flash_ex.c
    Drivers/STM32F4xx_HAL_Driver/Src/stm32f4xx_hal_gpio.c
    _cube_f4/Drivers/STM32F4xx_HAL_Driver/Src/stm32f4xx_hal_spi.c
    _cube_f4/Drivers/STM32F4xx_HAL_Driver/Src/stm32f4xx_hal_uart.c
    Drivers/STM32F4xx_HAL_Driver/Src/stm32f4xx_hal_pwr.c
    Drivers/STM32F4xx_HAL_Driver/Src/stm32f4xx_hal_pwr_ex.c
    Drivers/STM32F4xx_HAL_Driver/Src/stm32f4xx_hal_rcc.c
    Drivers/STM32F4xx_HAL_Driver/Src/stm32f4xx_hal_rcc_ex.c
    ../third_party/stm32cube_f4/Middlewares/Third_Party/FatFs/src/ff.c
    ../third_party/stm32cube_f4/Middlewares/Third_Party/FatFs/src/option/ccsbcs.c
)

target_include_directories(D991_F407 PRIVATE
    ../third_party/stm32cube_f4/Middlewares/Third_Party/FatFs/src
    ../third_party/FreeRTOS-Kernel/include
    ../third_party/FreeRTOS-Kernel/portable/GCC/ARM_CM4F
)
d991_configure_firmware(D991_F407 D991_F407)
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
add_custom_command(TARGET D991_F407 POST_BUILD
    COMMAND ${ARM_OBJCOPY} -O ihex $<TARGET_FILE:D991_F407> ${CMAKE_CURRENT_BINARY_DIR}/D991_F407.hex
    COMMAND ${ARM_OBJCOPY} -O binary $<TARGET_FILE:D991_F407> ${CMAKE_CURRENT_BINARY_DIR}/D991_F407.bin
    COMMAND ${ARM_SIZE} $<TARGET_FILE:D991_F407>
)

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
    ../driver/d991_keypad.c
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
add_custom_command(TARGET D991_CONTRAST_TEST POST_BUILD
    COMMAND ${ARM_OBJCOPY} -O ihex $<TARGET_FILE:D991_CONTRAST_TEST> ${CMAKE_CURRENT_BINARY_DIR}/D991_CONTRAST_TEST.hex
    COMMAND ${ARM_OBJCOPY} -O binary $<TARGET_FILE:D991_CONTRAST_TEST> ${CMAKE_CURRENT_BINARY_DIR}/D991_CONTRAST_TEST.bin
    COMMAND ${ARM_SIZE} $<TARGET_FILE:D991_CONTRAST_TEST>
)
