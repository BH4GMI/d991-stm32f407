#include "d991_sim_core.h"
#include "calculator_engine.h"

#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef D991_QEMU_EXE_PATH
#error D991_QEMU_EXE_PATH must name qemu-system-arm.exe
#endif
#ifndef D991_QEMU_ELF_PATH
#error D991_QEMU_ELF_PATH must name D991_QEMU.elf
#endif
#ifdef D991_QEMU_CURRENT_FIRMWARE
#define D991_QEMU_MACHINE "mps2-an386"
#else
#define D991_QEMU_MACHINE "olimex-stm32-h405"
#endif

#define SERIAL_LINE_CAPACITY 8192u
#define START_TIMEOUT_MS 8000u

static CRITICAL_SECTION state_lock;
static CRITICAL_SECTION send_lock;
static bool locks_initialized;
static bool initialized;
static bool shutting_down;
static SOCKET serial_socket = INVALID_SOCKET;
static uint16_t qmp_port_value;
static HANDLE reader_thread;
static HANDLE qemu_process;
static HANDLE qemu_job;
static FILE *protocol_log;
static FILE *frame_log;
static d991_sim_snapshot_t state;
static uint8_t pending_frame[D991_LCD_FRAMEBUFFER_SIZE];
static uint32_t pending_frame_sequence;
static uint32_t pending_observation_sequence;
static uint32_t observation_count;
static d991_sim_observation_t observation;
static d991_sim_observation_t pending_observation;
static ULONGLONG last_observation_ms;
static char last_input[24];
static char last_fault[320];
static uint32_t fault_last_press;
static char live_state_path[MAX_PATH];
static char base_directory[MAX_PATH];
static char protocol_log_path[MAX_PATH];
static char temporary_eeprom_path[MAX_PATH];
static bool temporary_eeprom;

static uint32_t text_crc32(const char *text)
{
    uint32_t crc = 0xffffffffu;
    while (text != NULL && *text != '\0') {
        uint8_t value = (uint8_t)*text++;
        unsigned bit;
        crc ^= value;
        for (bit = 0u; bit < 8u; ++bit) crc = (crc >> 1u) ^ (0xedb88320u & (0u - (crc & 1u)));
    }
    return ~crc;
}

static bool join_path(char *output, size_t capacity, const char *left, const char *right)
{
    int length;
    if (output == NULL || left == NULL || right == NULL) return false;
    length = snprintf(output, capacity, "%s\\%s", left, right);
    return length >= 0 && (size_t)length < capacity;
}

static bool qmp_system_reset(void)
{
    SOCKET socket_value;
    struct sockaddr_in address;
    char response[2048];
    size_t used;
    int received;
    DWORD started;
    socket_value = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (socket_value == INVALID_SOCKET) return false;
    memset(&address, 0, sizeof(address));
    address.sin_family = AF_INET;
    address.sin_port = htons(qmp_port_value);
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (connect(socket_value, (struct sockaddr *)&address, sizeof(address)) == SOCKET_ERROR) {
        closesocket(socket_value);
        return false;
    }
    used = 0u;
    started = GetTickCount();
    while (GetTickCount() - started < 1500u && used + 1u < sizeof(response)) {
        received = recv(socket_value, response + used,
                        (int)(sizeof(response) - used - 1u), 0);
        if (received <= 0) break;
        used += (size_t)received;
        response[used] = '\0';
        if (strstr(response, "\"QMP\"") != NULL) break;
    }
    bool ok = strstr(response, "\"QMP\"") != NULL;
    if (ok) {
        const char *capabilities = "{\"execute\":\"qmp_capabilities\"}\r\n";
        ok = send(socket_value, capabilities, (int)strlen(capabilities), 0) ==
             (int)strlen(capabilities);
    }
    if (ok) {
        used = 0u;
        started = GetTickCount();
        while (GetTickCount() - started < 1500u && used + 1u < sizeof(response)) {
            received = recv(socket_value, response + used,
                            (int)(sizeof(response) - used - 1u), 0);
            if (received <= 0) break;
            used += (size_t)received;
            response[used] = '\0';
            if (strstr(response, "\"return\"") != NULL) break;
        }
        ok = strstr(response, "\"return\"") != NULL;
    }
    if (ok) {
        const char *reset = "{\"execute\":\"system_reset\"}\r\n";
        ok = send(socket_value, reset, (int)strlen(reset), 0) == (int)strlen(reset);
    }
    closesocket(socket_value);
    return ok;
}

static bool executable_directory(void)
{
    DWORD length = GetModuleFileNameA(NULL, base_directory, (DWORD)sizeof(base_directory));
    char *separator;
    if (length == 0u || length >= sizeof(base_directory)) return false;
    separator = strrchr(base_directory, '\\');
    if (separator == NULL) return false;
    *separator = '\0';
    return true;
}

static bool ensure_directory(const char *path)
{
    return CreateDirectoryA(path, NULL) != 0 || GetLastError() == ERROR_ALREADY_EXISTS;
}

#ifdef D991_QEMU_CURRENT_FIRMWARE
static bool prepare_flash_image(void)
{
    char path[MAX_PATH];
    if (!join_path(path, sizeof(path), base_directory, "calculator-flash.bin")) return false;
    HANDLE file = CreateFileA(path, GENERIC_WRITE, 0u, NULL, CREATE_NEW,
                              FILE_ATTRIBUTE_NORMAL, NULL);
    if (file == INVALID_HANDLE_VALUE) {
        if (GetLastError() != ERROR_FILE_EXISTS) return false;
        WIN32_FILE_ATTRIBUTE_DATA info;
        return GetFileAttributesExA(path, GetFileExInfoStandard, &info) &&
               info.nFileSizeHigh == 0u && info.nFileSizeLow == 32768u;
    }
    uint8_t erased[256];
    memset(erased, 0xff, sizeof(erased));
    bool ok = true;
    for (unsigned offset = 0u; offset < 32768u && ok; offset += sizeof(erased)) {
        DWORD written = 0u;
        ok = WriteFile(file, erased, sizeof(erased), &written, NULL) && written == sizeof(erased);
    }
    if (!CloseHandle(file)) ok = false;
    if (!ok) DeleteFileA(path);
    return ok;
}
#else
static bool create_manifest(void)
{
    char tf_path[MAX_PATH], d991_path[MAX_PATH], programs_path[MAX_PATH];
    char pattern[MAX_PATH], manifest_path[MAX_PATH];
    WIN32_FIND_DATAA entry;
    HANDLE find;
    FILE *manifest;
    if (!join_path(tf_path, sizeof(tf_path), base_directory, "tf_card") ||
        !join_path(d991_path, sizeof(d991_path), tf_path, "D991") ||
        !join_path(programs_path, sizeof(programs_path), d991_path, "PROGRAMS") ||
        !join_path(pattern, sizeof(pattern), programs_path, "*.BIN") ||
        !join_path(manifest_path, sizeof(manifest_path), tf_path, "qemu_manifest.txt")) return false;
    if (!ensure_directory(tf_path) || !ensure_directory(d991_path) ||
        !ensure_directory(programs_path)) return false;
    manifest = fopen(manifest_path, "wb");
    if (manifest == NULL) return false;
    find = FindFirstFileA(pattern, &entry);
    if (find != INVALID_HANDLE_VALUE) {
        do {
            if ((entry.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_HIDDEN |
                                            FILE_ATTRIBUTE_SYSTEM)) == 0u) {
                if (fprintf(manifest, "tf_card/D991/PROGRAMS/%s\n", entry.cFileName) < 0) {
                    FindClose(find);
                    fclose(manifest);
                    return false;
                }
            }
        } while (FindNextFileA(find, &entry) != 0);
        FindClose(find);
    }
    return fclose(manifest) == 0;
}

static bool prepare_test_eeprom(void)
{
    char environment[8];
    char tf_path[MAX_PATH];
    FILE *file;
    uint8_t erased[256];
    unsigned block;
    bool force_temporary;
    if (GetEnvironmentVariableA("D991_QEMU_EEPROM", environment, sizeof(environment)) == 0u ||
        (strcmp(environment, "1") != 0 && strcmp(environment, "temp") != 0)) return true;
    force_temporary = strcmp(environment, "temp") == 0;
    if (!join_path(tf_path, sizeof(tf_path), base_directory, "tf_card") ||
        !join_path(temporary_eeprom_path, sizeof(temporary_eeprom_path), tf_path,
                   "at24c256.bin")) return false;
    file = fopen(temporary_eeprom_path, "rb");
    if (file != NULL) {
        long size;
        if (fseek(file, 0, SEEK_END) != 0) { fclose(file); return false; }
        size = ftell(file);
        fclose(file);
        if (size != 32768L) return false;
        if (force_temporary) temporary_eeprom = true;
        return true;
    }
    file = fopen(temporary_eeprom_path, "wb");
    if (file == NULL) return false;
    memset(erased, 0xff, sizeof(erased));
    for (block = 0u; block < 32768u / sizeof(erased); ++block) {
        if (fwrite(erased, 1u, sizeof(erased), file) != sizeof(erased)) {
            fclose(file);
            DeleteFileA(temporary_eeprom_path);
            return false;
        }
    }
    if (fclose(file) != 0) {
        DeleteFileA(temporary_eeprom_path);
        return false;
    }
    temporary_eeprom = true;
    return true;
}
#endif

static uint16_t reserve_tcp_port(void)
{
    SOCKET socket_value = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    struct sockaddr_in address;
    int size = sizeof(address);
    uint16_t port = 0u;
    if (socket_value == INVALID_SOCKET) return 0u;
    memset(&address, 0, sizeof(address));
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    address.sin_port = 0u;
    if (bind(socket_value, (const struct sockaddr *)&address, sizeof(address)) == 0 &&
        getsockname(socket_value, (struct sockaddr *)&address, &size) == 0) {
        port = ntohs(address.sin_port);
    }
    closesocket(socket_value);
    return port;
}

static bool connect_serial(uint16_t port)
{
    struct sockaddr_in address;
    DWORD started = GetTickCount();
    memset(&address, 0, sizeof(address));
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    address.sin_port = htons(port);
    while (GetTickCount() - started < START_TIMEOUT_MS) {
        u_long nonblocking = 1u;
        bool connected = false;
        serial_socket = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if (serial_socket != INVALID_SOCKET &&
            ioctlsocket(serial_socket, FIONBIO, &nonblocking) == 0) {
            connected = connect(serial_socket, (const struct sockaddr *)&address, sizeof(address)) == 0;
            if (!connected && WSAGetLastError() == WSAEWOULDBLOCK) {
                fd_set writable, failed;
                struct timeval timeout = {0, 50000};
                FD_ZERO(&writable); FD_SET(serial_socket, &writable);
                FD_ZERO(&failed); FD_SET(serial_socket, &failed);
                if (select(0, NULL, &writable, &failed, &timeout) > 0 &&
                    FD_ISSET(serial_socket, &writable)) {
                    int error = 0, size = sizeof(error);
                    connected = getsockopt(serial_socket, SOL_SOCKET, SO_ERROR,
                        (char *)&error, &size) == 0 && error == 0;
                }
            }
        }
        nonblocking = 0u;
        if (connected && ioctlsocket(serial_socket, FIONBIO, &nonblocking) == 0) {
            BOOL no_delay = TRUE;
            (void)setsockopt(serial_socket, IPPROTO_TCP, TCP_NODELAY,
                             (const char *)&no_delay, sizeof(no_delay));
            return true;
        }
        if (serial_socket != INVALID_SOCKET) closesocket(serial_socket);
        serial_socket = INVALID_SOCKET;
        if (qemu_process != NULL && WaitForSingleObject(qemu_process, 0u) == WAIT_OBJECT_0) return false;
        Sleep(20u);
    }
    return false;
}

static bool start_qemu(uint16_t serial_port, uint16_t qmp_port)
{
    STARTUPINFOA startup;
    PROCESS_INFORMATION process;
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits;
    SECURITY_ATTRIBUTES security;
    HANDLE output;
    char logs[MAX_PATH], process_log[MAX_PATH], guest_log[MAX_PATH];
    char command[4096];
    char extra[MAX_PATH + 160] = "";
    char environment[32];
    const char *trace = "guest_errors";
    int length;
    const bool timing = GetEnvironmentVariableA("D991_QEMU_REALTIME_CLOCK",
        environment, sizeof(environment)) == 1u && environment[0] == '1';
    if (timing) {
#ifdef D991_QEMU_RATE_PLUGIN_PATH
        length = snprintf(extra, sizeof(extra), " -plugin \"file=%s\"",
                          D991_QEMU_RATE_PLUGIN_PATH);
        if (length < 0 || (size_t)length + 64u >= sizeof(extra)) return false;
#else
        fputs("D991 timing mode requires QEMU plugin headers and a simulator rebuild.\n", stderr);
        return false;
#endif
    }
    memset(&startup, 0, sizeof(startup));
    memset(&process, 0, sizeof(process));
    memset(&security, 0, sizeof(security));
    security.nLength = sizeof(security);
    security.bInheritHandle = TRUE;
    if (!join_path(logs, sizeof(logs), base_directory, "logs") || !ensure_directory(logs) ||
        !join_path(process_log, sizeof(process_log), logs, "qemu_process.log") ||
        !join_path(live_state_path, sizeof(live_state_path), logs, "current_state.json") ||
        !join_path(guest_log, sizeof(guest_log), logs, "qemu_guest.log") ||
        !join_path(protocol_log_path, sizeof(protocol_log_path), logs, "qemu_protocol.log")) return false;
    output = CreateFileA(process_log, GENERIC_WRITE, FILE_SHARE_READ, &security,
                         CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (output == INVALID_HANDLE_VALUE) return false;
    startup.cb = sizeof(startup);
    startup.dwFlags = STARTF_USESTDHANDLES;
    startup.hStdOutput = output;
    startup.hStdError = output;
    startup.hStdInput = CreateFileA("NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                                    &security, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (GetEnvironmentVariableA("D991_QEMU_TRACE", environment, sizeof(environment)) != 0u &&
        strcmp(environment, "full") == 0) trace = "guest_errors,int,cpu_reset";
    if (!timing && GetEnvironmentVariableA("D991_QEMU_DETERMINISTIC", environment, sizeof(environment)) != 0u &&
        strcmp(environment, "1") == 0) strcat(extra, " -icount shift=0,align=off,sleep=off");
    if (GetEnvironmentVariableA("D991_QEMU_GDB_PORT", environment, sizeof(environment)) != 0u) {
        unsigned long port = strtoul(environment, NULL, 10);
        if (port != 0u && port <= 65535u) {
            char gdb[64];
            (void)snprintf(gdb, sizeof(gdb), " -gdb tcp::%lu", port);
            strcat(extra, gdb);
        }
    }
    length = snprintf(command, sizeof(command),
        "\"%s\" -M " D991_QEMU_MACHINE " -kernel \"%s\" -display none "
        "-serial tcp:127.0.0.1:%u,server=on,wait=on,nodelay=on "
        "-qmp tcp:127.0.0.1:%u,server=on,wait=off -monitor none "
        "-semihosting-config enable=on,target=native "
        "-d %s -D \"%s\"%s",
        D991_QEMU_EXE_PATH, D991_QEMU_ELF_PATH, serial_port, qmp_port,
        trace, guest_log, extra);
    if (length < 0 || (size_t)length >= sizeof(command) ||
        !CreateProcessA(NULL, command, NULL, NULL, TRUE, CREATE_NO_WINDOW, NULL,
                        base_directory, &startup, &process)) {
        if (startup.hStdInput != INVALID_HANDLE_VALUE) CloseHandle(startup.hStdInput);
        CloseHandle(output);
        return false;
    }
    if (startup.hStdInput != INVALID_HANDLE_VALUE) CloseHandle(startup.hStdInput);
    CloseHandle(output);
    CloseHandle(process.hThread);
    qemu_process = process.hProcess;
    qemu_job = CreateJobObjectA(NULL, NULL);
    if (qemu_job != NULL) {
        memset(&limits, 0, sizeof(limits));
        limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        (void)SetInformationJobObject(qemu_job, JobObjectExtendedLimitInformation,
                                      &limits, sizeof(limits));
        (void)AssignProcessToJobObject(qemu_job, qemu_process);
    }
    return true;
}

static int hex_value(char value)
{
    if (value >= '0' && value <= '9') return value - '0';
    if (value >= 'A' && value <= 'F') return value - 'A' + 10;
    if (value >= 'a' && value <= 'f') return value - 'a' + 10;
    return -1;
}

static bool decode_hex(const char *input, size_t input_length, uint8_t *output, size_t output_size)
{
    size_t index;
    if (input == NULL || output == NULL || input_length != output_size * 2u) return false;
    for (index = 0u; index < output_size; ++index) {
        int high = hex_value(input[index * 2u]);
        int low = hex_value(input[index * 2u + 1u]);
        if (high < 0 || low < 0) return false;
        output[index] = (uint8_t)((unsigned)high << 4u | (unsigned)low);
    }
    return true;
}

static bool decode_text(const char *input, size_t input_length, char *output, size_t capacity)
{
    size_t bytes = input_length / 2u;
    if ((input_length & 1u) != 0u || bytes >= capacity ||
        !decode_hex(input, input_length, (uint8_t *)output, bytes)) return false;
    output[bytes] = '\0';
    return true;
}

static const char *next_field(const char *input, const char **end)
{
    const char *separator = strchr(input, '|');
    *end = separator == NULL ? input + strlen(input) : separator;
    return separator == NULL ? *end : separator + 1;
}

static void store_error(const char *text)
{
    EnterCriticalSection(&state_lock);
    strncpy(state.last_error, text == NULL ? "unknown" : text, sizeof(state.last_error) - 1u);
    state.last_error[sizeof(state.last_error) - 1u] = '\0';
    LeaveCriticalSection(&state_lock);
}

static void parse_line(const char *line)
{
    unsigned long sequence;
    if (protocol_log != NULL) {
        EnterCriticalSection(&send_lock);
        if (strncmp(line, "D991|1|FRAME|", 13u) == 0) {
            const char *hex = strchr(line + 13u, '|');
            if (hex != NULL && sscanf(line + 13u, "%lu", &sequence) == 1) {
                ++hex;
                (void)fprintf(protocol_log,
                    "%llu RX D991|1|FRAME|%lu|bytes=%llu|hex_crc32=%08lx\n",
                    (unsigned long long)GetTickCount64(), sequence,
                    (unsigned long long)(strlen(hex) / 2u), (unsigned long)text_crc32(hex));
                if (frame_log != NULL) {
                    (void)fprintf(frame_log, "%llu RX %s\n",
                                  (unsigned long long)GetTickCount64(), line);
                    (void)fflush(frame_log);
                }
            }
        } else {
            (void)fprintf(protocol_log, "%llu RX %s\n", (unsigned long long)GetTickCount64(), line);
        }
        (void)fflush(protocol_log);
        LeaveCriticalSection(&send_lock);
    }
    if (strncmp(line, "D991|1|FRAME|", 13u) == 0) {
        const char *hex = strchr(line + 13u, '|');
        if (hex != NULL && sscanf(line + 13u, "%lu", &sequence) == 1) {
            ++hex;
            EnterCriticalSection(&state_lock);
            pending_observation_sequence = 0u;
            if (decode_hex(hex, strlen(hex), pending_frame, sizeof(pending_frame))) {
                pending_frame_sequence = (uint32_t)sequence;
                state.connected = true;
            } else {
                strncpy(state.last_error, "invalid FRAME payload", sizeof(state.last_error) - 1u);
            }
            LeaveCriticalSection(&state_lock);
        }
    } else if (strncmp(line, "D991|1|STATE|", 13u) == 0) {
        unsigned display, shift, alpha, off;
        if (sscanf(line + 13u, "%lu|%u|%u|%u|%u", &sequence,
                   &display, &shift, &alpha, &off) == 5) {
            EnterCriticalSection(&state_lock);
            state.display_enabled = display != 0u;
            state.shift = shift != 0u;
            state.alpha = alpha != 0u;
            state.powered_off = off != 0u;
            state.connected = true;
            LeaveCriticalSection(&state_lock);
        }
    } else if (strncmp(line, "D991|1|OBS|", 11u) == 0) {
        unsigned active, truncated;
        unsigned long menu;
        if (sscanf(line + 11u, "%lu|%u|%u|%lu", &sequence, &active, &truncated, &menu) == 4) {
            EnterCriticalSection(&state_lock);
            if (sequence == pending_frame_sequence) {
                pending_observation_sequence = (uint32_t)sequence;
                pending_observation.row_count = 0u;
                pending_observation.extension_active = active != 0u;
                pending_observation.truncated = truncated != 0u;
                pending_observation.menu_index = (uint32_t)menu;
                pending_observation.control_active = false;
                pending_observation.control.field_count = 0u;
            }
            LeaveCriticalSection(&state_lock);
        }
    } else if (strncmp(line, "D991|1|TEXT|", 12u) == 0) {
        int x, baseline, prefix = 0;
        unsigned black;
        const char *fields = line + 12u;
        if (sscanf(fields, "%lu|%d|%d|%u|%n", &sequence, &x, &baseline,
                   &black, &prefix) == 4 && prefix > 0) {
            EnterCriticalSection(&state_lock);
            if (sequence == pending_observation_sequence && pending_observation.row_count < D991_SIM_TEXT_ROWS) {
                d991_sim_text_row_t *row = &pending_observation.rows[pending_observation.row_count];
                const char *encoded = fields + prefix;
                if (decode_text(encoded, strlen(encoded), row->text, sizeof(row->text))) {
                    row->x = x;
                    row->baseline = baseline;
                    row->black = black != 0u;
                    ++pending_observation.row_count;
                } else {
                    pending_observation.truncated = true;
                }
            }
            LeaveCriticalSection(&state_lock);
        }
    } else if (strncmp(line, "D991|1|DIAG|", 12u) == 0) {
        unsigned long values[12];
        unsigned long frame, last_press;
        unsigned native_active, stack_overflow;
        int parsed = sscanf(line + 12u,
            "%lu|%lu|%lu|%lu|%lu|%lu|%lu|%lu|%lu|%lu|%lu|%lu|%lu|%u|%u|%lu",
            &frame, &values[0], &values[1], &values[2], &values[3],
            &values[4], &values[5], &values[6], &values[7], &values[8],
            &values[9], &values[10], &values[11],
            &native_active, &stack_overflow, &last_press);
        if (parsed == 16) {
            EnterCriticalSection(&state_lock);
            if (frame == pending_frame_sequence) {
                state.stack_free_words = (uint32_t)values[0];
                state.stack_reserved_words = (uint32_t)values[1];
                state.stack_used_words = (uint32_t)values[2];
                state.input_queue_depth = (uint32_t)values[3];
                state.input_queue_dropped = (uint32_t)values[4];
                state.extension_queue_depth = (uint32_t)values[5];
                state.matrix_event_count = (uint32_t)values[6];
                state.matrix_last_event = (uint32_t)values[7];
                state.matrix_last_press = (uint32_t)last_press;
                state.pool_internal_used = (uint32_t)values[8];
                state.pool_internal_high_water = (uint32_t)values[9];
                state.pool_external_used = (uint32_t)values[10];
                state.pool_external_high_water = (uint32_t)values[11];
                state.native_active = native_active != 0u;
                state.stack_overflow = stack_overflow != 0u;
            }
            LeaveCriticalSection(&state_lock);
        }
    } else if (strncmp(line, "D991|1|CTRL|", 12u) == 0) {
        d991_sim_control_state_t *control = &pending_observation.control;
        if (sscanf(line + 12u, "%lu|%d|%d|%d|%d|%d|%d|%d", &sequence,
                   &control->mode, &control->class_index, &control->type_index,
                   &control->type_cursor, &control->field_cursor, &control->doc_top,
                   &control->doc_count) == 8 && sequence == pending_observation_sequence)
            pending_observation.control_active = true;
    } else if (strncmp(line, "D991|1|FIELD|", 13u) == 0) {
        const char *label = strchr(line + 13u, '|');
        d991_sim_control_state_t *control = &pending_observation.control;
        if (label != NULL && sscanf(line + 13u, "%lu", &sequence) == 1 &&
            sequence == pending_observation_sequence && pending_observation.control_active &&
            control->field_count < D991_SIM_CONTROL_FIELDS) {
            ++label;
            const char *value = strchr(label, '|');
            d991_sim_control_field_t *field = &control->fields[control->field_count];
            if (value != NULL && decode_text(label, (size_t)(value - label), field->label, sizeof(field->label)) &&
                decode_text(value + 1, strlen(value + 1), field->value, sizeof(field->value)))
                ++control->field_count;
        }
    } else if (strncmp(line, "D991|1|MEM|", 11u) == 0) {
        unsigned long used, peak, capacity, largest_free = 0u, failures = 0u;
        unsigned allocations, eeprom, fragments = 0u;
        int parsed = sscanf(line + 11u, "%lu|%lu|%lu|%u|%u|%lu|%u|%lu",
                            &used, &peak, &capacity, &allocations, &eeprom,
                            &largest_free, &fragments, &failures);
        if (parsed >= 3) {
            EnterCriticalSection(&state_lock);
            state.pool_used = (uint32_t)used;
            state.pool_peak = (uint32_t)peak;
            state.pool_capacity = (uint32_t)capacity;
            ++state.memory_sequence;
            if (parsed == 8) {
                state.pool_largest_free = (uint32_t)largest_free;
                state.pool_free_fragments = fragments;
                state.pool_allocation_failures = (uint32_t)failures;
            }
            LeaveCriticalSection(&state_lock);
        }
    } else if (strncmp(line, "D991|1|STACK|", 13u) == 0) {
        unsigned long values[4];
        if (sscanf(line + 13u, "%lu|%lu|%lu|%lu", &values[0], &values[1],
                   &values[2], &values[3]) == 4) {
            EnterCriticalSection(&state_lock);
            for (unsigned index = 0u; index < 4u; ++index) state.stack_min_free[index] = (uint32_t)values[index];
            LeaveCriticalSection(&state_lock);
        }
    } else if (strncmp(line, "D991|1|UI|", 10u) == 0) {
        const char *cursor = line + 10u;
        const char *end;
        unsigned long frame;
        unsigned screen, app, base, result_valid;
        if (sscanf(cursor, "%lu|%u|%u|%u|%u|", &frame, &screen, &app, &base,
                   &result_valid) == 5) {
            for (unsigned index = 0u; index < 5u; ++index) cursor = next_field(cursor, &end);
            {
                const char *result = next_field(cursor, &end);
                EnterCriticalSection(&state_lock);
                bool valid = decode_text(cursor, (size_t)(end - cursor), state.expression,
                                         sizeof(state.expression)) &&
                             decode_text(result, strlen(result), state.result,
                                         sizeof(state.result));
                if (!valid) {
                    strncpy(state.last_error, "invalid UI payload", sizeof(state.last_error) - 1u);
                } else if (pending_frame_sequence == (uint32_t)frame) {
                    memcpy(state.framebuffer, pending_frame, sizeof(state.framebuffer));
                    state.screen = screen;
                    state.app = app;
                    state.base = base;
                    state.result_valid = result_valid != 0u;
                    state.frame_sequence = (uint32_t)frame;
                    if (pending_observation_sequence == state.frame_sequence) {
                        pending_observation.screen = state;
                        observation = pending_observation;
                        last_observation_ms = GetTickCount64();
                        ++observation_count;
                    }
                }
                LeaveCriticalSection(&state_lock);
            }
        }
    } else if (strcmp(line, "D991|1|LOG|1|INFO|boot|start|D991_F407_QEMU") == 0) {
        EnterCriticalSection(&state_lock);
        ++state.boot_sequence;
        state.last_error[0] = '\0';
        last_fault[0] = '\0';
        fault_last_press = 0u;
        last_observation_ms = 0u;
        state.frame_sequence = 0u;
        pending_frame_sequence = 0u;
        pending_observation_sequence = 0u;
        LeaveCriticalSection(&state_lock);
    } else if (strncmp(line, "D991|1|LOG|", 11u) == 0) {
        const char *input = strstr(line, "|INFO|fault|last_input|");
        unsigned long events, press;
        if (input != NULL && sscanf(input, "|INFO|fault|last_input|matrix_events=%lu,last_press=%lx",
                                    &events, &press) == 2) {
            EnterCriticalSection(&state_lock);
            fault_last_press = (uint32_t)press;
            LeaveCriticalSection(&state_lock);
        } else if (strstr(line, "|FATAL|") != NULL) {
            EnterCriticalSection(&state_lock);
            (void)snprintf(last_fault, sizeof(last_fault), "%.*s", (int)sizeof(last_fault) - 1, line);
            LeaveCriticalSection(&state_lock);
            store_error(line);
        }
    } else if (strncmp(line, "D991|1|ERROR|", 13u) == 0) {
        store_error(line);
    }
}

static DWORD WINAPI serial_reader(void *context)
{
    char line[SERIAL_LINE_CAPACITY];
    size_t length = 0u;
    (void)context;
    while (!shutting_down) {
        char buffer[1024];
        int received = recv(serial_socket, buffer, sizeof(buffer), 0);
        int index;
        if (received <= 0) break;
        for (index = 0; index < received; ++index) {
            char value = buffer[index];
            if (value == '\r') continue;
            if (value == '\n') {
                if (length != 0u) {
                    line[length] = '\0';
                    parse_line(line);
                    length = 0u;
                }
            } else if (length + 1u < sizeof(line)) {
                line[length++] = value;
            } else {
                length = 0u;
                store_error("serial protocol line exceeded 8191 bytes");
            }
        }
    }
    EnterCriticalSection(&state_lock);
    state.connected = false;
    LeaveCriticalSection(&state_lock);
    return 0u;
}

bool d991_sim_send_command(const char *command)
{
    char line[256];
    int length;
    int sent;
    if (!initialized || command == NULL || strchr(command, '\n') != NULL ||
        strchr(command, '\r') != NULL) return false;
    length = snprintf(line, sizeof(line), "D991|1|CMD|%s\n", command);
    if (length < 0 || (size_t)length >= sizeof(line)) return false;
    EnterCriticalSection(&send_lock);
    if (strncmp(command, "STEP|", 5u) == 0 || strncmp(command, "KEY|", 4u) == 0 ||
        strncmp(command, "DOWN|", 5u) == 0 || strncmp(command, "UP|", 3u) == 0 ||
        strncmp(command, "RESET", 5u) == 0) {
        EnterCriticalSection(&state_lock);
        (void)snprintf(last_input, sizeof(last_input), "%.*s", (int)sizeof(last_input) - 1, command);
        LeaveCriticalSection(&state_lock);
    }
    sent = send(serial_socket, line, length, 0);
    if (protocol_log != NULL) {
        (void)fprintf(protocol_log, "%llu TX %s", (unsigned long long)GetTickCount64(), line);
        (void)fflush(protocol_log);
    }
    LeaveCriticalSection(&send_lock);
    return sent == length;
}

bool d991_sim_wait_for_frame(uint32_t after_sequence, uint32_t timeout_ms)
{
    DWORD started = GetTickCount();
    do {
        bool ready;
        EnterCriticalSection(&state_lock);
        ready = state.connected && state.frame_sequence > after_sequence;
        LeaveCriticalSection(&state_lock);
        if (ready) return true;
        Sleep(1u);
    } while (GetTickCount() - started < timeout_ms);
    return false;
}

bool d991_sim_init(const char *zpix_bdf_path)
{
    (void)zpix_bdf_path;
    return d991_sim_init_in_directory(NULL);
}

bool d991_sim_init_in_directory(const char *directory)
{
    WSADATA winsock;
    uint16_t serial_port, qmp_port;
    if (initialized) return true;
    if (!locks_initialized) {
        InitializeCriticalSection(&state_lock);
        InitializeCriticalSection(&send_lock);
        locks_initialized = true;
    }
    memset(&state, 0, sizeof(state));
    memset(&observation, 0, sizeof(observation));
    last_observation_ms = 0u;
    last_input[0] = '\0';
    last_fault[0] = '\0';
    fault_last_press = 0u;
    observation_count = 0u;
    if (directory != NULL) {
        if (strlen(directory) >= sizeof(base_directory)) return false;
        strcpy(base_directory, directory);
    } else if (!executable_directory()) {
        return false;
    }
    if (
#ifdef D991_QEMU_CURRENT_FIRMWARE
        !prepare_flash_image() ||
#else
        !create_manifest() || !prepare_test_eeprom() ||
#endif
        WSAStartup(MAKEWORD(2, 2), &winsock) != 0) return false;
    serial_port = reserve_tcp_port();
    do { qmp_port = reserve_tcp_port(); } while (qmp_port == serial_port && qmp_port != 0u);
    qmp_port_value = qmp_port;
    if (serial_port == 0u || qmp_port == 0u || !start_qemu(serial_port, qmp_port) ||
        !connect_serial(serial_port)) {
        d991_sim_shutdown();
        return false;
    }
    protocol_log = fopen(protocol_log_path, "wb");
    {
        char frame_path[MAX_PATH];
        if (join_path(frame_path, sizeof(frame_path), base_directory, "logs\\qemu_frames.log")) {
            frame_log = fopen(frame_path, "wb");
        }
    }
    if (protocol_log != NULL) {
        (void)fprintf(protocol_log,
            "%llu HOST pid=%lu serial=127.0.0.1:%u qmp=127.0.0.1:%u elf=%s\n",
            (unsigned long long)GetTickCount64(), (unsigned long)GetProcessId(qemu_process),
            serial_port, qmp_port, D991_QEMU_ELF_PATH);
        (void)fflush(protocol_log);
    }
    initialized = true;
    shutting_down = false;
    reader_thread = CreateThread(NULL, 0u, serial_reader, NULL, 0u, NULL);
    if (reader_thread == NULL || !d991_sim_wait_for_frame(0u, START_TIMEOUT_MS)) {
        d991_sim_shutdown();
        return false;
    }
    atexit(d991_sim_shutdown);
    return true;
}

bool d991_sim_observe(const char *command, d991_sim_observation_t *out,
                      uint32_t timeout_ms)
{
    if (!initialized || out == NULL) return false;
    EnterCriticalSection(&state_lock);
    uint32_t previous = observation_count;
    LeaveCriticalSection(&state_lock);
    if (!d991_sim_send_command(command)) return false;
    DWORD started = GetTickCount();
    do {
        EnterCriticalSection(&state_lock);
        bool ready = observation_count != previous;
        bool failed = !state.connected || state.last_error[0] != '\0';
        if (ready) {
            *out = observation;
            memcpy(out->last_input, last_input, sizeof(out->last_input));
        }
        LeaveCriticalSection(&state_lock);
        if (ready) return true;
        if (failed) return false;
        Sleep(1u);
    } while (GetTickCount() - started < timeout_ms);
    return false;
}

bool d991_sim_wait_for_boot(uint32_t after_boot, uint32_t timeout_ms)
{
    if (!initialized) return false;
    DWORD started = GetTickCount();
    do {
        EnterCriticalSection(&state_lock);
        bool ready = state.connected && state.boot_sequence != after_boot &&
                     state.frame_sequence != 0u;
        LeaveCriticalSection(&state_lock);
        if (ready) return true;
        Sleep(1u);
    } while (GetTickCount() - started < timeout_ms);
    return false;
}



void d991_sim_press(uint8_t row, uint8_t column)
{
    char command[32];
    if (row > 8u || column > 5u) return;
    (void)snprintf(command, sizeof(command), "STEP|%u|%u", row, column);
    (void)d991_sim_send_command(command);
}

bool d991_sim_read_observation(d991_sim_observation_t *out)
{
    bool connected;
    if (out == NULL || !locks_initialized) return false;
    EnterCriticalSection(&state_lock);
    *out = observation;
    out->screen.connected = state.connected && initialized;
    out->age_ms = last_observation_ms == 0u ? 0u : GetTickCount64() - last_observation_ms;
    memcpy(out->last_input, last_input, sizeof(out->last_input));
    memcpy(out->fault, last_fault, sizeof(out->fault));
    out->fault_last_matrix_press = fault_last_press;
    memcpy(out->screen.last_error, state.last_error, sizeof(out->screen.last_error));
    connected = out->screen.connected && last_observation_ms != 0u;
    LeaveCriticalSection(&state_lock);
    return connected;
}

const char *d991_sim_live_state_path(void)
{
    return live_state_path;
}

bool d991_sim_write_live_state(void)
{
    char temporary[MAX_PATH];
    int length = snprintf(temporary, sizeof(temporary), "%s.%lu.tmp",
                          live_state_path, (unsigned long)GetCurrentProcessId());
    if (live_state_path[0] == '\0' || length < 0 || (size_t)length >= sizeof(temporary))
        return false;
    d991_sim_observation_t sample = {0};
    (void)d991_sim_read_observation(&sample);
    FILE *stream = fopen(temporary, "wb");
    if (stream == NULL) return false;
    d991_sim_write_json(stream, &sample, NULL, 0u, NULL);
    bool ok = !ferror(stream);
    ok = fclose(stream) == 0 && ok;
    if (ok && MoveFileExA(temporary, live_state_path, MOVEFILE_REPLACE_EXISTING)) return true;
    (void)DeleteFileA(temporary);
    return false;
}

void d991_sim_hard_reset(void)
{
    d991_sim_reset();
}

void d991_sim_reset(void)
{
    EnterCriticalSection(&state_lock);
    state.frame_sequence = 0u;
    pending_frame_sequence = 0u;
    state.expression[0] = '\0';
    state.result[0] = '\0';
    (void)snprintf(last_input, sizeof(last_input), "%s", "ON");
    LeaveCriticalSection(&state_lock);
    if (protocol_log != NULL) {
        (void)fprintf(protocol_log, "%llu HOST KEY %s\n",
                      (unsigned long long)GetTickCount64(), "ON");
        (void)fflush(protocol_log);
    }
    if (!qmp_system_reset())
        (void)d991_sim_send_command("RESET");
}

void d991_sim_hold_direction(uint8_t row, uint8_t column, bool pressed)
{
    char command[32];
    (void)snprintf(command, sizeof(command), "%s|%u|%u", pressed ? "DOWN" : "UP", row, column);
    (void)d991_sim_send_command(command);
    if (!pressed) (void)d991_sim_send_command("OBSERVE");
}

void d991_sim_set_cursor_visible(bool visible)
{
    (void)d991_sim_send_command(visible ? "CURSOR|1" : "CURSOR|0");
}

bool d991_sim_snapshot(d991_sim_snapshot_t *snapshot)
{
    if (snapshot == NULL || !locks_initialized) return false;
    EnterCriticalSection(&state_lock);
    *snapshot = state;
    LeaveCriticalSection(&state_lock);
    return snapshot->connected;
}

const char *d991_sim_protocol_log_path(void)
{
    return protocol_log_path;
}

void d991_sim_shutdown(void)
{
    if (!locks_initialized || shutting_down) return;
    shutting_down = true;
    if (serial_socket != INVALID_SOCKET) {
        shutdown(serial_socket, SD_BOTH);
        closesocket(serial_socket);
        serial_socket = INVALID_SOCKET;
    }
    if (reader_thread != NULL) {
        (void)WaitForSingleObject(reader_thread, 1000u);
        CloseHandle(reader_thread);
        reader_thread = NULL;
    }
    if (qemu_process != NULL) {
        if (WaitForSingleObject(qemu_process, 200u) == WAIT_TIMEOUT) {
            (void)TerminateProcess(qemu_process, 0u);
            (void)WaitForSingleObject(qemu_process, 1000u);
        }
        CloseHandle(qemu_process);
        qemu_process = NULL;
    }
    if (qemu_job != NULL) { CloseHandle(qemu_job); qemu_job = NULL; }
    if (protocol_log != NULL) { fclose(protocol_log); protocol_log = NULL; }
    if (frame_log != NULL) { fclose(frame_log); frame_log = NULL; }
    if (temporary_eeprom) {
        (void)DeleteFileA(temporary_eeprom_path);
        temporary_eeprom = false;
        temporary_eeprom_path[0] = '\0';
    }
    WSACleanup();
    initialized = false;
    shutting_down = false;
}
