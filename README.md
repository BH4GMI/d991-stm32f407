**English** | [中文](README.zh-CN.md)

# D991

D991 is a firmware for a home-built graphing calculator based on the STM32F407VGTX.
It drives a 192x64 monochrome LCD through an 8080 parallel bus, reads a 9x6 matrix
keypad, stores state and user programs on a FAT32 microSD card, and runs extension
programs in a small bytecode VM. The calculation engine covers the ten built-in
applications of a scientific calculator, and a port of doom-nano ships as a built-in
game.

D991 is an independent implementation. It is not a fork of, and is not affiliated
with, any calculator vendor or open-source firmware project. Third-party components
are reused unmodified and are listed under [Third-party components](#third-party-components).

## Hardware

| Item | Value |
|---|---|
| MCU | STM32F407VGT6, Cortex-M4F, 1 MiB Flash, 128 KiB SRAM, 64 KiB CCM |
| Display | 192x64 monochrome LCD, IST3020-compatible controller, 8080 parallel bus |
| Keypad | 9x6 matrix, internal pull-up inputs on the column lines |
| Storage | microSD over SPI2, FAT32 |
| Reserved, not populated | GT21L16S2W font chip, GC433-TC038 radio |
| Debug probe | any CMSIS-DAP (SWD); the tooling auto-detects a single attached probe |

The system clock defaults to 100 MHz and is configurable from 48 MHz to 168 MHz. This
board is not stable at 168 MHz and faults intermittently there, so 100 MHz is the
default and the highest validated setting is 160 MHz.

## Features

- Ten built-in applications: calculate, complex, base-N, matrix, vector, statistics,
  spreadsheet, equation/function, inequality and ratio.
- ClassWiz-style formula editor: fraction, power, root and integral templates,
  a cursor that tracks the structure nesting, and expression editing in place.
- Extension programs loaded from the microSD card in a sandboxed bytecode VM with
  capped memory, instruction and system-call budgets.
- Optional video playback from `VID0` packages, decoded natively as 1-bit RLE frames.
- Built-in DOOM (doom-nano port) rendered at up to 60 FPS with differential refresh.
- Chinese text rendered from a built-in 12x12 subset, with optional card-based fonts.

## Repository layout

```
driver/         Portable C core (engine, storage, VM, UI), board HAL adapters and host tests
keil_project/   Firmware build (GCC + Ninja), pin map, CubeF4 headers and HAL sources
rust/           Rust implementation of the portable core, exported as a C ABI static library
tools/          Build, flash, diagnose, font and video tooling
third_party/    Upstream dependencies, kept unmodified
datasheets/     Component datasheets used for the board design
assets/         Font and icon resources used by the firmware
docs/           Product documentation and images
pc_simulator/   Legacy QEMU harness; see the limitations below
```

## Build

Requirements:

- `arm-none-eabi-gcc` for the firmware, plus CMake 3.20 or newer and Ninja.
- Rust 1.94 or newer with the `thumbv7em-none-eabihf` target, for the portable core.
- A C toolchain for the host tests (GCC or MSVC).

The portable core is built from Rust into `libd991_ffi.a` and linked into both the
firmware and the host tests. CMake drives `cargo` automatically, so no manual Rust
step is needed. The C headers under `driver/` are the ABI contract between the two
sides.

```powershell
# Build and run the host regression suite, without touching hardware
powershell -NoProfile -ExecutionPolicy Bypass -File tools/d991.ps1 test

# Host tests plus the current firmware build; the gate before flashing
powershell -NoProfile -ExecutionPolicy Bypass -File tools/d991.ps1 preflight

# Build the firmware only
powershell -NoProfile -ExecutionPolicy Bypass -File tools/d991.ps1 build
```

## Flash and debug

```powershell
# Full preflight, then flash and reset into the new image
powershell -NoProfile -ExecutionPolicy Bypass -File tools/d991.ps1 build-flash

# Read the framebuffer and diagnostics over SWD; add -Open to show the image
powershell -NoProfile -ExecutionPolicy Bypass -File tools/d991.ps1 screen -Open

# Reset and resume without touching Flash
powershell -NoProfile -ExecutionPolicy Bypass -File tools/d991.ps1 reset
```

`flash` only writes the application image and never touches the bootloader. Pass
`-Uid <PROBE_UID>` when more than one debug probe is connected; with a single probe
the tooling selects it automatically.

## microSD card layout

```
/D991/FONTS/      Optional vector font files (*.vwf)
/D991/PROGRAMS/   Extension packages (*.BIN)
/Program/Fonts/   Legacy font path, still read for compatibility
/Data/            Saved calculator state
```

The card is formatted as FAT32. The firmware scans the card for extension packages at
startup when the device is powered on with `SHIFT` held; a plain power-on shows only
the built-in menu.

## Keys

- Menu `1`-`9`, `A` select the built-in applications; extension programs follow from `B`.
- Arrow keys repeat after 800 ms, first at 180 ms and then at 45 ms.
- `SHIFT` then menu opens settings; `SHIFT` at power-on enables microSD scanning.
- Video playback: arrows step back, speed up and slow down; `=` pauses; menu or `AC` exits.
- DOOM: `4`/`6` turn, `8` forward, `5` back, `=` fires, menu exits.

## Documentation

- [docs/PROJECT_STRUCTURE.md](docs/PROJECT_STRUCTURE.md) - what each part of the repository does
- [D991_HARDWARE_MANUAL.md](D991_HARDWARE_MANUAL.md) - board-level hardware reference
- [SCHEMATIC_QUICK_CONNECTION.md](SCHEMATIC_QUICK_CONNECTION.md) - connection and net reference
- [D991_PROGRAM_VM.md](D991_PROGRAM_VM.md) - extension package format and VM
- [TF_PROGRAM_ARCHITECTURE.md](TF_PROGRAM_ARCHITECTURE.md) - card layout and program loading
- [CALCULATOR_ENGINE.md](CALCULATOR_ENGINE.md) - calculation engine
- [CALCULATOR_STORAGE.md](CALCULATOR_STORAGE.md) - persistent state and storage format
- [UI_IMPLEMENTATION.md](UI_IMPLEMENTATION.md) - interface structure and layout rules
- [KEYPAD_LAYOUT.md](KEYPAD_LAYOUT.md) - key matrix coordinates and symbols
- [DYNAMIC_FREQUENCY.md](DYNAMIC_FREQUENCY.md) - clock configuration
- [DOOM_NANO.md](DOOM_NANO.md) - built-in game

## Limitations

- The board is not stable at 168 MHz and faults intermittently; 160 MHz is the highest
  validated clock and 100 MHz is the default. Operation at 168 MHz requires
  `VDD >= 2.7 V`.
- The GT21L16S2W font chip and the GC433-TC038 radio are routed on the board but the
  firmware does not initialize them.
- `pc_simulator/` is a legacy QEMU harness that has fallen behind the STM32F407
  firmware. It is not a validation target and does not prove on-device behavior.
- The STM32CubeF4 sources are split between `keil_project/Drivers` (CMSIS headers,
  startup files and HAL headers) and `keil_project/_cube_f4` (the compiled HAL driver
  sources), with FatFs under `third_party/stm32cube_f4`. This layout is historical.
- CCM and main SRAM are nearly full. Growing a task stack requires shrinking another
  one by the same amount.

## Third-party components

| Component | License | Location |
|---|---|---|
| FreeRTOS-Kernel | MIT | `third_party/FreeRTOS-Kernel` |
| STM32CubeF4 (CMSIS, HAL) | BSD-3-Clause | `keil_project/Drivers`, `keil_project/_cube_f4` |
| FatFs | BSD-style (ChaN) | `third_party/stm32cube_f4` |
| doom-nano | MIT-style | `driver/doom_nano` |
| Fonts (Zpix, Fusion Pixel 12px, VonwaonBitmap-12px, Cubic 11) | OFL / MIT | `third_party/fonts` |
| GT21L16S2W vendor library | see the component README | `third_party/genitop` |

License texts are kept next to each component. See
[docs/THIRD_PARTY_NOTICES.md](docs/THIRD_PARTY_NOTICES.md) for details.

## Contributing

See [CONTRIBUTING.md](CONTRIBUTING.md).

## License

MIT. See [LICENSE](LICENSE).
