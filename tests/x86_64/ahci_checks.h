#ifndef OPUS_AHCI_CHECKS_H
#define OPUS_AHCI_CHECKS_H

#include "x86_64/ahci.h"

#ifdef OPUS_TEST_SCRIN_REOPEN
/* Repeat the complete visit and check memory use between mounts. */
void ahci_checks_reopen(struct ahci_inventory *report, void (*probe)(void));
#else
struct disk_reader;
enum { SCRATCH_LBA = 16 };

/* Borrow a bounded sector until the next command. */
const char *ahci_read_sector(struct disk_reader *disk, uint64_t lba,
                             const volatile uint8_t **data);

#ifdef OPUS_TEST_WRITE
/* Write and flush the single authorized scratch sector. */
const char *ahci_write_scratch(struct disk_reader *disk, const uint8_t *data);
#endif

/* Run the selected F5 checks on the identified disk. */
const char *ahci_checks_run(struct disk_reader *disk,
                            struct ahci_inventory *report,
                            const char *out_of_range);
#endif

#endif
