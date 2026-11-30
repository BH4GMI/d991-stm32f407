# D991 内部 Flash 持久化

2026-11-19 烧录通过 Flash 布局检查，保留计算状态扇区 1/2。烧录和复位结果见 [维护交接](../DOCUMENTATION.md#验证与实机记录)。

D991 只有**一个持久化后端**：STM32F407 内部 Flash 扇区 1、2 的双槽日志。
2026-11 起固件删除全部 TF 卡相关内容（SD/SPI2、FatFs、24Cxx 模拟 EEPROM、程序包与
视频包扫描、扩展 KV、TF 字库与频率文件），ROM 扩展只剩内置应用，所以不再有
"扩展数据区"可写，也没有任何"卡未插入"的门禁或提示。

| 器件 | 用途 | 容量 | 地址 |
|---|---|---:|---|
| STM32F407 内部 Flash 扇区 1 | 计算器状态双槽日志（A） | 16 KiB | `0x08004000` |
| STM32F407 内部 Flash 扇区 2 | 计算器状态双槽日志（B） | 16 KiB | `0x08008000` |

## 扇区与槽位

`rust/crates/d991-storage/src/flash_storage.rs` 把存储层映射到上面两个物理扇区。扇区 0 保留向量表，
链接脚本把全部固件可加载段放在 `0x0800C000` 及以上；烧录使用 ELF 地址段，绝不擦除
扇区 1、2。扇区编号、地址与 16 KiB 大小依据
[RM0090](https://www.st.com/resource/en/reference_manual/rm0090-stm32f405415-stm32f407417-stm32f427437-and-stm32f429439-advanced-armbased-32bit-mcus-stmicroelectronics.pdf)。

两个物理扇区各划分为两个 8 KiB 快照窗口。每个窗口内统计扩展记录位于起始处，主计算记录
从偏移 1024 B 开始；每条记录的 magic 最后写入作为提交标记。先使用空窗口；窗口用满后
擦除不含最新有效记录的旧扇区，因此一个扇区可保留两代快照，擦除频率低于"每次保存都擦除"。

"清除计算数据"擦除两个扇区并写回默认状态；"清除全部数据"同样只作用于内部 Flash。
没有第二个后端，也没有跨介质的删除分支。

## 记录格式

核心接口为 `driver/calculator_storage.h` 与 `rust/crates/d991-storage`；F407 通过
`keil_project/Core/Src/main.c` 的 `internal_flash_read/erase_slot/program` 三个回调把
HAL Flash 操作交给 Rust 快照后端。

- 保存角度与计算状态、Ans、复数 Ans、A-F 变量、随机状态、统计数据、4 个向量、
  MatA-D 及 MatAns；每个矩阵最大 10 x 10。
- 存储格式版本 **9** 在记录末尾追加常态、计算和静默三档频率。v1–v8 记录仍可读取，
  缺少频率时分别使用 100、160、4 MHz。缺少 v8 对比度时使用 `0x25`（37）。
  旧记录升级后默认使用大字，在系统设置中切回标准后也会记住选择。
- 设置改动合并写入，在最后一次设置操作后约 750 毫秒保存。键盘关机、键盘软复位和进入
  ROM 扩展前会处理尚未写入的设置，启动在恢复设置后再处理已扫描的按键。
- CW 的矩阵 Decimal bank 由控制器运行期持有，按原机电源规则在关机/启动清空矩阵时释放，
  不向记录追加影子。矩阵跨应用保留、关机清除。
- 数据格式使用两个完整记录槽、generation 计数和 CRC32。掉电或最新记录损坏时回退到
  另一代；两代都无效时按"无记录"处理（`CALC_STORAGE_ERROR_FORMAT`），不是 IO 错误。
- 后端读失败的槽位被跳过，因此整片不可读同样表现为"无记录"。
- 写入前须成功检查两个扇区。一处读取失败就保留现有快照，不发起擦除或编程。
  如果启动从旧代次恢复，而重新读取时发现有更新的已提交记录，也拒绝按旧代次写入。

## 临时内存

保存路径很深：`calculator_storage_save_with_functions` → `serialize_engine` →
`write_flash_record`。统计尾部 848 B 记录与主记录共用一块 scratch，从
`CALC_STORAGE_RECORD_SCRATCH_SIZE` 取，**不得放在主栈上**（主栈预算 16,096 B 是硬约束）。
加载同理：先读整条记录到 scratch，再反序列化。

## 主机模拟

`pc_simulator` 的 QEMU 主板用 `calculator-flash.bin`（可执行文件同级目录）模拟内部
Flash 两个扇区：`internal_flash_read/program/erase` 直接读写这个文件的对应偏移，
因此本机也能验证双槽轮替、掉电中断与统计扩展。不存在 `tf_card/` 目录的依赖：
没有 TF 程序扫描，ROM 扩展只有内置「控制工程」。

回归覆盖四窗口轮替、主记录部分写入中断、统计数据扩展、清除与擦除频度、v7 记录读取
（对比度回落默认值）、从物理快照加载 v8 对比度，以及读失败和读恢复后的写入保护
（`driver/tests/test_calculator_engine.c`、`driver/tests/test_d991_flash_storage.c`）。真实板上的断电注入、磨损寿命与运行时擦写
阻塞仍待测；当前擦除/编程使用 HAL 同步路径。
