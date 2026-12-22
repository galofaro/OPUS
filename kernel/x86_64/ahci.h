#ifndef OPUS_AHCI_H
#define OPUS_AHCI_H

#include "pci.h"
#ifdef OPUS_TEST_SCRIN_FAULT
#if !defined(OPUS_TEST_SCRIN_PUBLISH) || !defined(OPUS_TEST_SCRIN_UPDATE) || \
    defined(OPUS_TEST_SCRIN_DELETE) || defined(OPUS_TEST_SCRIN_EMPTY)
#error "Fault injection requires the isolated guarded A7 update"
#endif
#endif
#ifdef OPUS_TEST_SCRIN_FULL
#if !defined(OPUS_TEST_SCRIN_UPDATE) || !defined(OPUS_TEST_SCRIN_PAYLOAD) || \
    defined(OPUS_TEST_SCRIN_STORE) || defined(OPUS_TEST_SCRIN_PUBLISH) || \
    defined(OPUS_TEST_SCRIN_PUBLISHED) || defined(OPUS_TEST_SCRIN_DELETE) || \
    defined(OPUS_TEST_SCRIN_EMPTY)
#error "Full-disk test requires an isolated read-only replacement attempt"
#endif
#endif
#if defined(OPUS_TEST_SCRIN_DELETE) && \
    ((!defined(OPUS_TEST_SCRIN_PUBLISH) && !defined(OPUS_TEST_SCRIN_PUBLISHED)) || \
     defined(OPUS_TEST_SCRIN_EMPTY) || defined(OPUS_TEST_SCRIN_UPDATE))
#error "Deletion requires an isolated publication or verification build"
#endif
#if defined(OPUS_TEST_SCRIN_PUBLISH) || defined(OPUS_TEST_SCRIN_PUBLISHED)
#if !defined(OPUS_TEST_SCRIN_PAYLOAD) || defined(OPUS_TEST_SCRIN_STORE) || \
    (defined(OPUS_TEST_SCRIN_PUBLISH) && defined(OPUS_TEST_SCRIN_PUBLISHED))
#error "Publication requires a separate guarded payload build"
#endif
#endif
#if defined(OPUS_TEST_SCRIN_STORE) && !defined(OPUS_TEST_SCRIN_PAYLOAD)
#error "SCRIN store requires the payload diagnostic"
#endif
#if defined(OPUS_TEST_SCRIN_PAYLOAD) && !defined(OPUS_TEST_SCRIN_GUARD)
#error "SCRIN payload requires target preflight"
#endif
#ifdef OPUS_TEST_SCRIN_GUARD
#if !defined(OPUS_TEST_SCRIN) || !defined(OPUS_TEST_READ) || \
    !defined(OPUS_TEST_PCI) || defined(OPUS_TEST_SCRIN_PLAN) || \
    defined(OPUS_TEST_SCRIN_REOPEN) || defined(OPUS_TEST_SCRIN_SUCCESSOR)
#error "SCRIN target preflight requires an isolated Q35 read build"
#endif
#endif
#if defined(OPUS_TEST_SCRIN_BOUNDARY) && !defined(OPUS_TEST_SCRIN_REOPEN)
#error "The boundary check requires a fresh SCRIN visit per file"
#endif

#if defined(OPUS_TEST_SCRIN_REOPEN) && \
    (!defined(OPUS_TEST_SCRIN) || !defined(OPUS_TEST_READ))
#error "The reopen check requires the read-only SCRIN build"
#endif

#ifdef OPUS_TEST_AHCI_PORTS
#if !defined(OPUS_TEST_PCI) || !defined(OPUS_TEST_AHCI_REGS) || \
    defined(OPUS_TEST_READ) || defined(OPUS_TEST_WRITE) || \
    defined(OPUS_TEST_VERIFY) || defined(OPUS_TEST_MISSING) || \
    defined(OPUS_TEST_SCRIN)
#error "SATA port discovery requires the isolated AHCI register build"
#endif
#endif

#ifdef OPUS_TEST_SCRIN
#include "scrin.h"
#if defined(OPUS_TEST_WRITE) || defined(OPUS_TEST_VERIFY) || \
    defined(OPUS_TEST_MISSING)
#error "SCRIN must run separately from F5 diagnostics"
#endif
#endif

#if defined(OPUS_TEST_WRITE) && defined(OPUS_TEST_VERIFY)
#error "The F5c verifier must never include the writer"
#endif

#if defined(OPUS_TEST_MISSING) && \
    (defined(OPUS_TEST_WRITE) || defined(OPUS_TEST_VERIFY))
#error "The missing-disk diagnostic must run separately from F5c"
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
#ifdef OPUS_TEST_READ
    char serial[21];
    uint64_t sectors;
    uint32_t sector_bytes;
    int flush_ext;
#endif
};

struct ahci_inventory
{
#ifdef OPUS_TEST_SCRIN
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
#ifdef OPUS_TEST_READ
    struct ahci_io_stats stats;
    int target_missing;
    const char *io_error;
    const char *phase;
    unsigned target;
    unsigned matched;
    int range_rejected;
#endif
};

#ifdef OPUS_TEST_READ
/* Run the selected QEMU fixture check while the controller is mapped. */
void ahci_check_io(uintptr_t base, struct ahci_inventory *report);
#endif

/* Run the selected boot diagnostic with interrupts disabled. */
void ahci_probe(void);

/* Return the saved values after the temporary mapping has been removed. */
const struct ahci_inventory *ahci_inventory(void);

#endif
