#ifndef OPUS_PCI_H
#define OPUS_PCI_H

#include <stdint.h>

/* Read an aligned PCI register. Invalid fields return UINT32_MAX without I/O.
 * Call only from the boot CPU outside interrupt handlers. */
uint32_t pci_read_config32(uint8_t bus, uint8_t device,
                           uint8_t function, uint8_t offset);

#endif
