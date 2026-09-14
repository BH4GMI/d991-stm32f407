#ifndef FATFS_DISKIO_H
#define FATFS_DISKIO_H

#include <stdbool.h>

/* f_mkfs() must be able to initialize a volume whose old FAT is damaged.
 * Keep this override explicit and scoped to the formatting transaction; a
 * normal mount still rejects an invalid FAT instead of writing to the card. */
void fatfs_diskio_set_format_mode(bool enabled);

#endif
