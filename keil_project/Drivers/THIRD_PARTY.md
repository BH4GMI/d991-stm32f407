# 第三方依赖

本目录内的 CMSIS 和 HAL 文件来自以下官方开源仓库，均已固定到实际下载时的版本。

| 组件 | 版本或提交 | 上游地址 | 许可证 |
|---|---|---|---|
| ARM CMSIS Core | CMSIS Core(M) 5.0.5，CMSIS_5 `develop` 下载快照 | https://github.com/ARM-software/CMSIS_5 | Apache-2.0 |
| ST CMSIS Device F4 | V2.6.11，`a833f4af71410f25b01468f976560d7ff63a2fc9` | https://github.com/STMicroelectronics/cmsis_device_f4 | BSD-3-Clause |
| ST STM32F4 HAL Driver | V1.8.5 系列，`1f6451c3e07728b4c830744de380e56bf5bc0026` | https://github.com/STMicroelectronics/stm32f4xx_hal_driver | BSD-3-Clause |

许可证原文：

- `CMSIS/Core/LICENSE.txt`
- `CMSIS/Device/ST/STM32F4xx/LICENSE.md`
- `STM32F4xx_HAL_Driver/LICENSE.md`

工程保留 STM32F407 的 GNU Arm 头文件、启动模板和 HAL 源文件。版本表中的提交用于追溯完整上游内容，裁剪记录见[第三方来源与 STM32 SDK](../../docs/VENDOR_SOURCES.md)。
