# 第三方依赖

本目录内的 CMSIS 和 HAL 文件来自以下官方开源仓库。版本号取自随附文件本身；完整的上游
提交固定在上游仓库，如需逐文件追溯请对照下表中的版本。

| 组件 | 版本 | 上游地址 | 许可证 | 许可证文件 |
|---|---|---|---|---|
| ARM CMSIS Core(M) | 5.6.0（`cmsis_version.h`） | https://github.com/ARM-software/CMSIS_5 | Apache-2.0 | `CMSIS/Core/LICENSE.txt` |
| ST CMSIS Device F4 | V2.6.11（`stm32f4xx.h`） | https://github.com/STMicroelectronics/cmsis_device_f4 | BSD-3-Clause | `CMSIS/Device/ST/STM32F4xx/LICENSE.md` |
| ST STM32F4 HAL Driver | V1.8.5（`Release_Notes.html`） | https://github.com/STMicroelectronics/stm32f4xx_hal_driver | BSD-3-Clause | `STM32F4xx_HAL_Driver/LICENSE.md` |

工程只保留 STM32F407 构建所需的头文件、模板和 HAL 源文件。实际参与编译的 HAL 源文件
（`stm32f4xx_hal_dma.c`、`stm32f4xx_hal_spi.c`、`stm32f4xx_hal_uart.c` 等）位于
`keil_project/_cube_f4`，与 `third_party/stm32cube_f4` 同属一个 STM32CubeF4 包
（`package.xml`：FW.F4.1.28.0，补丁 FW.F4.1.28.3）。

## 其他第三方组件

| 组件 | 版本锚点 | 上游地址 | 许可证 | 位置 |
|---|---|---|---|---|
| FreeRTOS-Kernel | V11.2.0（`History.txt`） | https://github.com/FreeRTOS/FreeRTOS-Kernel | MIT（`LICENSE.md`） | `third_party/FreeRTOS-Kernel` |
| FatFs | R0.12c（`src/00readme.txt`） | https://github.com/STMicroelectronics/STM32CubeF4（Middlewares/Third_Party/FatFs） | ChaN BSD 风格 + ST 版权（`LICENSE.md`） | `third_party/stm32cube_f4` |
| 字体 | 见 [`../../third_party/fonts/README.md`](../../third_party/fonts/README.md) | 各字体文件旁列出的上游项目 | OFL / MIT / 免费软件声明，逐项见字体 README | `third_party/fonts` |
| doom-nano | 本仓库未记录上游版本，固定提交见上游 | https://github.com/daveruiz/doom-nano | 移植源码记录 MIT 风格署名；仓库未随附许可证文本 | `driver/doom_nano` |
| GT21L16S2W 厂家库 | 供应商提供的 ARM32 二进制 | 见该目录 README | 未随二进制提供许可文本，使用前需向厂商确认 | `third_party/genitop/GT21L16S2W` |
| Dear ImGui | 1.92.5（`imgui.h`） | https://github.com/ocornut/imgui | MIT（`LICENSE.txt`） | `pc_simulator/external/imgui`（仅 QEMU 参考外壳使用） |

各组件目录内保留原始许可证文件；完整清单见
[`../../docs/THIRD_PARTY_NOTICES.md`](../../docs/THIRD_PARTY_NOTICES.md)。
