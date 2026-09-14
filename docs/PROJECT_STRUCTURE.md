# Project structure

```
D991_STM/
├── driver/          Portable C core, board HAL adapters and host tests
├── keil_project/    Firmware build (GCC + Ninja), pin map, CubeF4 headers and HAL sources
├── rust/            Rust implementation of the portable core, exported as a C ABI static library
├── tools/           Build, flash, diagnose, font and video tooling
├── third_party/     Upstream dependencies, kept unmodified
├── datasheets/      Component datasheets used for the board design
├── assets/          Font and icon resources the firmware embeds
├── docs/            Product documentation and images
└── pc_simulator/    Legacy QEMU harness; not a validation target
```

## driver/

The portable part of the firmware: C11 modules with no MCU SDK dependency, shared
by the STM32F407 firmware and the host test build.

- `calculator_controller.*`, `calculator_formula.*`, `calculator_ui*.c/h` — UI state
  and layout, formula rendering and the text engine.
- `calculator_engine.*`, `calculator_storage.*` — behaviour references for the
  Rust-implemented engine and storage layer. They are not part of any build; the
  live implementation is in `rust/crates/d991-engine` and `rust/crates/d991-storage`.
- `d991_lcd.*`, `d991_keypad.*`, `d991_sd_spi.*`, `d991_psram.*` — display,
  matrix keypad, SPI microSD and PSRAM drivers.
- `d991_program_*.c/h`, `d991_vm_services.*`, `d991_memory_pool.*` — extension
  package format, bytecode VM, registry and runtime; also behaviour references,
  with the live implementation in `rust/crates/d991-vm`.
- `d991_native_*` — native (C ABI) extension packages, adapters and task.
- `d991_basic_ime.*`, `d991_system_keys.*`, `d991_input_queue.*` — input method,
  system key filter and key event queue.
- `*_stm32f407_hal.*` — board-level GPIO/peripheral adapters for the F407.
- `gt21l16s2w.*`, `gt21l16s2w_font.*` — reserved font ROM driver and provider.
- `doom_nano/` — built-in doom-nano port and its extracted data assets.
- `tests/` — host regression suite (CMake + CTest) driving the portable modules.
- `third_party/stm32_fonts/` — ST font tables with their license file.

Several core modules are implemented in Rust under `rust/crates/`. Their C headers
in `driver/` remain the ABI contract between the Rust and C sides; the host test
`driver/tests/test_abi_layout.c` locks the struct layouts.

## keil_project/

Everything needed to build and flash the firmware.

- `Core/Src/`, `Core/Inc/` — firmware entry points, board setup, RTOS tasks, TF
  program loader, SWD bridge and the standalone LCD test targets.
- `CMakeLists.txt`, `arm-none-eabi-toolchain.cmake` — CMake + Ninja build with the
  GNU Arm toolchain; also drives `cargo` for the Rust static library.
- `_cube_f4/` — the STM32CubeF4 HAL driver sources that are actually compiled.
- `Drivers/` — CMSIS Core/Device headers, startup files and STM32F4 HAL headers.
- `D991_F407.uvprojx`, `D991_LCD_TEST.uvprojx`, `D991_LCD_IO_TOGGLE.uvprojx` —
  Keil MDK projects; the two `D991_LCD_*` targets are minimal hardware test images.
- `STM32F407VGTx_FLASH.ld`, `D991_F407.sct`, `openocd_d991.cfg` — linker scripts
  and debug-probe configuration.
- `gcc_ninja*/`, `Objects*/`, `Listings*/`, `DebugConfig/` — generated build output,
  not source.

## rust/

The portable core reimplemented in Rust and exposed through one C ABI static library.

- `crates/d991-engine`, `crates/d991-storage`, `crates/d991-vm`, `crates/d991-ui` —
  the four functional crates.
- `crates/d991-ffi` — aggregates them into `libd991_ffi.a`, plus the panic handler
  and the ABI layout probe.
- `Cargo.toml`, `Cargo.lock`, `.cargo/` — workspace and target configuration.
- `target/` — generated build output.

## tools/

Command-line and GUI tooling around the firmware.

- `d991.ps1` — single entry point for `status`, `test`, `preflight`, `build`,
  `build-flash`, `reset`, `screen`, `measure-lcd`, `layout-preview` and `format-tf`.
- `swd_*.py`, `dump_d991_swd.py`, `inject_d991_key.py`, `measure_*.py` — SWD
  diagnostics, TF upload/format, key injection and timing measurement.
- `video_generator.py`, `convert_video_resource.py`, `build_video_bin.py`,
  `inspect_video_tiff.py` — video resource generation and packaging.
- `generate_zh_font.py`, `gen_*font*.py`, `build_vonwaon_font.py`,
  `check_zh_font_coverage.py` — font subset generation and coverage checks.
- `import_*`, `create_*lcd_target*.ps1`, `copy_lcd_test_to_desktop.ps1` — LCD test
  project generation and asset import.

## third_party/

Upstream dependencies kept byte-for-byte as downloaded, each with its license file.

- `FreeRTOS-Kernel/` — RTOS kernel (MIT).
- `stm32cube_f4/` — STM32CubeF4 package, including the FatFs middleware.
- `fonts/` — Zpix, Fusion Pixel 12px (with Cubic 11) and VonwaonBitmap-12px sources.
- `genitop/GT21L16S2W/` — vendor API binary and header for the reserved font ROM.

See [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md) for licenses and locations.

## datasheets/

Vendor datasheets and extracted page text used while designing the board: the
IST3020 LCD controller, GT21L16S2W font ROM and ST7565P for comparison.

## assets/

Source resources the firmware and tooling embed: `fonts/ascii` (generated ASCII
dot tables), `fonts/vonwaon` (the VWF card font) and `ui/` (menu icons, extension
menu bitmaps and preview images).

## docs/

Product documentation and images: this file, `THIRD_PARTY_NOTICES.md`,
`images/lcd/` (bus, FPC and pump diagrams) and `images/ui/` (interface screenshots).

## pc_simulator/

A QEMU-based host harness with a Dear ImGui shell in `external/imgui`. It does not
track the current F407 firmware (`main.c`, STM32 HAL, TF SPI, real keypad scan and
extension paths are not synchronized), so it is a legacy reference and not a
validation target for this firmware.
