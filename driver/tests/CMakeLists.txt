cmake_minimum_required(VERSION 3.16)
project(d991_lcd_tests C)

enable_testing()

# Pin Debug BEFORE project(): guarantees asserts stay enabled (a Release
# config would inject -DNDEBUG and silently neuter the assert()-based
# suites) and keeps the build unoptimized like it has always run.
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Debug CACHE STRING "Build type" FORCE)
endif()

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

# --- Rust 静态库(主机版)---------------------------------------------------
# calculator_engine / calculator_storage / d991_program_* / d991_memory_pool /
# d991_basic_ime / d991_system_keys / d991_input_queue / d991_native_package /
# d991_native_runtime 可移植层的 Rust 实现
# 以 libd991_ffi.a 提供给全部主机测试;被替换的 .c 不再直接编译。
# libd991_ffi.a 的 memory_pool 模块经 extern "C" 调用 PSRAM 后端
# (driver/d991_psram.c,仍为 C 实现),因此每个链接 Rust 库的目标都统一
# 补上该源文件;拉取到含 memory_pool 的 d991_vm 归档成员时不会产生未定义符号。
find_program(CARGO_EXECUTABLE
    NAMES cargo cargo.exe
    HINTS "$ENV{USERPROFILE}/.cargo/bin" ENV PATH
    DOC "Path to the cargo executable"
    REQUIRED)

set(D991_RUST_WORKSPACE "${CMAKE_CURRENT_SOURCE_DIR}/../../rust")
set(D991_RUST_TARGET_DIR "${D991_RUST_WORKSPACE}/target")
set(D991_RUST_HOST_LIB "${D991_RUST_TARGET_DIR}/release/libd991_ffi.a")
file(GLOB_RECURSE D991_RUST_SOURCES CONFIGURE_DEPENDS
    "${D991_RUST_WORKSPACE}/Cargo.toml"
    "${D991_RUST_WORKSPACE}/crates/*/Cargo.toml"
    "${D991_RUST_WORKSPACE}/crates/*/src/*.rs")
add_custom_command(
    OUTPUT "${D991_RUST_HOST_LIB}"
    COMMAND ${CMAKE_COMMAND} -E env "CARGO_TARGET_DIR=${D991_RUST_TARGET_DIR}"
            "${CARGO_EXECUTABLE}" build
            --manifest-path "${D991_RUST_WORKSPACE}/Cargo.toml"
            --package d991-ffi --release
    DEPENDS ${D991_RUST_SOURCES}
    WORKING_DIRECTORY "${D991_RUST_WORKSPACE}"
    COMMENT "Building Rust d991-ffi static library (host)")
add_custom_target(d991_rust_ffi_host DEPENDS "${D991_RUST_HOST_LIB}")

function(d991_link_rust target)
    add_dependencies(${target} d991_rust_ffi_host)
    target_sources(${target} PRIVATE ../d991_psram.c)
    # Link libm after the static archive: GNU ld resolves left to right, so
    # symbols the Rust core needs (sin/cos/pow/...) must be offered after it.
    if(NOT MSVC)
        target_link_libraries(${target} PRIVATE "${D991_RUST_HOST_LIB}" m)
    else()
        target_link_libraries(${target} PRIVATE "${D991_RUST_HOST_LIB}")
    endif()
endfunction()

add_executable(d991_lcd_tests
    test_d991_lcd.c
    ../d991_lcd.c
    ../d991_keypad.c
    ../calculator_ui.c
    ../calculator_storage_24cxx.c
    ../calculator_controller.c
    ../calculator_ui_font.c
    ../calculator_ui_latin_font.c
    ../calculator_ui_latin12_font.c
    ../calculator_ui_large_ascii_font.c
    ../calculator_ui_small_ascii_font.c
    ../calculator_ui_text_engine.c
    ../calculator_formula.c
    ../calculator_ui_math_layout.c
    ../calculator_ui_latex.c
    ../calculator_ui_document_view.c
    ../calculator_ui_render.c
    ../calculator_ui_zh_font.c
    ../third_party/stm32_fonts/font8.c
)

target_include_directories(d991_lcd_tests PRIVATE
    ..
    ../third_party/stm32_fonts
)

target_compile_options(d991_lcd_tests PRIVATE -Wall -Wextra -Werror -pedantic)
if(NOT MSVC)
    target_link_libraries(d991_lcd_tests PRIVATE m)
endif()
d991_link_rust(d991_lcd_tests)

add_test(NAME d991_lcd_tests COMMAND d991_lcd_tests)

add_executable(calculator_engine_tests
    test_calculator_engine.c
    ../calculator_storage_24cxx.c
)
target_include_directories(calculator_engine_tests PRIVATE ..)
target_compile_options(calculator_engine_tests PRIVATE -Wall -Wextra -Werror -pedantic)
if(NOT MSVC)
    target_link_libraries(calculator_engine_tests PRIVATE m)
endif()
d991_link_rust(calculator_engine_tests)
add_test(NAME calculator_engine_tests COMMAND calculator_engine_tests)

add_executable(abi_layout_tests
    test_abi_layout.c
)
target_include_directories(abi_layout_tests PRIVATE ..)
target_compile_options(abi_layout_tests PRIVATE -Wall -Wextra -Werror -pedantic)
d991_link_rust(abi_layout_tests)
add_test(NAME abi_layout_tests COMMAND abi_layout_tests)

add_executable(doom_nano_tests
    test_doom_nano.c
    ../doom_nano/doom_nano.c
    ../doom_nano/doom_nano_data.c
)
target_include_directories(doom_nano_tests PRIVATE ..)
target_compile_options(doom_nano_tests PRIVATE -Wall -Wextra -Werror -pedantic)
target_link_libraries(doom_nano_tests PRIVATE m)
add_test(NAME doom_nano_tests COMMAND doom_nano_tests)

add_executable(sd_spi_tests
    test_sd_spi.c
    ../d991_sd_spi.c
)
target_include_directories(sd_spi_tests PRIVATE ..)
target_compile_options(sd_spi_tests PRIVATE -Wall -Wextra -Werror -pedantic)
add_test(NAME sd_spi_tests COMMAND sd_spi_tests)

add_executable(gt21l16s2w_tests
    test_gt21l16s2w.c
    ../gt21l16s2w.c
    ../gt21l16s2w_font.c
    ../calculator_ui_font.c
)
target_include_directories(gt21l16s2w_tests PRIVATE ..)
target_compile_options(gt21l16s2w_tests PRIVATE -Wall -Wextra -Werror -pedantic)
add_test(NAME gt21l16s2w_tests COMMAND gt21l16s2w_tests)

add_executable(program_runtime_tests
    test_program_runtime.c
)
target_include_directories(program_runtime_tests PRIVATE ..)
target_compile_options(program_runtime_tests PRIVATE -Wall -Wextra -Werror -pedantic)
d991_link_rust(program_runtime_tests)
add_test(NAME program_runtime_tests COMMAND program_runtime_tests)

add_executable(program_registry_tests
    test_program_registry.c
)
target_include_directories(program_registry_tests PRIVATE ..)
target_compile_options(program_registry_tests PRIVATE -Wall -Wextra -Werror -pedantic)
d991_link_rust(program_registry_tests)
add_test(NAME program_registry_tests COMMAND program_registry_tests)

add_executable(native_package_tests
    test_native_package.c
)
target_include_directories(native_package_tests PRIVATE ..)
target_compile_options(native_package_tests PRIVATE -Wall -Wextra -Werror -pedantic)
d991_link_rust(native_package_tests)
add_test(NAME native_package_tests COMMAND native_package_tests)

add_executable(native_reloc_tests
    test_native_reloc.c
)
target_include_directories(native_reloc_tests PRIVATE ..)
target_compile_options(native_reloc_tests PRIVATE -Wall -Wextra -Werror -pedantic)
d991_link_rust(native_reloc_tests)
add_test(NAME native_reloc_tests COMMAND native_reloc_tests)

add_executable(basic_ime_tests
    test_basic_ime.c
)
target_include_directories(basic_ime_tests PRIVATE ..)
target_compile_options(basic_ime_tests PRIVATE -Wall -Wextra -Werror -pedantic)
d991_link_rust(basic_ime_tests)
add_test(NAME basic_ime_tests COMMAND basic_ime_tests)

add_executable(system_keys_tests
    test_system_keys.c
)
target_include_directories(system_keys_tests PRIVATE ..)
target_compile_options(system_keys_tests PRIVATE -Wall -Wextra -Werror -pedantic)
d991_link_rust(system_keys_tests)
add_test(NAME system_keys_tests COMMAND system_keys_tests)

add_executable(input_queue_tests
    test_input_queue.c
)
target_include_directories(input_queue_tests PRIVATE ..)
target_compile_options(input_queue_tests PRIVATE -Wall -Wextra -Werror -pedantic)
d991_link_rust(input_queue_tests)
add_test(NAME input_queue_tests COMMAND input_queue_tests)

add_executable(document_view_tests
    test_document_view.c
    ../calculator_ui_document_view.c
    ../d991_lcd.c
)
target_include_directories(document_view_tests PRIVATE ..)
target_compile_options(document_view_tests PRIVATE -Wall -Wextra -Werror -pedantic)
add_test(NAME document_view_tests COMMAND document_view_tests)

add_executable(latex_layout_tests
    test_latex_layout.c
    ../calculator_ui_latex.c
    ../calculator_ui_text_engine.c
    ../calculator_ui_font.c
    ../calculator_ui_latin_font.c
    ../calculator_ui_latin12_font.c
    ../calculator_ui_large_ascii_font.c
    ../calculator_ui_small_ascii_font.c
    ../calculator_ui_zh_font.c
    ../d991_lcd.c
)
target_include_directories(latex_layout_tests PRIVATE .. ../third_party/stm32_fonts)
target_compile_options(latex_layout_tests PRIVATE -Wall -Wextra -Werror -pedantic)
add_test(NAME latex_layout_tests COMMAND latex_layout_tests)

add_executable(memory_pool_tests
    test_memory_pool.c
)
target_include_directories(memory_pool_tests PRIVATE ..)
target_compile_options(memory_pool_tests PRIVATE -Wall -Wextra -Werror -pedantic)
d991_link_rust(memory_pool_tests)
add_test(NAME memory_pool_tests COMMAND memory_pool_tests)

add_executable(extension_service_tests
    test_extension_service.c
    ../d991_extension_service.c
    ../d991_extension_vm.c
)
target_include_directories(extension_service_tests PRIVATE ..)
target_compile_options(extension_service_tests PRIVATE -Wall -Wextra -Werror -pedantic)
d991_link_rust(extension_service_tests)
add_test(NAME extension_service_tests COMMAND extension_service_tests)

add_executable(vm_full_tests
    test_vm_full.c
)
target_include_directories(vm_full_tests PRIVATE ..)
target_compile_options(vm_full_tests PRIVATE -Wall -Wextra -Werror -pedantic)
d991_link_rust(vm_full_tests)
add_test(NAME vm_full_tests COMMAND vm_full_tests)

add_executable(advanced_apps_tests
    test_advanced_apps.c
    ../calculator_controller.c
    ../calculator_formula.c
    ../calculator_ui.c
    ../calculator_ui_render.c
    ../calculator_ui_font.c
    ../calculator_ui_latin_font.c
    ../calculator_ui_latin12_font.c
    ../calculator_ui_large_ascii_font.c
    ../calculator_ui_small_ascii_font.c
    ../calculator_ui_text_engine.c
    ../calculator_ui_zh_font.c
    ../d991_lcd.c
)
target_include_directories(advanced_apps_tests PRIVATE .. ../third_party/stm32_fonts)
target_compile_options(advanced_apps_tests PRIVATE -Wall -Wextra -Werror -pedantic)
if(NOT MSVC)
    target_link_libraries(advanced_apps_tests PRIVATE m)
endif()
d991_link_rust(advanced_apps_tests)
add_test(NAME advanced_apps_tests COMMAND advanced_apps_tests)

add_executable(render_ui_preview
    render_ui_preview.c
    bdf_font_provider.c
    ../d991_lcd.c
    ../calculator_ui.c
    ../calculator_ui_font.c
    ../calculator_ui_latin_font.c
    ../calculator_ui_latin12_font.c
    ../calculator_ui_large_ascii_font.c
    ../calculator_ui_small_ascii_font.c
    ../calculator_ui_text_engine.c
    ../calculator_formula.c
    ../calculator_ui_math_layout.c
    ../calculator_ui_latex.c
    ../calculator_ui_render.c
    ../calculator_ui_zh_font.c
    ../third_party/stm32_fonts/font8.c
)

add_executable(layout_validation_preview
    layout_validation_preview.c
    ../d991_lcd.c
    ../calculator_ui.c
    ../calculator_formula.c
    ../calculator_ui_font.c
    ../calculator_ui_latin_font.c
    ../calculator_ui_latin12_font.c
    ../calculator_ui_large_ascii_font.c
    ../calculator_ui_small_ascii_font.c
    ../calculator_ui_text_engine.c
    ../calculator_ui_render.c
    ../calculator_ui_zh_font.c
    ../third_party/stm32_fonts/font8.c
)
target_include_directories(layout_validation_preview PRIVATE .. ../third_party/stm32_fonts)
target_compile_options(layout_validation_preview PRIVATE -Wall -Wextra -Werror -pedantic)
if(NOT MSVC)
    target_link_libraries(layout_validation_preview PRIVATE m)
endif()
add_test(NAME layout_validation_preview
    COMMAND layout_validation_preview layout_validation_preview.bmp)

target_include_directories(render_ui_preview PRIVATE
    ..
    ../third_party/stm32_fonts
)

target_compile_options(render_ui_preview PRIVATE -Wall -Wextra -Werror -pedantic)

# Guard every test against an indefinite hang (the suite normally finishes
# in well under a second per test).
set_tests_properties(d991_lcd_tests calculator_engine_tests abi_layout_tests
    doom_nano_tests sd_spi_tests gt21l16s2w_tests program_runtime_tests
    program_registry_tests
    native_package_tests native_reloc_tests basic_ime_tests system_keys_tests
    input_queue_tests document_view_tests
    latex_layout_tests memory_pool_tests extension_service_tests vm_full_tests
    advanced_apps_tests layout_validation_preview
    PROPERTIES TIMEOUT 120)
