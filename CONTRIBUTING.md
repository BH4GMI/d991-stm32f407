# Contributing

## Before you change anything

Read the documentation for the area you are touching. The product documentation lives
in the repository root, and `docs/PROJECT_STRUCTURE.md` maps each directory to its
responsibility.

The portable core of the calculation engine, storage layer, extension VM, memory pool,
input queue, system keys and IME is implemented in Rust and linked into both the
firmware and the host tests as a C ABI static library. The C headers under `driver/`
are the ABI contract between the two sides, and a host test locks the struct layouts
of both sides together. Change those modules in Rust.

Some C files under `driver/` carry the same names as the Rust modules
(`calculator_engine.c`, `calculator_storage.c`, `d991_program_*.c`, `d991_vm_services.c`,
`d991_memory_pool.c`, `d991_basic_ime.c`, `d991_system_keys.c`, `d991_input_queue.c`,
`d991_native_package.c`, `d991_native_runtime.c`). They are behaviour references and
take part in no build. Editing them changes nothing that ships.

## Toolchain

- `arm-none-eabi-gcc` for the firmware, CMake 3.20 or newer and Ninja.
- Rust 1.94 or newer with the `thumbv7em-none-eabihf` target.
- A host C toolchain (GCC or MSVC) for the C tests.
- Python 3 with `pyocd` for flashing and SWD diagnostics.

CMake locates `cargo` under `%USERPROFILE%\.cargo\bin`, so no Rust build step is
needed by hand.

## Commands

Run everything through `tools/d991.ps1` from the repository root.

```powershell
# Read-only: workspace, firmware and test build status
powershell -NoProfile -ExecutionPolicy Bypass -File tools/d991.ps1 status

# Build and run the host regression suite; never touches the MCU
powershell -NoProfile -ExecutionPolicy Bypass -File tools/d991.ps1 test

# Host tests plus the current firmware build; the gate before flashing
powershell -NoProfile -ExecutionPolicy Bypass -File tools/d991.ps1 preflight

# Build the firmware only
powershell -NoProfile -ExecutionPolicy Bypass -File tools/d991.ps1 build
```

Firmware commands run at 10 MHz SWD and never touch the bootloader. With more than one
debug probe attached, pass `-Uid <PROBE_UID>`; with a single probe the tooling selects
it automatically.

## Making a change

1. Read the current content of the files you are about to edit.
2. Make the smallest correct change at the layer where the problem originates, rather
   than at the call site where it shows up.
3. Keep the ABI contract intact. If a struct or enum layout must change, update the C
   header, the Rust side and the host ABI test together.
4. Run the host regression suite. Every change must keep it green.
5. Update the documentation that describes the behaviour you changed.
6. Keep your commit focused: one concern per commit, with a message that says what the
   change makes true.

## Tests

`driver/tests` holds the host regression suite, driven by CTest. The suite runs without
hardware and is the primary correctness gate. When you fix a defect, add a test that
fails before the fix and covers the root cause rather than the visible symptom.

The test build directory is generated and is not tracked.

## Coding conventions

- C: C11, no warnings tolerated in the test build.
- Rust: `no_std` for the firmware build; floating-point and formatted output go through
  `extern "C"` to the same platform libc/libm as the C baseline so results match
  bit for bit.
- Keep enums matched to the platform width; the firmware and the host do not pack them
  the same way.

## Reporting a defect

Include what you expected, what happened, the smallest input that reproduces it, and
the firmware build or commit you observed it on. Hardware reports are most useful with
the board revision and the measured supply voltage, since the board is sensitive to
`VDD` above 160 MHz.
