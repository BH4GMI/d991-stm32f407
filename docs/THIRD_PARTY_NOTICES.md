# Third-party notices

D991 is an independent firmware. It is not a fork of, and is not affiliated with,
any calculator vendor or open-source firmware project. The components below are
reused unmodified and are statically linked or bundled as noted. Where a component
was supplied without a license text, that is stated explicitly instead of guessing
a license.

The D991 firmware itself is MIT-licensed; see [`../LICENSE`](../LICENSE).

## FreeRTOS-Kernel

- Version: V11.2.0
- Source: https://github.com/FreeRTOS/FreeRTOS-Kernel
- License: MIT
- License text: `third_party/FreeRTOS-Kernel/LICENSE.md`
- Location: `third_party/FreeRTOS-Kernel`, linked into the firmware

## STM32CubeF4 (CMSIS, HAL, FatFs)

- Version: STM32CubeF4 FW.F4.1.28.0 (patch FW.F4.1.28.3), HAL driver V1.8.5,
  CMSIS Core(M) 5.6.0, CMSIS Device F4 V2.6.11
- Source: https://github.com/STMicroelectronics/STM32CubeF4
- Licenses: BSD-3-Clause for the STM32F4 HAL and device headers, Apache-2.0 for
  ARM CMSIS Core
- License texts:
  - `third_party/stm32cube_f4/LICENSE.md`
  - `keil_project/Drivers/CMSIS/Core/LICENSE.txt`
  - `keil_project/Drivers/CMSIS/Device/ST/STM32F4xx/LICENSE.md`
  - `keil_project/Drivers/STM32F4xx_HAL_Driver/LICENSE.md`
  - `third_party/stm32cube_f4/Middlewares/Third_Party/FatFs/LICENSE.md`
- Location: CMSIS headers and startup files in `keil_project/Drivers`; compiled HAL
  sources in `keil_project/_cube_f4`; FatFs middleware in
  `third_party/stm32cube_f4`

## FatFs

- Version: R0.12c
- Source: ChaN FatFs, as distributed in STM32CubeF4
  (https://github.com/STMicroelectronics/STM32CubeF4, `Middlewares/Third_Party/FatFs`)
- License: ChaN BSD-style license; copyright (c) 2015 ChaN and (c) 2019
  STMicroelectronics
- License text: `third_party/stm32cube_f4/Middlewares/Third_Party/FatFs/LICENSE.md`
- Location: `third_party/stm32cube_f4`; compiled into the firmware

## Fonts

### Zpix

- Source: https://github.com/SolidZORO/zpix-pixel-font
- License: free for personal and education projects; commercial products require a
  paid license. The bundled terms also prohibit modification, conversion or
  splitting of the font.
- License text: `third_party/fonts/zpix/README.md`
- Location: `third_party/fonts/zpix/zpix.bdf`. Zpix is not converted, subset or
  embedded into the firmware.

### Fusion Pixel 12px

- Source: https://github.com/TakWolf/fusion-pixel-font
- License: SIL Open Font License 1.1 for the font, MIT for the repository code
- License texts: `third_party/fonts/fusion_pixel_12/LICENSE-OFL`,
  `third_party/fonts/fusion_pixel_12/LICENSE-MIT`
- Location: `third_party/fonts/fusion_pixel_12`

### Cubic 11

- Source: the bundled notice names the Cubic 11 Project Authors; no repository URL
  is recorded in this checkout
- License: free-software notice — permission is granted to use, copy and distribute
  the fonts, with or without modification, commercially or non-commercially, with
  no warranty. The same file carries the M+ BITMAP FONTS and JF Dot M+H 12
  copyright notices.
- License text: `third_party/fonts/fusion_pixel_12/Cubic_11-OFL.txt`
- Location: `third_party/fonts/fusion_pixel_12/Cubic_11.ttf` and `.woff2`

### VonwaonBitmap-12px

- Source: not recorded in this checkout
- License: no license file is bundled with this font. The font metadata records
  `Copyright (c) 2021 Haoyu Qiu` and version 1.00; the applicable terms should be
  confirmed with the upstream font project before redistribution.
- Location: `third_party/fonts/vonwaon/VonwaonBitmap-12px.ttf`, and the generated
  card font `assets/fonts/vonwaon/VonwaonBitmap12.vwf`

### ST font tables

- Source: STMicroelectronics STM32CubeF4 utilities
- License: BSD-3-Clause, copyright (c) 2014 STMicroelectronics
- License text: `driver/third_party/stm32_fonts/LICENSE.md`
- Location: `driver/third_party/stm32_fonts`

## doom-nano

- Source: https://github.com/daveruiz/doom-nano
- License: the port sources record an MIT-style attribution to the upstream
  project; no upstream license text is bundled in this repository. Confirm the
  upstream terms before redistribution.
- Location: `driver/doom_nano` (game logic and data assets), built into the firmware
  as the `DOOM` menu entry

## GT21L16S2W vendor library

- Source: vendor-supplied binary for the GT21L16S2W font ROM (Genitop / MindCraft)
- License: no license text or license file was supplied with the binary or its
  header, and nothing in the archive identifies a license. The applicable terms are
  unknown; confirm them with the vendor before redistributing this file or shipping
  it in a product.
- Location: `third_party/genitop/GT21L16S2W`. The chip is a hardware-reserved
  option and the production firmware does not initialize it; the archive is not
  compiled or linked by either build.

## Dear ImGui

- Version: 1.92.5
- Source: https://github.com/ocornut/imgui
- License: MIT, copyright (c) 2014-2025 Omar Cornut
- License text: `pc_simulator/external/imgui/LICENSE.txt`
- Location: `pc_simulator/external/imgui`, used only by the legacy QEMU simulator
  shell and not by the STM32F407 firmware
