/* Windows QEMU timing mode. One translated guest instruction costs one
 * modeled core cycle. Timers stay on QEMU's wall clock. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include <qemu-plugin.h>
#include "d991_clock_symbol.h"

QEMU_PLUGIN_EXPORT int qemu_plugin_version = QEMU_PLUGIN_VERSION;

#define API(name) static __typeof__(&qemu_plugin_##name) api_##name
API(register_vcpu_tb_trans_cb);
API(register_vcpu_tb_exec_cb);
API(register_vcpu_idle_cb);
API(register_vcpu_mem_cb);
API(tb_n_insns);
API(tb_get_insn);
API(insn_vaddr);
API(mem_get_value);

/* The MPS2 machine has one vCPU. These callbacks run on that vCPU thread. */
static uint64_t qpc_hz, deadline, fraction, pending;
static unsigned mhz = 160;
static bool seen_rate[169];

static uint64_t now_ticks(void)
{
    LARGE_INTEGER now;
    QueryPerformanceCounter(&now);
    return (uint64_t)now.QuadPart;
}

static void pace(void)
{
    if (!pending) return;
    const uint64_t rate = (uint64_t)mhz * 1000000u;
    const uint64_t scaled = pending * qpc_hz + fraction;
    uint64_t now = now_ticks();
    deadline += scaled / rate;
    fraction = scaled % rate;
    pending = 0;
    /* Bound debt after host preemption, debugger stops or other long stalls. */
    if (now > deadline && now - deadline > qpc_hz / 2000u) {
        deadline = now;
        fraction = 0;
    }
    while (now < deadline) {
        YieldProcessor();
        now = now_ticks();
    }
}

static void block_executed(unsigned cpu, void *data)
{
    (void)cpu;
    if (!deadline) deadline = now_ticks();
    pending += (uintptr_t)data;
    if (pending >= (uint64_t)mhz * 100u) pace(); /* about 100 microseconds */
}

static void cpu_idle(qemu_plugin_id_t id, unsigned cpu)
{
    (void)id;
    (void)cpu;
    pace();
    deadline = 0;
    fraction = 0;
}

static void clock_written(unsigned cpu, qemu_plugin_meminfo_t info,
                          uint64_t address, void *data)
{
    (void)cpu;
    (void)address;
    (void)data;
    qemu_plugin_mem_value value = api_mem_get_value(info);
    if (value.type != QEMU_PLUGIN_MEM_VALUE_U32 || value.data.u32 < 4 ||
        value.data.u32 > 168 || (value.data.u32 < 16 && value.data.u32 != 4)) return;
    pace();
    mhz = value.data.u32;
    fraction = 0;
    if (!seen_rate[mhz]) {
        seen_rate[mhz] = true;
        fprintf(stderr, "D991 timing: %u MHz instruction budget active\n", mhz);
    }
}

static void translate(qemu_plugin_id_t id, struct qemu_plugin_tb *tb)
{
    (void)id;
    size_t count = api_tb_n_insns(tb);
    api_register_vcpu_tb_exec_cb(tb, block_executed, QEMU_PLUGIN_CB_NO_REGS,
                                (void *)(uintptr_t)count);
    for (size_t i = 0; i < count; ++i) {
        struct qemu_plugin_insn *insn = api_tb_get_insn(tb, i);
        if (api_insn_vaddr(insn) == D991_CLOCK_STORE_PC) {
            api_register_vcpu_mem_cb(insn, clock_written, QEMU_PLUGIN_CB_NO_REGS,
                                     QEMU_PLUGIN_MEM_W, NULL);
        }
    }
}

QEMU_PLUGIN_EXPORT int qemu_plugin_install(qemu_plugin_id_t id,
    const qemu_info_t *info, int argc, char **argv)
{
    (void)argc;
    (void)argv;
    if (!info->system_emulation || info->system.max_vcpus != 1) return -1;
    HMODULE executable = GetModuleHandleW(NULL);
#define LOAD(name) do {                                                        \
    FARPROC symbol = GetProcAddress(executable, "qemu_plugin_" #name);           \
    if (!symbol) return -1;                                                    \
    _Static_assert(sizeof(symbol) == sizeof(api_##name), "function sizes");     \
    memcpy(&api_##name, &symbol, sizeof(symbol));                               \
} while (0)
    LOAD(register_vcpu_tb_trans_cb);
    LOAD(register_vcpu_tb_exec_cb);
    LOAD(register_vcpu_idle_cb);
    LOAD(register_vcpu_mem_cb);
    LOAD(tb_n_insns);
    LOAD(tb_get_insn);
    LOAD(insn_vaddr);
    LOAD(mem_get_value);
#undef LOAD
    LARGE_INTEGER frequency;
    if (!QueryPerformanceFrequency(&frequency)) return -1;
    qpc_hz = (uint64_t)frequency.QuadPart;
    api_register_vcpu_tb_trans_cb(id, translate);
    api_register_vcpu_idle_cb(id, cpu_idle);
    return 0;
}
