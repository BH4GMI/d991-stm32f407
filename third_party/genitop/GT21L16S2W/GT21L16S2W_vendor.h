#ifndef GT21L16S2W_VENDOR_H
#define GT21L16S2W_VENDOR_H

extern unsigned char r_dat_bat(unsigned long address, unsigned long byte_long,
                               unsigned char *data);

#define ASCII_5X7  1
#define ASCII_7X8  2
#define ASCII_6X12 4
#define ASCII_8X16 5
#define ASCII_12_A 11
#define ASCII_16_A 13

unsigned char ASCII_GetData(unsigned char ascii_code, unsigned long ascii_kind,
                            unsigned char *data);
void gt_12_GetData(unsigned char msb, unsigned char lsb, unsigned char *data);
void gt_16_GetData(unsigned char msb, unsigned char lsb, unsigned char *data);
void GB_EXT_612(unsigned short font_code, unsigned char *data);
void GB_EXT_816(unsigned short font_code, unsigned char *data);
unsigned char UnicodeToGB2312(unsigned char *source, unsigned char *destination);
unsigned long Gb2311ToIndex(unsigned char *code);
unsigned char GB2312ToUnicode(unsigned char *source, unsigned char *destination);

#endif
