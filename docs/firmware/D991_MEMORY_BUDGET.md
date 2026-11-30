# D991 memory budget

## Latest F407 link

Source: `keil_project/gcc_ninja_windows/D991_F407.map` after `tools/d991.ps1 preflight`.

| Region | Current use | Budget / remaining |
|---|---:|---:|
| Main SRAM | `.data`, main `.bss`, and startup stack | 128 KiB total |
| Reserved startup stack | 16,096 B (`_Min_Stack_Size = 0x3ee0`) | unchanged |
| Main SRAM after `.data`, `.bss`, and reserved stack | 47,488 B free | 8 KiB minimum |
| CCM | 40,960 B used | 24,576 B free of 64 KiB |
| Extension arena | 40 KiB | native code shares the single startup stack |
| Internal memory pool | 32 KiB | internal SRAM allocator for numeric jobs, storage scratch and runtime fallback |

## Allocation owners

The current allocator uses internal SRAM. The sections below retain allocation and VM history. Build and hardware validation are recorded in [validation records](../DOCUMENTATION.md#验证与实机记录).

Rust `d991-vm::memory_pool` now exposes additive `d991_memory_alloc_owned()` and
`d991_memory_pool_owner_stats()` APIs. Existing `d991_memory_alloc()` remains ABI
compatible and tags allocations as `UNSPECIFIED`. Named owner classes are
`NUMERIC_JOB`, `STORAGE`, `EXTENSION_RUNTIME`, `EXTENSION_VIEW` and
`PROGRAM_API`. Every live object stores the owner ID alongside its requested
size and allocated page count; the owner byte occupies the existing alignment
tail in the 16-byte C/Rust object layout, which remains locked by
`abi_layout_tests`.

The firmware tags numeric-job contexts, storage scratch, extension runtime
objects, extension LaTeX/document views and VM program allocations. Every
100 ms, the main loop checks the allocation generation and the two byte totals.
It scans the object table only when one of these values has changed. It publishes
current internal/external allocated bytes and live allocation count per owner into
`d991_debug_memory_pool_owner_internal`,
`d991_debug_memory_pool_owner_external` and
`d991_debug_memory_pool_owner_allocations`. The existing aggregate current and
high-water counters remain authoritative for total pool peaks. The matching-ELF
SWD report (`tools/dump_d991_swd.py`) prints all six owner slots. Owner
attribution does not include extension contexts placed in the dedicated CCM
execution region, whose lifetime is tracked by `runtime_memory_in_ccm`.
`memory_pool_tests` checks that owner current-use returns to zero after release,
duplicate release is rejected, and aggregate high-water survives the release.

The 1,024-word Display task stack remains 4 KiB and was moved from CCM to main
SRAM. This preserved every task's stack size and reserved 4 KiB of CCM for
subsequent CW calculation workspaces. Input, Storage, Native, Legacy and Idle
stacks remain in `.ccm_noinit`; the 4 KiB video decode buffer remains in main
SRAM. The current map and `tools/check_memory_layout.py` output are authoritative.

The 2026-11-11 control rework found the old 384-word Native stack smaller than
the eigenvector function's own call frame. Native now has 2,048 words (8 KiB),
including on F407. The CCM extension arena changes from 48 to 40 KiB to pay for
that increase; the other task stacks and 16,096-byte startup stack are unchanged.
The final CCM reserve increases to 5,632 bytes. The memory gate additionally checks
the named Native stack section is at least 8 KiB. The control context has a 40 KiB
compile-time bound and reuses algorithm/formula scratch; it is released on exit.
Legacy TF programs requesting more than 40 KiB RAM now fail the runtime capacity
check. ROM control does not require the old 48 KiB CONTROL.BIN package.

The LaTeX document context occupied 9,352 B in static `.bss`. It is now allocated
from the internal memory pool on first VM LaTeX use and released when the extension
runtime is reset. If that shared pool cannot satisfy the request, the VM call returns
its existing failure value; it does not raise a CW foreground dialog.

Calculation history retains up to eight expression/result pairs, with each
result snapshot bounded to 71 visible bytes. That cache shares a scratch union
with the matrix/vector display snapshot and 60 table-verification result values.
Those states belong to mutually exclusive app contexts: HOME clears calculation
history, app switches drop table rows, and matrix snapshots are used only in
their editors. This avoids adding permanent buffers to constrained main SRAM.

SOLVE, integration, differentiation, summation, and product jobs query the shared
numeric context size and alignment from the engine ABI, then allocate one context
from the internal pool for the duration of the job. The context is released after
completion, error, or cancellation. The calculator controller no longer reserves
the old fixed 736-byte context in static main SRAM. A failed allocation is reported
as a capacity error before the numeric job starts or changes calculator state.
The context size also includes a 21-entry decimal result-node tail, so a sequence
of independent calculations retains typed intermediate results without using
controller `.bss` or formatting them through display text. Host replay and frame
generation use a host allocator; F407 uses the locked internal pool allocator.
Each Legacy loop advances one Newton iteration, integral interval, derivative
refinement, or sum/product term. No task stack is reduced.

The compatibility Decimal determinant API needs 16 elimination cells (640
bytes); the CW UI now evaluates Det through the matrix expression context below.
Each vector calculation (`+`, `-`, scalar `*`, cross product,
`DotP`, `Abs`, `UnitV`, and `AngleV`) obtains six Decimal cells (240 bytes)
from the owned workspace allocator and releases them before committing typed
VctAns/Ans. They add no permanent `.bss`; bounded Decimal scalar temporaries
and three-component result arrays remain in the calculation call frames, while
the six-cell workspaces stay in the owner-managed pool.
allocation failure returns a capacity error before changing Ans or VctAns.

The CW matrix expression evaluator now owns a queried opaque context below
10 KiB (12 typed 4x4 operand slots plus 48 Decimal scratch cells). The Legacy
task allocates it through the same NUMERIC_JOB owner, reads/export-validates the
final result, and releases it on every success/error path. No matrix parsing or
elimination array is placed on the task stack; the context is initialized in
caller memory. Direct typed matrix operations can instead use 48 caller-supplied
Decimal cells (1,920 bytes). The controller no longer carries multiple 10x10
temporary matrices for repeated powers. Pool exhaustion preserves Ans/MatAns.
The larger temporary peak still needs board measurements with concurrent
Storage activity; no task stack or CCM reserve was reduced to accommodate it.

CW matrix values additionally use a lazy compact state bank (1,624 bytes plus
the allocator prefix, 1,632 bytes on F407). It retains MatA-D and MatAns Decimal
values across calculations/app switches, and is released on power cleanup,
settings/data or full reset, and controller deinit. MatAns alone is invalidated
on leaving Matrix. The original release callback/context is saved in the prefix,
so changing the calculation workspace allocator does not misroute its release.
Host allocation-failure tests distinguish the transient expression context and
this retained bank and verify both return to zero on reset/deinit. The existing
link at that earlier milestone left 8,384 bytes main SRAM; the added controller pointer uses existing
padding, and no fixed matrix bank was added to .bss or CCM. Scalar reset snapshots
add 400 bytes of bounded local Decimal state to that reset call frame; runtime
stack high-water and the combined pool peak remain board acceptance items.

## Verification limits

The link confirms static region fit and the reserved stack size. It does not confirm
runtime stack high-water or concurrent pool peaks on the board. These remain required
for F407 acceptance after the image is installed and exercised. Do not reduce task
stacks to recover space; pool allocation failures must remain bounded and recoverable.

The linker emits newlib's `crtn.o` GNU-stack note warning. The firmware has no host
process stack or executable-memory policy; this metadata does not alter STM32F407
execution. The previous `_fstat`, `_getpid`, `_isatty`, and `_kill` warnings came from
newlib fallback stubs. `stm32_syscalls.c` now supplies the bare-metal character-device
and process stubs; the F407 link no longer reports those missing syscall warnings.
Formatted `printf` output still uses `_write`, which intentionally discards bytes.

`python tools/capture_cw_baseline.py` reruns the required preflight and stores its
complete log plus the workspace source hashes, Git revision/status, resource lines,
and exact ELF/HEX hashes in `reports/fx991cw/`. The snapshot excludes generated build,
preview and report outputs from the source inventory.
