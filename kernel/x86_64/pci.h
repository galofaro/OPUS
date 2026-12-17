#ifndef OPUS_PCI_H
#define OPUS_PCI_H

#include <stdint.h>

struct pci_address
{
    uint8_t bus;
    uint8_t device;
    uint8_t function;
};

/* Read an aligned PCI register. Invalid fields return UINT32_MAX without I/O.
 * Call only from the boot CPU outside interrupt handlers. */
uint32_t pci_read_config32(uint8_t bus, uint8_t device,
                           uint8_t function, uint8_t offset);

/* On the boot CPU outside interrupts, find the first bus 0 function with
 * the given 24-bit class, subclass and programming interface. Return 1
 * on success or 0 without changing the result on failure. */
int pci_find_class(uint32_t class_code, struct pci_address *result);

#endif
