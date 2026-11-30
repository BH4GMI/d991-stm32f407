cmake_minimum_required(VERSION 3.20)
project(d991_pc_simulator LANGUAGES C CXX)

enable_testing()
set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(IMGUI_DIR ${CMAKE_CURRENT_SOURCE_DIR}/external/imgui)
set(FIRMWARE_DIR ${CMAKE_CURRENT_SOURCE_DIR}/../keil_project)
set(QEMU_BUILD ${CMAKE_CURRENT_BINARY_DIR}/firmware)
set(QEMU_ELF ${QEMU_BUILD}/D991_F407_QEMU.elf)
set(ARM_TOOLCHAIN ${FIRMWARE_DIR}/arm-none-eabi-toolchain.cmake)
find_program(QEMU_EXE NAMES qemu-system-arm
    HINTS "${CMAKE_CURRENT_SOURCE_DIR}/qemu/tools/xpack-qemu-arm-9.2.4-1/bin")

if(NOT QEMU_EXE OR NOT EXISTS "${QEMU_EXE}")
    message(FATAL_ERROR "QEMU missing. Run qemu/install_qemu.ps1 or set QEMU_EXE.")
endif()

add_custom_target(d991_qemu_firmware
    COMMAND ${CMAKE_COMMAND} -S "${FIRMWARE_DIR}" -B "${QEMU_BUILD}" -G Ninja
            "-DCMAKE_TOOLCHAIN_FILE=${ARM_TOOLCHAIN}" -DCMAKE_BUILD_TYPE=Release
            -DD991_QEMU_BOARD=ON
    COMMAND ${CMAKE_COMMAND} --build "${QEMU_BUILD}" --target D991_F407 --parallel
    BYPRODUCTS ${QEMU_ELF}
    COMMENT "Building current D991 firmware for Cortex-M4 QEMU"
    VERBATIM
)

# Use the headers shipped with the selected QEMU. Bundles without plugin
# development headers still build the normal simulator.
get_filename_component(QEMU_BIN_DIR "${QEMU_EXE}" DIRECTORY)
get_filename_component(QEMU_PREFIX "${QEMU_BIN_DIR}" DIRECTORY)
set(QEMU_PLUGIN_INCLUDE "${QEMU_PREFIX}/include")
if(EXISTS "${QEMU_PLUGIN_INCLUDE}/qemu-plugin.h" AND
   EXISTS "${QEMU_PLUGIN_INCLUDE}/glib-2.0/glib.h" AND
   EXISTS "${QEMU_PREFIX}/lib/glib-2.0/include/glibconfig.h")
    find_program(D991_ARM_NM NAMES arm-none-eabi-nm REQUIRED)
    set(CLOCK_HEADER "${CMAKE_CURRENT_BINARY_DIR}/d991_clock_symbol.h")
    add_custom_command(OUTPUT "${CLOCK_HEADER}"
        COMMAND ${CMAKE_COMMAND} "-DNM=${D991_ARM_NM}" "-DELF=${QEMU_ELF}"
                "-DOUT=${CLOCK_HEADER}" -P "${CMAKE_CURRENT_SOURCE_DIR}/qemu/clock_symbol.cmake"
        DEPENDS d991_qemu_firmware "${QEMU_ELF}" qemu/clock_symbol.cmake
        VERBATIM)
    add_library(d991_qemu_rate MODULE qemu/rate_plugin.c "${CLOCK_HEADER}")
    set_target_properties(d991_qemu_rate PROPERTIES PREFIX "")
    target_include_directories(d991_qemu_rate PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
    target_include_directories(d991_qemu_rate SYSTEM PRIVATE "${QEMU_PLUGIN_INCLUDE}"
        "${QEMU_PLUGIN_INCLUDE}/glib-2.0" "${QEMU_PREFIX}/lib/glib-2.0/include")
    target_compile_options(d991_qemu_rate PRIVATE -Wall -Wextra -Werror)
endif()

function(d991_qemu_client target)
    target_sources(${target} PRIVATE d991_qemu_client.c sim_snapshot_json.c)
    target_include_directories(${target} PRIVATE . ../driver)
    target_compile_definitions(${target} PRIVATE
        D991_QEMU_EXE_PATH="${QEMU_EXE}"
        D991_QEMU_ELF_PATH="${QEMU_ELF}"
    )
    target_compile_options(${target} PRIVATE -Wall -Wextra -Werror)
    target_link_libraries(${target} PRIVATE ws2_32)
    add_dependencies(${target} d991_qemu_firmware)
    if(TARGET d991_qemu_rate)
        add_dependencies(${target} d991_qemu_rate)
        target_compile_definitions(${target} PRIVATE
            D991_QEMU_RATE_PLUGIN_PATH="$<TARGET_FILE:d991_qemu_rate>")
    endif()
endfunction()

add_executable(d991_pc_simulator WIN32
    main.cpp
    ${IMGUI_DIR}/imgui.cpp
    ${IMGUI_DIR}/imgui_draw.cpp
    ${IMGUI_DIR}/imgui_tables.cpp
    ${IMGUI_DIR}/imgui_widgets.cpp
    ${IMGUI_DIR}/backends/imgui_impl_win32.cpp
    ${IMGUI_DIR}/backends/imgui_impl_dx11.cpp
)
d991_qemu_client(d991_pc_simulator)
target_include_directories(d991_pc_simulator PRIVATE ${IMGUI_DIR} ${IMGUI_DIR}/backends)
target_compile_definitions(d991_pc_simulator PRIVATE UNICODE _UNICODE)
target_link_options(d991_pc_simulator PRIVATE -static-libgcc -static-libstdc++)
set_source_files_properties(main.cpp PROPERTIES COMPILE_OPTIONS "-Werror")
set_source_files_properties(
    ${IMGUI_DIR}/imgui.cpp ${IMGUI_DIR}/imgui_draw.cpp
    ${IMGUI_DIR}/imgui_tables.cpp ${IMGUI_DIR}/imgui_widgets.cpp
    ${IMGUI_DIR}/backends/imgui_impl_win32.cpp
    ${IMGUI_DIR}/backends/imgui_impl_dx11.cpp
    PROPERTIES COMPILE_OPTIONS "-w"
)
target_link_libraries(d991_pc_simulator PRIVATE
    user32 d3d11 d3dcompiler dxgi dwmapi winmm
)

add_executable(d991_sim_core_test sim_core_test.c)
d991_qemu_client(d991_sim_core_test)
add_executable(d991_sim_cli sim_cli.c)
d991_qemu_client(d991_sim_cli)
target_link_options(d991_sim_cli PRIVATE -municode)
set_target_properties(d991_sim_core_test PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/test")

add_test(NAME d991_qemu_core_test COMMAND d991_sim_core_test)
add_test(NAME d991_qemu_cli_test COMMAND ${CMAKE_COMMAND}
    "-DCLI=$<TARGET_FILE:d991_sim_cli>"
    "-DBMP=${CMAKE_CURRENT_BINARY_DIR}/test/cli-nyquist.bmp"
    -P "${CMAKE_CURRENT_SOURCE_DIR}/sim_cli_test.cmake")
set_tests_properties(d991_qemu_core_test PROPERTIES
    WORKING_DIRECTORY "$<TARGET_FILE_DIR:d991_sim_core_test>"
    TIMEOUT 30
)
set_tests_properties(d991_qemu_cli_test PROPERTIES TIMEOUT 180)

if(TARGET d991_qemu_rate)
    add_test(NAME d991_qemu_benchmark_test COMMAND ${CMAKE_COMMAND}
        "-DCLI=$<TARGET_FILE:d991_sim_cli>"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/qemu/test_benchmark.cmake")
    set_tests_properties(d991_qemu_benchmark_test PROPERTIES
        TIMEOUT 45 RUN_SERIAL TRUE)
    add_test(NAME d991_qemu_timing_test COMMAND ${CMAKE_COMMAND}
        "-DCORE_TEST=$<TARGET_FILE:d991_sim_core_test>"
        "-DLOG=$<TARGET_FILE_DIR:d991_sim_core_test>/logs/qemu_process.log"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/qemu/test_timing.cmake")
    set_tests_properties(d991_qemu_timing_test PROPERTIES
        WORKING_DIRECTORY "$<TARGET_FILE_DIR:d991_sim_core_test>"
        RUN_SERIAL TRUE TIMEOUT 30)
endif()

add_custom_command(TARGET d991_pc_simulator POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:d991_pc_simulator>/assets"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${CMAKE_CURRENT_SOURCE_DIR}/../third_party/fonts/zpix/zpix.bdf"
                "$<TARGET_FILE_DIR:d991_pc_simulator>/assets/zpix.bdf"
    )
