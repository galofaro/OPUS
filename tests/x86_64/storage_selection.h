#ifndef OPUS_STORAGE_SELECTION_H
#define OPUS_STORAGE_SELECTION_H

/* The PCI reporter sees every selected storage experiment together. */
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
#if defined(OPUS_TEST_SCRIN_PAYLOAD) && !defined(OPUS_SCRIN_GUARD)
#error "SCRIN payload requires target preflight"
#endif
#ifdef OPUS_SCRIN_GUARD
#if !defined(OPUS_SCRIN) || !defined(OPUS_AHCI_IO) || \
    !defined(OPUS_PCI) || defined(OPUS_TEST_SCRIN_PLAN) || \
    defined(OPUS_TEST_SCRIN_REOPEN) || defined(OPUS_TEST_SCRIN_SUCCESSOR)
#error "SCRIN target preflight requires an isolated Q35 read build"
#endif
#endif
#if defined(OPUS_TEST_SCRIN_BOUNDARY) && !defined(OPUS_TEST_SCRIN_REOPEN)
#error "The boundary check requires a fresh SCRIN visit per file"
#endif

#if defined(OPUS_TEST_SCRIN_REOPEN) && \
    (!defined(OPUS_SCRIN) || !defined(OPUS_AHCI_IO))
#error "The reopen check requires the read-only SCRIN build"
#endif

#ifdef OPUS_TEST_AHCI_PORTS
#if !defined(OPUS_PCI) || !defined(OPUS_TEST_AHCI_REGS) || \
    defined(OPUS_AHCI_IO) || defined(OPUS_TEST_WRITE) || \
    defined(OPUS_TEST_VERIFY) || defined(OPUS_TEST_MISSING) || \
    defined(OPUS_SCRIN)
#error "SATA port discovery requires the isolated AHCI register build"
#endif
#endif

#ifdef OPUS_SCRIN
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

#endif
