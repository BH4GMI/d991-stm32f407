execute_process(
    COMMAND "${CMAKE_COMMAND}" -E env D991_QEMU_REALTIME_CLOCK=1
        "${CLI}" --bmp "${CMAKE_CURRENT_BINARY_DIR}/test/benchmark.bmp"
        SHIFT ALPHA EXE DOWN DOWN EXE EXE EXE
        EXE EXE EXE EXE VALUE:126 EXE VALUE:29 EXE EXE EXE
    RESULT_VARIABLE status
    OUTPUT_VARIABLE result
    ERROR_VARIABLE error
    ENCODING UTF-8)
if(NOT status EQUAL 0)
    message(FATAL_ERROR "Benchmark failed (${status})\n${result}\n${error}")
endif()
