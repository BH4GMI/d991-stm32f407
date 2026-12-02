# 第三方来源与 STM32 SDK

## 正式构建需要的 STM32 文件

正式 F407、QEMU 固件及三个板级诊断目标使用 `keil_project/Drivers/` 中的 CMSIS Core、F407 设备头文件、启动模板、系统初始化和 HAL。HAL DMA 源码从原 STM32CubeF4 快照移入同一 HAL 目录，按原样保留；该目录中的 HAL 许可证与原快照相同。 [构建清单](../keil_project/CMakeLists.txt) · [HAL 与 CMSIS 来源和许可](../keil_project/Drivers/THIRD_PARTY.md)

完整 `_cube_f4/` 快照、其他 F4 型号的设备文件、旧 Keil 和 IAR 模板及未用的 CMSIS/HAL 头文件归档到同级 `D991_STM_archive/sdk-pruning/`。2026-12-02 的 GCC 专用裁剪位于该归档下的 `2026-12-02-gcc-only/`。仓库内 SDK 从 200 个文件、约 9.68 MB 减至 40 个文件、约 3.02 MB。保留的文件涵盖 Cortex-M4、STM32F407、GNU Arm 构建所需的 CMSIS/HAL 依赖及上游许可证。

若改用子模块或下载脚本，需固定 CMSIS Core、CMSIS Device 与 HAL 的兼容版本，并在 CI 和开发机上采用同一套获取步骤。 [STM32CubeF4 上游](https://github.com/STMicroelectronics/STM32CubeF4) · [HAL 版本配套说明](https://github.com/STMicroelectronics/stm32f4xx_hal_driver) · [随附许可](THIRD_PARTY_NOTICES.md)

## 上游检出记录

以下提交记录采集于 2026-09-05。
### 旧 keil_project/_cube_f4 快照（本地归档）
origin	https://github.com/STMicroelectronics/STM32CubeF4.git (fetch) [blob:none]
origin	https://github.com/STMicroelectronics/STM32CubeF4.git (push)
HEAD: 89e6d4466578bc9eab83de8fcd1e397ceb5e5cc9

## third_party/FreeRTOS-Kernel（本地归档）
origin	https://github.com/FreeRTOS/FreeRTOS-Kernel.git (fetch)
origin	https://github.com/FreeRTOS/FreeRTOS-Kernel.git (push)
HEAD: 0adc196d4bd52a2d91102b525b0aafc1e14a2386

## third_party/stm32cube_f4（本地归档）
origin	https://github.com/STMicroelectronics/STM32CubeF4.git (fetch) [blob:none]
origin	https://github.com/STMicroelectronics/STM32CubeF4.git (push)
HEAD: 89e6d4466578bc9eab83de8fcd1e397ceb5e5cc9

## pc_simulator/external/imgui
origin	https://github.com/ocornut/imgui.git (fetch)
origin	https://github.com/ocornut/imgui.git (push)
HEAD: 6d910d5487d11ca567b61c7824b0c78c569d62f0

