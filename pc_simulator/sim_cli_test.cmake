function(run_cli output)
    execute_process(COMMAND "${CLI}" ${ARGN}
        RESULT_VARIABLE code OUTPUT_VARIABLE json ERROR_VARIABLE error
        OUTPUT_STRIP_TRAILING_WHITESPACE ENCODING UTF-8)
    if(NOT code EQUAL 0)
        message(FATAL_ERROR "Simulator CLI failed (${code}): ${error}")
    endif()
    set(${output} "${json}" PARENT_SCOPE)
endfunction()

# Repeated physical positions must be debounced separately. Repeated AC
# still acknowledges the step even though it leaves the display unchanged.
run_cli(batch --each 1 1 + 2 2 EXE RESET AC AC)
string(REPLACE "\n" ";" snapshots "${batch}")
list(LENGTH snapshots count)
list(GET snapshots 5 calculated)
list(GET snapshots 8 cleared)
string(JSON result GET "${calculated}" lcd result)
string(JSON expression GET "${cleared}" lcd expression)
if(NOT count EQUAL 9 OR NOT result STREQUAL "33" OR NOT expression STREQUAL "")
    message(FATAL_ERROR "Batch order, reset or unchanged-frame acknowledgment failed")
endif()

# Change the idle frequency and the math font, then cold boot from the same Flash.
run_cli(saved_settings --each SHIFT MENU 2 4 1 5 DOWN EXE RIGHT
    SHIFT AC RESET SHIFT MENU 2 4 AC 5 DOWN EXE)
string(REPLACE "\n" ";" settings_steps "${saved_settings}")
list(GET settings_steps 15 restored_font)
list(GET settings_steps 19 restored_clock)
if(NOT restored_font MATCHES "标准" OR NOT restored_clock MATCHES "\"101\"")
    message(FATAL_ERROR "Settings did not survive power-off and restart")
endif()

run_cli(plot_batch --each --bmp "${BMP}" SHIFT ALPHA EXE
    DOWN DOWN DOWN DOWN DOWN DOWN DOWN EXE EXE EXE
    VALUE:1 EXE VALUE:1/1 EXE VALUE:1 EXE WAIT:200
    EXE 0 WAIT:200 CALC AC EXE WAIT:200 CALC AC
    0 WAIT:200 CALC AC 0 WAIT:200 CALC AC
    EXE WAIT:200 CALC AC RIGHT WAIT:200 CALC AC EXE WAIT:200 CALC AC)
string(REPLACE "\n" ";" plot_snapshots "${plot_batch}")
list(LENGTH plot_snapshots plot_count)
list(GET plot_snapshots 19 plot_result)
list(GET plot_snapshots 23 move_plot)
list(GET plot_snapshots 27 bode_read)
list(GET plot_snapshots 31 phase_read)
list(GET plot_snapshots 35 nyquist_read)
list(GET plot_snapshots 39 nyquist_move)
list(GET plot_snapshots 43 moved_plot)
list(GET plot_snapshots 47 read_after_move)
list(GET plot_snapshots 48 plot)
string(JSON step GET "${plot}" step)
string(JSON native GET "${plot}" lcd extension_active)
string(JSON label_count LENGTH "${plot}" lcd children)
string(JSON plot_fault GET "${plot}" internal fault)
if(NOT plot_count EQUAL 49 OR NOT step EQUAL plot_count OR NOT native OR
   NOT plot_result MATCHES "Q10 ω=1 rad/s" OR NOT plot_result MATCHES "L[(]s[)]=" OR
   NOT move_plot MATCHES "Bode 幅值.*平移" OR
   NOT bode_read MATCHES "Bode 幅值.*读点" OR NOT bode_read MATCHES "ω[(]rad/s[)]=1" OR
   NOT bode_read MATCHES "dB=-3[.]01" OR
   NOT phase_read MATCHES "Bode 相位.*读点" OR NOT phase_read MATCHES "deg=-45" OR
   NOT nyquist_read MATCHES "Nyquist.*读点" OR
   NOT nyquist_read MATCHES "ω[(]rad/s[)]=1" OR NOT nyquist_read MATCHES "Re=0[.]5" OR
   NOT nyquist_read MATCHES "Im=-0[.]5" OR
   NOT nyquist_move MATCHES "Nyquist.*平移" OR NOT moved_plot MATCHES "Re=0[.]25 Im=0" OR
   NOT read_after_move MATCHES "Nyquist.*读点" OR NOT read_after_move MATCHES "Re=0[.]5 Im=-0[.]5" OR
   NOT label_count EQUAL 0 OR NOT plot_fault STREQUAL "")
    message(FATAL_ERROR "Unexpected Q10 frequency workflow: ${plot_batch}")
endif()
file(SIZE "${BMP}" bitmap_size)
file(READ "${BMP}" bitmap_header LIMIT 26 HEX)
file(REMOVE "${BMP}")
if(NOT bitmap_size EQUAL 36918 OR
   NOT bitmap_header MATCHES "^424d.*c0000000c0ffffff$")
    message(FATAL_ERROR "The BMP must be a 192x64 top-down bitmap")
endif()

# Enter coefficients and signal terms, then verify queued input and MENU exit.
run_cli(steady --each SHIFT ALPHA EXE DOWN EXE DOWN DOWN EXE EXE
    VALUE:2 EXE VALUE:0/1 EXE VALUE:1 EXE VALUE:4 EXE
    DOWN DOWN DOWN DOWN DOWN DOWN DOWN DOWN
    EXE EXE EXE EXE MENU WAIT:600 1 EXE)
string(REPLACE "\n" ";" snapshots "${steady}")
list(LENGTH snapshots count)
list(GET snapshots 16 overview)
list(GET snapshots 24 third_scroll)
list(GET snapshots 30 exited)
list(GET snapshots 32 calculated)
string(JSON active GET "${third_scroll}" internal native_active)
string(JSON vm_depth GET "${third_scroll}" internal queues vm)
string(JSON mode GET "${third_scroll}" control page)
string(JSON numerator GET "${third_scroll}" control fields 0 value)
string(JSON denominator GET "${third_scroll}" control fields 1 value)
string(JSON ramp GET "${third_scroll}" control fields 3 value)
string(JSON last_row GET "${third_scroll}" internal last_matrix_press row)
string(JSON last_column GET "${third_scroll}" internal last_matrix_press column)
string(JSON result GET "${calculated}" lcd result)
string(JSON exit_error GET "${exited}" lcd result_valid)
string(JSON exit_app GET "${exited}" lcd app)
if(NOT count EQUAL 33 OR NOT active OR NOT vm_depth EQUAL 0 OR
   NOT mode STREQUAL "result" OR NOT numerator STREQUAL "2" OR
   NOT denominator STREQUAL "0/1" OR NOT ramp STREQUAL "4" OR
   NOT last_row EQUAL 1 OR NOT last_column EQUAL 2 OR
   NOT overview MATCHES "Q07 稳态误差=2" OR exit_error OR NOT exit_app EQUAL 0 OR
   NOT result STREQUAL "1")
    message(FATAL_ERROR "Control input routing, internal readback or MENU exit failed")
endif()

# Start both shutdown and the first calculation after a quiet interval.
run_cli(power_cycle --each WAIT:600 SHIFT AC WAIT:300 ON WAIT:600 1 + 2 EXE)
string(REPLACE "\n" ";" snapshots "${power_cycle}")
list(LENGTH snapshots count)
list(GET snapshots 2 shutdown)
list(GET snapshots 3 stayed_off)
list(GET snapshots 4 restarted)
list(GET snapshots 9 calculated)
string(JSON shutdown_off GET "${shutdown}" internal powered_off)
string(JSON wait_off GET "${stayed_off}" internal powered_off)
string(JSON boot GET "${restarted}" internal boot)
string(JSON powered_off GET "${restarted}" internal powered_off)
string(JSON result GET "${calculated}" lcd result)
if(NOT count EQUAL 10 OR NOT shutdown_off OR NOT wait_off OR boot LESS 2 OR
   powered_off OR NOT result STREQUAL "3")
    message(FATAL_ERROR "Quiet -> shutdown -> ON -> calculation failed")
endif()

# The CN X CALC and SOLVE keys use the same expression line and separate
# prompts. These are the two variable-entry examples from the user's guide.
run_cli(calc_value --each 3 ALPHA NEG + ALPHA DMS CALC 5 EXE 1 0 EXE EXE)
string(REPLACE "\n" ";" calc_steps "${calc_value}")
list(GET calc_steps 11 calc_confirmed)
list(GET calc_steps 12 calc_value)
string(JSON confirmed_result GET "${calc_confirmed}" lcd result_valid)
string(JSON confirmed_value GET "${calc_confirmed}" lcd result)
string(JSON result GET "${calc_value}" lcd result)
if(confirmed_result OR NOT confirmed_value STREQUAL "10" OR NOT result STREQUAL "25")
    message(FATAL_ERROR "CALC variable substitution failed: ${calc_value}")
endif()

run_cli(calc_assignment ALPHA NEG ALPHA CALC ALPHA DMS + 1 CALC 5 EXE EXE
    AC SHIFT STO NEG EXE)
string(JSON result GET "${calc_assignment}" lcd result)
if(NOT result STREQUAL "6")
    message(FATAL_ERROR "CALC assignment or RCL shortcut failed: ${calc_assignment}")
endif()

run_cli(solve X SQUARE + ALPHA DMS ALPHA CALC 0 SHIFT CALC
    1 EXE NEG 2 EXE UP EXE WAIT:400)
string(JSON result GET "${solve}" lcd result)
if(NOT result STREQUAL "1.414213562" OR NOT solve MATCHES "L-R = ")
    message(FATAL_ERROR "SOLVE initial value, parameter or residual failed: ${solve}")
endif()

# The host allocator used to hide a one-handle limit in the board pool.
# MatA/MatB keep a compact bank across a control-engineering visit and
# while multiplication holds a second block.
run_cli(matrix MENU 4 1 2 2 2 EXE 1 EXE 1 EXE 1 EXE
    OPTN 1 2 2 2 2 EXE NEG 1 EXE NEG 1 EXE 2 EXE AC
    ALPHA SHIFT EXE MENU MENU 4 AC OPTN 3 MUL OPTN 4 EXE)
string(JSON title GET "${matrix}" lcd children 0 text)
string(JSON first GET "${matrix}" lcd children 1 text)
string(JSON second GET "${matrix}" lcd children 2 text)
string(JSON third GET "${matrix}" lcd children 3 text)
string(JSON fourth GET "${matrix}" lcd children 4 text)
string(JSON used GET "${matrix}" internal pool_bytes internal_used)
string(JSON peak GET "${matrix}" internal pool_bytes internal_peak)
if(NOT title MATCHES "^MatAns" OR NOT first STREQUAL "3" OR
   NOT second STREQUAL "0" OR NOT third STREQUAL "1" OR NOT fourth STREQUAL "1" OR
   used LESS_EQUAL 0 OR peak LESS_EQUAL used)
    message(FATAL_ERROR "Matrix definition, extension round trip or workspace release failed: ${matrix}")
endif()

run_cli(vector MENU 5 1 2 1 EXE 2 EXE OPTN 1 2 2 3 EXE 4 EXE AC
    OPTN 3 + OPTN 4 EXE AC OPTN 3 OPTN DOWN 2 OPTN 4 EXE)
string(JSON result GET "${vector}" lcd result)
if(NOT result STREQUAL "11")
    message(FATAL_ERROR "Vector definitions, AC or infix dot product failed: ${vector}")
endif()

run_cli(base MENU 3 ^ 1 TAN + 1 EXE LOG)
string(JSON result GET "${base}" lcd result)
if(NOT result STREQUAL "00000000000000000000000000100000")
    message(FATAL_ERROR "HEX key, direct F input or BIN conversion failed: ${base}")
endif()

run_cli(table --each MENU 7 X SQUARE EXE EXE NEG 1 EXE 1 EXE . 5 EXE EXE DOWN DOWN)
string(REPLACE "\n" ";" table_steps "${table}")
list(GET table_steps 13 table_confirmed)
list(GET table_steps 14 table)
list(GET table_steps 16 table_scrolled)
string(JSON range_screen GET "${table_confirmed}" lcd screen)
string(JSON screen GET "${table}" lcd screen)
string(JSON visible_elements LENGTH "${table}" lcd children)
string(JSON last_row GET "${table_scrolled}" lcd children 8 text)
if(NOT range_screen EQUAL 10 OR NOT table_confirmed MATCHES "步长.*[.]5" OR
   NOT screen EQUAL 13 OR NOT visible_elements EQUAL 12 OR NOT last_row STREQUAL "5" OR
   NOT table MATCHES "0[.]25" OR table MATCHES "g[(]x[)]")
    message(FATAL_ERROR "Function, range, step or single-function table failed: ${table}")
endif()

run_cli(statistics MENU 6 2 1 EXE 2 EXE 3 EXE UP UP UP RIGHT
    2 EXE 4 EXE 6 EXE AC OPTN 3)
if(NOT statistics MATCHES "a=2\"" OR NOT statistics MATCHES "b=0\"" OR
   NOT statistics MATCHES "r=1\"")
    message(FATAL_ERROR "Statistics column entry or linear regression failed: ${statistics}")
endif()

run_cli(fix SHIFT MENU 1 3 1 3 AC AC 1 0 0 DIV 7 SHIFT EXE)
string(JSON result GET "${fix}" lcd result)
if(NOT result STREQUAL "14.286")
    message(FATAL_ERROR "Calculation Settings did not select Fix 3: ${fix}")
endif()
