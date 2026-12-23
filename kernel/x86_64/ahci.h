#ifndef OPUS_AHCI_H
#define OPUS_AHCI_H

#include "pci.h"

#ifdef OPUS_SCRIN
#include "scrin.h"
#endif

#if defined(OPUS_SCRIN_GUARD) && \
    (!defined(OPUS_SCRIN) || !defined(OPUS_AHCI_IO) || !defined(OPUS_PCI))
#error "Guarded SCRIN requires PCI, AHCI I/O and SCRIN"
#endif

enum
{
    AHCI_Q35_PORTS = 6,
    AHCI_SELECTED_PORTS = 2,
    AHCI_PORT_BASE = 0x100,
    AHCI_PORT_STRIDE = 0x80,
    AHCI_POLL_LIMIT = 1000000
};

struct ahci_io_stats
{
    unsigned longest_wait;
    unsigned identify_commands;
    unsigned block_commands;
};

struct ahci_port
{
    uint32_t status;
    uint32_t signature;
#ifdef OPUS_TEST_AHCI_PORTS
    unsigned number;
    int signature_read;
#endif
#ifdef OPUS_AHCI_IO
    char serial[21];
    uint64_t sectors;
    uint32_t sector_bytes;
    int flush_ext;
#endif
};

struct ahci_inventory
{
#ifdef OPUS_SCRIN
    struct scrin_volume volume;
#ifdef OPUS_TEST_SCRIN_REOPEN
    unsigned completed_reads;
#endif
#endif
    struct pci_address address;
    uint32_t identity;
    uint32_t class_code;
    uint32_t bar5;
#ifdef OPUS_TEST_AHCI_REGS
    /* Saved register values in CAP, GHC, PI and VS order. */
    uint32_t capabilities;
    uint32_t control;
    uint32_t implemented;
    uint32_t version;
#ifdef OPUS_TEST_AHCI_PORTS
    /* Only the two selected ports, indexed by snapshot position. */
    struct ahci_port selected[AHCI_SELECTED_PORTS];
#endif
#else
    uint32_t implemented;
    struct ahci_port ports[AHCI_Q35_PORTS];
#endif
    const char *error;
#ifdef OPUS_AHCI_IO
    struct ahci_io_stats stats;
    int target_missing;
    const char *io_error;
    const char *phase;
    unsigned target;
    unsigned matched;
    int range_rejected;
#endif
};

#ifdef OPUS_AHCI_IO
/* Access the selected disk while the controller is mapped. */
void ahci_check_io(uintptr_t base, struct ahci_inventory *report);
#endif

/* Probe the controller with interrupts disabled. */
void ahci_probe(void);

/* Return the saved values after the temporary mapping has been removed. */
const struct ahci_inventory *ahci_inventory(void);

#endif
