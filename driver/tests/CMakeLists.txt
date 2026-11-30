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
    # Resolve libm symbols referenced by the Rust archive on GNU linkers.
    if(NOT MSVC)
        target_link_libraries(${target} PRIVATE "${D991_RUST_HOST_LIB}" m)
    else()
        target_link_libraries(${target} PRIVATE "${D991_RUST_HOST_LIB}")
    endif()
endfunction()

add_executable(d991_lcd_tests
    test_d991_lcd.c
    ../d991_native_lcd_adapter.c
    ../d991_lcd.c
    ../calculator_ui.c
    ../calculator_controller.c
    ../calculator_ui_font.c
    ../calculator_ui_latin_font.c
    ../calculator_ui_small_ascii_font.c
    ../calculator_ui_text_engine.c
    ../calculator_ui_view.c
    ../calculator_formula.c
    ../calculator_ui_math_layout.c
    ../calculator_ui_math_text.c
    ../calculator_ui_latex.c
    ../calculator_ui_document_view.c
    ../calculator_ui_render.c
    ../calculator_ui_zh_font.c
    ../calculator_ui_zh9_font.c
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
)
target_include_directories(calculator_engine_tests PRIVATE ..)
target_compile_options(calculator_engine_tests PRIVATE -Wall -Wextra -Werror -pedantic)
if(NOT MSVC)
    target_link_libraries(calculator_engine_tests PRIVATE m)
endif()
d991_link_rust(calculator_engine_tests)
add_test(NAME calculator_engine_tests COMMAND calculator_engine_tests)

add_executable(d991_flash_storage_tests
    test_d991_flash_storage.c
)
target_include_directories(d991_flash_storage_tests PRIVATE ..)
target_compile_options(d991_flash_storage_tests PRIVATE -Wall -Wextra -Werror -pedantic)
if(NOT MSVC)
    target_link_libraries(d991_flash_storage_tests PRIVATE m)
endif()
d991_link_rust(d991_flash_storage_tests)
add_test(NAME d991_flash_storage_tests COMMAND d991_flash_storage_tests)

add_executable(abi_layout_tests
    test_abi_layout.c
)
target_include_directories(abi_layout_tests PRIVATE ..
    ../control_native/include)
target_compile_options(abi_layout_tests PRIVATE -Wall -Wextra -Werror -pedantic)
d991_link_rust(abi_layout_tests)
add_test(NAME abi_layout_tests COMMAND abi_layout_tests)

add_executable(gt21l16s2w_tests
    test_gt21l16s2w.c
    ../gt21l16s2w.c
    ../gt21l16s2w_font.c
    ../calculator_ui_font.c
)
target_include_directories(gt21l16s2w_tests PRIVATE ..)
target_compile_options(gt21l16s2w_tests PRIVATE -Wall -Wextra -Werror -pedantic)
add_test(NAME gt21l16s2w_tests COMMAND gt21l16s2w_tests)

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

add_executable(shutdown_animation_tests
    test_shutdown_animation.c
    ../d991_shutdown_animation.c
)
target_include_directories(shutdown_animation_tests PRIVATE ..)
target_compile_options(shutdown_animation_tests PRIVATE -Wall -Wextra -Werror -pedantic)
add_test(NAME shutdown_animation_tests COMMAND shutdown_animation_tests)

add_executable(document_view_tests
    test_document_view.c
    ../calculator_ui_document_view.c
    ../d991_lcd.c
)
target_include_directories(document_view_tests PRIVATE ..)
target_compile_options(document_view_tests PRIVATE -Wall -Wextra -Werror -pedantic)
d991_link_rust(document_view_tests)
add_test(NAME document_view_tests COMMAND document_view_tests)

add_executable(latex_layout_tests
    test_latex_layout.c
    ../calculator_ui_math_text.c
    ../calculator_ui_latex.c
    ../calculator_ui_text_engine.c
    ../calculator_ui_view.c
    ../calculator_ui_font.c
    ../calculator_ui_latin_font.c
    ../calculator_ui_small_ascii_font.c
    ../calculator_ui_zh_font.c
    ../calculator_ui_zh9_font.c
    ../d991_lcd.c
)
target_include_directories(latex_layout_tests PRIVATE .. ../third_party/stm32_fonts)
target_compile_options(latex_layout_tests PRIVATE -Wall -Wextra -Werror -pedantic)
# 排版引擎现在是 Rust:latex.c 只是转发,目标必须链上 libd991_ffi.a。
d991_link_rust(latex_layout_tests)
add_test(NAME latex_layout_tests COMMAND latex_layout_tests)

add_executable(memory_pool_tests
    test_memory_pool.c
)
target_include_directories(memory_pool_tests PRIVATE ..)
target_compile_options(memory_pool_tests PRIVATE -Wall -Wextra -Werror -pedantic)
d991_link_rust(memory_pool_tests)
add_test(NAME memory_pool_tests COMMAND memory_pool_tests)

# --- control_lib(Rust 实现)回归 ---------------------------------------------
# 152 例独立数值基线(与 VM 字节码同一套数字,1e-6 相对容差)+ 过程输出/
# 非法输入/容量边界单元测试,链接 libd991_ffi.a 中的 d991-control。
add_executable(control_baselines_tests
    test_control_baselines.c
)
target_include_directories(control_baselines_tests PRIVATE ../control_native/include)
target_compile_options(control_baselines_tests PRIVATE -Wall -Wextra -Werror -pedantic)
if(NOT MSVC)
    target_link_libraries(control_baselines_tests PRIVATE m)
endif()
d991_link_rust(control_baselines_tests)
add_test(NAME control_baselines_tests COMMAND control_baselines_tests)

add_executable(control_unit_tests
    test_control_unit.c
)
target_include_directories(control_unit_tests PRIVATE ../control_native/include)
target_compile_options(control_unit_tests PRIVATE -Wall -Wextra -Werror -pedantic)
if(NOT MSVC)
    target_link_libraries(control_unit_tests PRIVATE m)
endif()
d991_link_rust(control_unit_tests)
add_test(NAME control_unit_tests COMMAND control_unit_tests)

# 控制工程 UI 的主机目标共用同一组源文件:解答页的排版路径只有一份,
# Rust 对拍目标必须与产品目标链接完全相同的 C 基线。
set(D991_CONTROL_UI_SOURCES
    ../d991_native_lcd_adapter.c
    ../calculator_ui_math_text.c
    ../calculator_ui_latex.c
    ../control_native/control_native.c
    ../control_native/control_native_doc.c
    ../control_native/control_native_course.c
    ../calculator_ui_text_engine.c
    ../calculator_ui_view.c
    ../calculator_ui_font.c
    ../calculator_ui_latin_font.c
    ../calculator_ui_small_ascii_font.c
    ../calculator_ui_zh_font.c
    ../calculator_ui_zh9_font.c
    ../d991_lcd.c
)
function(d991_control_ui_target target source)
    add_executable(${target} ${source} ${D991_CONTROL_UI_SOURCES})
    target_include_directories(${target} PRIVATE .. ../control_native
        ../control_native/include ../third_party/stm32_fonts)
    target_compile_options(${target} PRIVATE -Wall -Wextra -Werror -pedantic)
    if(NOT MSVC)
        target_link_libraries(${target} PRIVATE m)
    endif()
    d991_link_rust(${target})
endfunction()

d991_control_ui_target(control_ui_tests test_control_ui.c)
add_test(NAME control_ui_tests COMMAND control_ui_tests)
set_tests_properties(control_ui_tests PROPERTIES TIMEOUT 120)

# Rust 排版引擎(d991-typeset)与冻结 C 基线的逐像素对拍:31 个解答页的每一行、
# 每条 $...$ 的宽/高/基线,以及两侧各画一次后的整帧位平面。
#
# `../reference/*.c` 是迁移前的算法快照(符号加 reference_ 前缀),**只**编译
# 进这个目标:它不进固件、不进其它主机测试。产品路径已经全部走 Rust,这份
# 参考的作用是让"Rust 与历史行为逐像素相同"始终可验证。
d991_control_ui_target(typeset_parity_tests test_typeset_parity.c)
target_sources(typeset_parity_tests PRIVATE
    ../reference/calculator_ui_latex_reference.c
    ../reference/calculator_ui_math_text_reference.c)
add_test(NAME typeset_parity_tests COMMAND typeset_parity_tests)
set_tests_properties(typeset_parity_tests PROPERTIES TIMEOUT 120)

# Interactive Win32 shell around the same native control UI.  It is not a
# CTest target: it opens a window and waits for a human to press keys.
if(WIN32)
    enable_language(RC)
    add_executable(control_simulator WIN32
        control_simulator.c
        ../calculator_ui_math_text.c
        ../calculator_ui_latex.c
        control_simulator.rc
        ../control_native/control_native.c
        ../control_native/control_native_doc.c
        ../control_native/control_native_course.c
        ../calculator_ui_text_engine.c
        ../calculator_ui_view.c
        ../calculator_ui_font.c
        ../calculator_ui_latin_font.c
        ../calculator_ui_small_ascii_font.c
        ../calculator_ui_zh_font.c
        ../calculator_ui_zh9_font.c
        ../d991_lcd.c
    )
    target_include_directories(control_simulator PRIVATE .. ../control_native
        ../control_native/include ../third_party/stm32_fonts)
    target_compile_options(control_simulator PRIVATE -Wall -Wextra -Werror -pedantic)
    if(NOT MSVC)
        target_link_libraries(control_simulator PRIVATE m user32 gdi32)
    else()
        target_link_libraries(control_simulator PRIVATE user32 gdi32)
    endif()
    d991_link_rust(control_simulator)
endif()

add_executable(advanced_apps_tests
    test_advanced_apps.c
    ../calculator_controller.c
    ../calculator_formula.c
    ../calculator_ui.c
    ../calculator_ui_render.c
    ../calculator_ui_font.c
    ../calculator_ui_latin_font.c
    ../calculator_ui_small_ascii_font.c
    ../calculator_ui_text_engine.c
    ../calculator_ui_view.c
    ../calculator_ui_zh_font.c
    ../calculator_ui_zh9_font.c
    ../d991_lcd.c
)
target_include_directories(advanced_apps_tests PRIVATE .. ../third_party/stm32_fonts)
target_compile_options(advanced_apps_tests PRIVATE -Wall -Wextra -Werror -pedantic)
if(NOT MSVC)
    target_link_libraries(advanced_apps_tests PRIVATE m)
endif()
d991_link_rust(advanced_apps_tests)
add_test(NAME advanced_apps_tests COMMAND advanced_apps_tests)

add_executable(ui_navigation_tests
    test_ui_navigation.c
    ../calculator_controller.c
    ../calculator_formula.c
    ../calculator_ui.c
    ../calculator_ui_render.c
    ../calculator_ui_font.c
    ../calculator_ui_latin_font.c
    ../calculator_ui_small_ascii_font.c
    ../calculator_ui_text_engine.c
    ../calculator_ui_view.c
    ../calculator_ui_math_layout.c
    ../calculator_ui_math_text.c
    ../calculator_ui_latex.c
    ../calculator_ui_zh_font.c
    ../calculator_ui_zh9_font.c
    ../d991_lcd.c
)
target_include_directories(ui_navigation_tests PRIVATE .. ../third_party/stm32_fonts)
target_compile_options(ui_navigation_tests PRIVATE -Wall -Wextra -Werror -pedantic)
if(NOT MSVC)
    target_link_libraries(ui_navigation_tests PRIVATE m)
endif()
d991_link_rust(ui_navigation_tests)
add_test(NAME ui_navigation_tests COMMAND ui_navigation_tests)

add_executable(render_ui_preview
    render_ui_preview.c
    bdf_font_provider.c
    ../d991_lcd.c
    ../calculator_ui.c
    ../calculator_controller.c
    ../calculator_ui_font.c
    ../calculator_ui_latin_font.c
    ../calculator_ui_small_ascii_font.c
    ../calculator_ui_text_engine.c
    ../calculator_ui_view.c
    ../calculator_formula.c
    ../calculator_ui_math_layout.c
    ../calculator_ui_math_text.c
    ../calculator_ui_latex.c
    ../calculator_ui_render.c
    ../calculator_ui_zh_font.c
    ../calculator_ui_zh9_font.c
    ../third_party/stm32_fonts/font8.c
)
d991_link_rust(render_ui_preview)
# Host-only audit switch: lists every glyph the text engine drops because it
# would cross an LCD edge, which is how "missing characters" on a page become
# attributable to a specific draw call.  Off by default; enable with
#   cmake -DD991_UI_TEXT_TRACE_OVERFLOW=ON ...
option(D991_UI_TEXT_TRACE_OVERFLOW
       "Log glyphs skipped at the LCD edge while rendering preview frames" OFF)
if(D991_UI_TEXT_TRACE_OVERFLOW)
    target_compile_definitions(render_ui_preview PRIVATE D991_UI_TEXT_TRACE_OVERFLOW=1)
endif()

add_executable(layout_validation_preview
    layout_validation_preview.c
    ../d991_lcd.c
    ../calculator_ui.c
    ../calculator_formula.c
    ../calculator_ui_font.c
    ../calculator_ui_latin_font.c
    ../calculator_ui_small_ascii_font.c
    ../calculator_ui_text_engine.c
    ../calculator_ui_view.c
    ../calculator_ui_render.c
    ../calculator_ui_zh_font.c
    ../calculator_ui_zh9_font.c
    ../third_party/stm32_fonts/font8.c
)
target_include_directories(layout_validation_preview PRIVATE .. ../third_party/stm32_fonts)
target_compile_options(layout_validation_preview PRIVATE -Wall -Wextra -Werror -pedantic)
d991_link_rust(layout_validation_preview)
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
# Host preview only: records every label that has no English translation so the
# i18n gate below can fail on a mixed-language frame.  Firmware links the no-op.
target_compile_definitions(render_ui_preview PRIVATE D991_UI_I18N_TRACK=1)
file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/ui_page_frames")
add_test(NAME ui_page_frames COMMAND render_ui_preview)
set_tests_properties(ui_page_frames PROPERTIES
    WORKING_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/ui_page_frames"
    TIMEOUT 120)
find_package(Python3 COMPONENTS Interpreter)
if(Python3_Interpreter_FOUND)
    set(UI_FRAME_PYTHON "${Python3_EXECUTABLE}")
else()
    set(UI_FRAME_PYTHON "python")
endif()
file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/ui_frame_baselines")
file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/ui_i18n_check")
add_test(NAME ui_i18n_tests
    COMMAND render_ui_preview --check-i18n)
set_tests_properties(ui_i18n_tests PROPERTIES
    WORKING_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/ui_i18n_check"
    TIMEOUT 120)

add_test(NAME ui_frame_baselines
    COMMAND ${UI_FRAME_PYTHON}
            ${CMAKE_CURRENT_SOURCE_DIR}/../../tools/check_ui_frame_baselines.py
            --renderer $<TARGET_FILE:render_ui_preview>
            --output-directory ${CMAKE_CURRENT_BINARY_DIR}/ui_frame_baselines
            --baseline ${CMAKE_CURRENT_SOURCE_DIR}/ui_frame_baselines.json)
set_tests_properties(ui_frame_baselines PROPERTIES TIMEOUT 120)

# --- zh font coverage regression -------------------------------------------
# Fails the build (non-zero exit) whenever a Chinese / CJK-punctuation string
# appears in firmware sources but is missing from calculator_ui_zh_font.c. This
# is the automated backstop for "no more manual glyph accounting": a developer
# who adds a new Chinese string and forgets to run tools/generate_zh_font.py
# breaks this test instead of shipping a silently-broken font.
if(Python3_Interpreter_FOUND)
    set(ZH_FONT_PYTHON "${Python3_EXECUTABLE}")
else()
    set(ZH_FONT_PYTHON "python")
endif()
add_test(NAME zh_font_coverage
    COMMAND ${ZH_FONT_PYTHON}
            ${CMAKE_CURRENT_SOURCE_DIR}/../../tools/check_zh_font_coverage.py)
set_tests_properties(zh_font_coverage PROPERTIES TIMEOUT 120)

# Guard every test against an indefinite hang (the suite normally finishes
# in well under a second per test).
set_tests_properties(d991_lcd_tests calculator_engine_tests abi_layout_tests
    gt21l16s2w_tests
    native_package_tests native_reloc_tests basic_ime_tests system_keys_tests
    input_queue_tests document_view_tests
    latex_layout_tests memory_pool_tests
    advanced_apps_tests layout_validation_preview zh_font_coverage
    control_baselines_tests control_unit_tests
    PROPERTIES TIMEOUT 120)
