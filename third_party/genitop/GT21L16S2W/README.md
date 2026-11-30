# GT21L16S2W vendor API binary

`GT21L16S2W_vendor.lib` and its declarations are the vendor API files supplied
for the GT21L16S2W font ROM. The archive contains ARM EABI Thumb-1 code and
calls the application-provided `r_dat_bat()` routine for all ROM reads.

D991 only invokes the Unicode-to-GB2312 and 12 x 12 glyph APIs. The adapter in
`keil_project/Core/Src/gt21l16s2w_vendor_font.c` validates inputs before calling
the binary API and routes every read through the checked, read-only SPI3 driver.
No erase or write API is linked.

This vendor binary is specific to GT21L16S2W. Replace it only with a MindCraft
library generated for the same chip and the D991 ARM32 build configuration, then
repeat both the link test and the on-board glyph tests.

The supplied archive is marked Cortex-M0/base PCS and uses two-byte `wchar_t`.
Its public functions contain only byte arrays and integer parameters and do not
use floating-point or wide-character values, so those ABI differences do not
change any call made by D991. The GCC target therefore suppresses the linker's
attribute mismatch check for this archive; the Keil target links the untouched
vendor archive. A newly generated Cortex-M4F library should replace this copy
when MindCraft can generate one from the final project.
