# Third-party notices

D991's own code is distributed under the [MIT license](../LICENSE). Bundled
third-party components retain their own terms.

- **D991 LCD reference.** Yanye's original article is licensed under Apache-2.0.
  D991 adapts the LCD findings and adds project-specific hardware and firmware
  notes. [Original article](https://www.cnblogs.com/yanye0xcc/p/16349783.html) ·
  [LCD notes](hardware/SCREEN_D991_LCD.md) ·
  [Circuit notes](hardware/LCD_PERIPHERAL_CIRCUIT.md) ·
  [Apache-2.0 license text](licenses/Apache-2.0.txt).
- **STM32CubeF4 and CMSIS.** See the [HAL and CMSIS notices](../keil_project/Drivers/THIRD_PARTY.md),
  the [SDK file and version inventory](VENDOR_SOURCES.md), and the
  [HAL license](../keil_project/Drivers/STM32F4xx_HAL_Driver/LICENSE.md). The ST bitmap tables have a
  [separate notice](../driver/third_party/stm32_fonts/LICENSE.md).
- **Fonts.** See the [font source and license notes](../third_party/fonts/README.md)
  for Zpix, Fusion Pixel, BoutiqueBitmap, STIX Two Math and the generated subsets.
  The preserved Cubic 11 notice is in
  [Cubic_11-OFL.txt](../third_party/fonts/fusion_pixel_12/Cubic_11-OFL.txt).
  The bundled VonwaonBitmap reference has no accompanying license text in this checkout.
- **GT21L16S2W vendor library.** The [vendor archive notes](../third_party/genitop/GT21L16S2W/README.md)
  describe the files and their provenance. The supplied library has no accompanying
  license text in this checkout.
- **Dear ImGui.** The optional Windows QEMU shell uses the MIT-licensed Dear ImGui
  checkout identified in the [vendor revision list](VENDOR_SOURCES.md). Its license
  is in the separate Dear ImGui checkout.
