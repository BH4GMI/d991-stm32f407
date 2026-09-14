cmake_minimum_required(VERSION 3.20)
project(D991_QEMU C ASM)

message(WARNING
    "D991 QEMU firmware is a legacy shared-core harness and is not synchronized "
    "with the current STM32F407 main.c/HAL/TF/keypad path. Do not use it as a "
    "flash preflight or as evidence of real hardware behavior.")

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(ROOT ${CMAKE_CURRENT_SOURCE_DIR}/../../..)
set(F407 ${ROOT}/keil_project)

add_executable(D991_QEMU
    qemu_firmware.c
    qemu_console.c
    qemu_semihost.c
    qemu_interrupts.c
    ${F407}/Drivers/CMSIS/Device/ST/STM32F4xx/Source/Templates/gcc/startup_stm32f407xx.s
    ${F407}/Drivers/CMSIS/Device/ST/STM32F4xx/Source/Templates/system_stm32f4xx.c
    ${ROOT}/driver/d991_lcd.c
    ${ROOT}/driver/calculator_ui.c
    ${ROOT}/driver/calculator_engine.c
    ${ROOT}/driver/calculator_storage.c
    ${ROOT}/driver/d991_program_package.c
    ${ROOT}/driver/d991_program_registry.c
    ${ROOT}/driver/d991_program_vm.c
    ${ROOT}/driver/d991_program_runtime.c
    ${ROOT}/driver/calculator_controller.c
    ${ROOT}/driver/calculator_ui_font.c
    ${ROOT}/driver/calculator_ui_latin_font.c
    ${ROOT}/driver/calculator_ui_latin12_font.c
    ${ROOT}/driver/calculator_ui_text_engine.c
    ${ROOT}/driver/calculator_ui_math_layout.c
    ${ROOT}/driver/calculator_ui_latex.c
    ${ROOT}/driver/calculator_ui_document_view.c
    ${ROOT}/driver/calculator_ui_render.c
    ${ROOT}/driver/calculator_ui_zh_font.c
    ${ROOT}/driver/calculator_formula.c
    ${ROOT}/driver/third_party/stm32_fonts/font8.c
    ${ROOT}/third_party/FreeRTOS-Kernel/list.c
    ${ROOT}/third_party/FreeRTOS-Kernel/queue.c
    ${ROOT}/third_party/FreeRTOS-Kernel/tasks.c
    ${ROOT}/third_party/FreeRTOS-Kernel/portable/GCC/ARM_CM4F/port.c
)

target_include_directories(D991_QEMU PRIVATE
    .
    ${F407}/Drivers/CMSIS/Core/Include
    ${F407}/Drivers/CMSIS/Device/ST/STM32F4xx/Include
    ${ROOT}/driver
    ${ROOT}/driver/third_party/stm32_fonts
    ${ROOT}/third_party/FreeRTOS-Kernel/include
    ${ROOT}/third_party/FreeRTOS-Kernel/portable/GCC/ARM_CM4F
)
target_compile_definitions(D991_QEMU PRIVATE STM32F407xx D991_QEMU=1)
target_compile_options(D991_QEMU PRIVATE
    -mcpu=cortex-m4 -mthumb -mfpu=fpv4-sp-d16 -mfloat-abi=hard
    -ffunction-sections -fdata-sections -fno-common -Os -Wall -Wextra -Werror
)
target_link_options(D991_QEMU PRIVATE
    -mcpu=cortex-m4 -mthumb -mfpu=fpv4-sp-d16 -mfloat-abi=hard
    -T${CMAKE_CURRENT_SOURCE_DIR}/STM32F407VGTx_FLASH.ld
    -Wl,--gc-sections -Wl,-Map=${CMAKE_CURRENT_BINARY_DIR}/D991_QEMU.map
    --specs=nano.specs --specs=nosys.specs
)
target_link_libraries(D991_QEMU PRIVATE m)
set_target_properties(D991_QEMU PROPERTIES SUFFIX ".elf")

find_program(ARM_OBJCOPY arm-none-eabi-objcopy REQUIRED)
find_program(ARM_SIZE arm-none-eabi-size REQUIRED)
add_custom_command(TARGET D991_QEMU POST_BUILD
    COMMAND ${ARM_OBJCOPY} -O binary $<TARGET_FILE:D991_QEMU> ${CMAKE_CURRENT_BINARY_DIR}/D991_QEMU.bin
    COMMAND ${ARM_SIZE} $<TARGET_FILE:D991_QEMU>
)
