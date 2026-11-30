# Project structure

The [documentation index](DOCUMENTATION.md) lists the current subsystem references.
Firmware integration and board targets live in [keil_project](../keil_project/README.md). The pinned CMSIS/HAL inputs and how to trim the SDK checkout are described in [vendor sources](VENDOR_SOURCES.md).
Find C interfaces and host regression tests in [driver](../driver/README.md), the portable core in [rust](../rust/README.md), and the QEMU application in [pc_simulator](../pc_simulator/README.md).

See [C 与 Rust 的分工](DOCUMENTATION.md#c-与-rust-的分工) for the firmware language boundary and how GitHub calculates the language bar.
