cmake_minimum_required(VERSION 3.20)
project(d991_pc_simulator LANGUAGES C CXX)

enable_testing()
set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(IMGUI_DIR ${CMAKE_CURRENT_SOURCE_DIR}/external/imgui)
set(QEMU_EXE ${CMAKE_CURRENT_SOURCE_DIR}/qemu/tools/xpack-qemu-arm-9.2.4-1/bin/qemu-system-arm.exe)
set(QEMU_ELF ${CMAKE_CURRENT_SOURCE_DIR}/qemu/build/D991_QEMU.elf)
set(ARM_TOOLCHAIN ${CMAKE_CURRENT_SOURCE_DIR}/../keil_project/arm-none-eabi-toolchain.cmake)

if(NOT EXISTS ${QEMU_EXE})
    message(FATAL_ERROR "QEMU missing. Run qemu/install_qemu.ps1 first: ${QEMU_EXE}")
endif()

add_custom_target(d991_qemu_firmware
    COMMAND ${CMAKE_COMMAND} -S ${CMAKE_CURRENT_SOURCE_DIR}/qemu/firmware
            -B ${CMAKE_CURRENT_SOURCE_DIR}/qemu/build -G Ninja
            -DCMAKE_TOOLCHAIN_FILE=${ARM_TOOLCHAIN} -DCMAKE_BUILD_TYPE=Release
    COMMAND ${CMAKE_COMMAND} --build ${CMAKE_CURRENT_SOURCE_DIR}/qemu/build --parallel
    BYPRODUCTS ${QEMU_ELF}
    COMMENT "Building authoritative Cortex-M4 QEMU firmware"
    VERBATIM
)

function(d991_qemu_client target)
    target_sources(${target} PRIVATE d991_qemu_client.c)
    target_include_directories(${target} PRIVATE . ../driver)
    target_compile_definitions(${target} PRIVATE
        D991_QEMU_EXE_PATH="${QEMU_EXE}"
        D991_QEMU_ELF_PATH="${QEMU_ELF}"
    )
    target_compile_options(${target} PRIVATE -Wall -Wextra -Werror)
    target_link_libraries(${target} PRIVATE ws2_32)
    add_dependencies(${target} d991_qemu_firmware)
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

add_executable(d991_qemu_scenario qemu_scenario_runner.c)
d991_qemu_client(d991_qemu_scenario)
add_test(NAME d991_qemu_core_test COMMAND d991_sim_core_test)
set_tests_properties(d991_qemu_core_test PROPERTIES
    WORKING_DIRECTORY "$<TARGET_FILE_DIR:d991_sim_core_test>"
    TIMEOUT 30
)

foreach(target d991_pc_simulator d991_sim_core_test d991_qemu_scenario)
    add_custom_command(TARGET ${target} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:${target}>/assets"
        COMMAND ${CMAKE_COMMAND} -E copy_directory
                "${CMAKE_CURRENT_SOURCE_DIR}/tf_card"
                "$<TARGET_FILE_DIR:${target}>/tf_card"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${CMAKE_CURRENT_SOURCE_DIR}/../third_party/fonts/zpix/zpix.bdf"
                "$<TARGET_FILE_DIR:${target}>/assets/zpix.bdf"
    )
endforeach()
