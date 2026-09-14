# GT21L16S2W vendor API binary

`GT21L16S2W_vendor.lib` and `GT21L16S2W_vendor.h` are the vendor API files supplied
for the GT21L16S2W font ROM. The archive contains ARM EABI Thumb-1 code and calls
the application-provided `r_dat_bat()` routine for all ROM reads.

The GT21L16S2W is a hardware-reserved option on the D991 board: its SPI3 bus
(PA7, PC10-PC12) is routed but the production STM32F407 firmware does not
initialize it, and neither the GNU/CMake build nor the Keil project compiles or
links this archive. Chinese text is rendered from the firmware's built-in 12 x 12
subset. The adapter in `keil_project/Core/Src/gt21l16s2w_vendor_font.c` is kept as
the integration point should the chip be populated later; it validates inputs
before calling the binary API and routes every read through the checked, read-only
SPI3 driver. No erase or write API is used.

The supplied archive is marked Cortex-M0/base PCS and uses two-byte `wchar_t`.
Its public functions contain only byte arrays and integer parameters and do not
use floating-point or wide-character values, so those ABI differences do not
change any call made by D991.

## License

No license text or license file was supplied with this binary or its header, and
nothing in the archive identifies a license. The applicable terms are therefore
unknown: check with the vendor (Genitop / MindCraft) before redistributing this
file or shipping it in a product. The archive is kept in this repository only as
the vendor-supplied reference for the reserved font chip.

See [`docs/THIRD_PARTY_NOTICES.md`](../../../docs/THIRD_PARTY_NOTICES.md) for the
project-wide list of third-party components.
