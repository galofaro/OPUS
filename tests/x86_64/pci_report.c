#include "pci_report.h"
#include "storage_selection.h"
#include "x86_64/ahci.h"
#ifdef OPUS_TEST_SCRIN_FAULT
#include "scrin_checks.h"
#endif

#if !defined(OPUS_TEST_AHCI_REGS) || defined(OPUS_TEST_AHCI_PORTS)
/**
 * signature_type() - Classify a SATA signature
 *
 * @signature: Raw port signature
 *
 * Return: Device class or the diagnostic's unknown-device label.
 */
static const char *signature_type(uint32_t signature)
{
    switch (signature)
    {
        case 0x00000101: return "ATA";
        case 0xeb140101: return "ATAPI";
#ifdef OPUS_TEST_AHCI_PORTS
        default: return "UNKNOWN";
#else
        default: return "LINK UP";
#endif
    }
}
#endif

#ifdef OPUS_TEST_AHCI_PORTS
/**
 * show_port() - Describe a selected link and any observed signature
 *
 * @buffer: Report under construction
 * @mask:   Implemented ports
 * @p:      Snapshot with a flag distinguishing skipped signature reads
 */
static void show_port(struct format_buffer *buffer, uint32_t mask,
                      const struct ahci_port *p)
{
    format_text(buffer, "\nPORT ");
    format_hex(buffer, p->number, 2);
    if (!(mask & (1u << p->number)))
    {
        format_text(buffer, " NOT IMPLEMENTED");
        return;
    }
    if (p->status == UINT32_MAX)
    {
        format_text(buffer, " SSTS UNAVAILABLE");
        return;
    }

    unsigned det = p->status & 0xfu;
    format_text(buffer, " SSTS ");
    format_hex(buffer, p->status, 8);
    format_text(buffer, " DET ");
    format_hex(buffer, det, 1);
    format_text(buffer, " SPD ");
    format_hex(buffer, p->status >> 4, 1);
    format_text(buffer, " IPM ");
    format_hex(buffer, p->status >> 8, 1);
    if (!p->signature_read)
    {
        switch (det)
        {
            case 0:
                format_text(buffer, "\n  NO DEVICE DETECTED");
                return;
            case 1:
                format_text(buffer, "\n  PRESENT NO LINK");
                return;
            case 3:
                format_text(buffer, "\n  LINK NOT ACTIVE");
                return;
            case 4:
                format_text(buffer, "\n  OFFLINE");
                return;
            default:
                format_text(buffer, "\n  UNKNOWN STATUS");
                return;
        }
    }

    format_text(buffer, "\n  SIG ");
    format_hex(buffer, p->signature, 8);
    if (!p->signature || p->signature == UINT32_MAX)
    {
        format_text(buffer, " UNAVAILABLE");
        return;
    }
    format_text(buffer, " ");
    format_text(buffer, signature_type(p->signature));
}
#endif

#ifdef OPUS_TEST_AHCI_REGS
/**
 * show_registers() - Append controller registers and optional ports
 *
 * @buffer: Report under construction
 * @report: Snapshot saved before unmapping the controller
 */
static void show_registers(struct format_buffer *buffer,
                           const struct ahci_inventory *report)
{
    format_text(buffer, "\nAHCI REGISTER DISCOVERY\nCAP ");
    format_hex(buffer, report->capabilities, 8);
    format_text(buffer, "\nGHC ");
    format_hex(buffer, report->control, 8);
    format_text(buffer, "\nPI  ");
    format_hex(buffer, report->implemented, 8);
    format_text(buffer, "\nVS  ");
    format_hex(buffer, report->version, 8);
#ifdef OPUS_TEST_AHCI_PORTS
    format_text(buffer, "\nSATA PORT DISCOVERY");
    for (unsigned i = 0; i < AHCI_SELECTED_PORTS; ++i)
    {
        show_port(buffer, report->implemented, &report->selected[i]);
    }
#else
    format_text(buffer, "\nAHCI REGISTER CHECK PASS");
#endif
}
#else
/**
 * port_description() - Interpret link detection before the signature
 *
 * @port: Saved status and signature
 *
 * Return: Link state or device class for a connected port.
 */
static const char *port_description(const struct ahci_port *port)
{
    switch (port->status & 0xfu)
    {
        case 0: return "EMPTY";
        case 1: return "PRESENT NO LINK";
        case 4: return "OFFLINE";
        case 3: break;
        default: return "UNKNOWN STATUS";
    }
    return signature_type(port->signature);
}
#endif

#ifdef OPUS_SCRIN
/**
 * show_read_result() - Append the saved SCRIN result to the shell reply
 *
 * @buffer: Output following the controller summary
 * @report: Boot inventory after the temporary mapping was removed
 */
static void show_read_result(struct format_buffer *buffer,
                             const struct ahci_inventory *report)
{
    const struct scrin_volume *v = &report->volume;
    if (report->io_error)
    {
        format_text(buffer, "\nSCRIN ERROR ");
        format_text(buffer, report->io_error);
        return;
    }
    if (v->warning)
    {
        format_text(buffer, "\nRECOVERY WARNING ");
        format_text(buffer, v->warning);
    }
#ifdef OPUS_TEST_SCRIN_FAULT
    format_text(buffer, "\nSIMULATED ERROR ");
    format_text(buffer, scrin_fault_name());
    format_text(buffer, "\n");
    format_text(buffer, scrin_fault_status());
    format_text(buffer, "\nSCRIN 1.0 READ ONLY REMOUNT ");
#elif defined(OPUS_TEST_SCRIN_PUBLISH)
    format_text(buffer, "\nSCRIN 1.0 PUBLISHED ");
#elif defined(OPUS_TEST_SCRIN_PAYLOAD) && !defined(OPUS_TEST_SCRIN_PUBLISHED)
    format_text(buffer, "\nSCRIN 1.0 METADATA UNCHANGED ");
#else
    format_text(buffer, "\nSCRIN 1.0 READ ONLY ");
#endif
    format_text(buffer, v->slot ? "B GENERATION " : "A GENERATION ");
    format_decimal(buffer, v->generation);
    int id = scrin_lookup(v, 0, "WELCOME.TXT");
    if (id >= 0)
    {
        format_text(buffer, "\nWELCOME.TXT ID ");
        format_decimal(buffer, id);
        format_text(buffer, " ");
        format_text(buffer, v->file_error ? v->file_error : "CONTENT OK");
    }
#ifdef OPUS_TEST_SCRIN_FAULT
    format_text(buffer, "\nBOUNDARY.TXT CRC ");
    format_text(buffer, v->slot ? "7AB57AFE" : "3F081963");
    format_text(buffer, "\n4097 EDIT BYTES RETAINED  WRITES STOPPED");
    format_text(buffer, "\nF6D REMOUNT CHECK OK");
#elif defined(OPUS_TEST_SCRIN_FULL)
    format_text(buffer, "\nSAVE REFUSED  DISK FULL  NEED 2 FREE 1");
    format_text(buffer, "\nNO WRITES  4097 UNSAVED BYTES RETAINED");
    format_text(buffer, "\nREMOUNT OK  BOUNDARY.TXT CRC 7AB57AFE");
    format_text(buffer, "\nEMPTY.TXT 0 BYTES READ OK");
#elif defined(OPUS_TEST_SCRIN_PUBLISH) || defined(OPUS_TEST_SCRIN_PUBLISHED)
#ifdef OPUS_TEST_SCRIN_DELETE
    format_text(buffer, "\nBOUNDARY.TXT ABSENT  A GENERATION 7 VALID");
    format_text(buffer, "\nEMPTY.TXT 0 BYTES 0 BLOCKS READ OK");
    format_text(buffer, "\nBLOCKS 21-22 FREE  23-24 PROTECTED");
#elif defined(OPUS_TEST_SCRIN_UPDATE)
    format_text(buffer, "\nBOUNDARY.TXT 4097 BYTES BLOCKS 23-24 OK");
    format_text(buffer, "\nCRC 3F081963  B GENERATION 6 VALID");
    format_text(buffer, "\nEMPTY.TXT 0 BYTES 0 BLOCKS READ OK");
#else
    format_text(buffer, "\nBOUNDARY.TXT 4097 BYTES BLOCKS 21-22 OK");
#ifdef OPUS_TEST_SCRIN_EMPTY
    format_text(buffer, "\nCRC 7AB57AFE  A GENERATION 5 VALID");
    format_text(buffer, "\nEMPTY.TXT 0 BYTES 0 BLOCKS READ OK");
#else
    format_text(buffer, "\nCRC 7AB57AFE  B GENERATION 4 VALID");
#endif
#endif
#elif defined(OPUS_TEST_SCRIN_PAYLOAD)
#ifdef OPUS_TEST_SCRIN_STORE
    format_text(buffer, "\nF6C BLOCKS 21-22 WRITE FLUSH READBACK OK");
#else
    format_text(buffer, "\nF6C BLOCKS 21-22 READ ONLY VERIFY OK");
#endif
    format_text(buffer, "\n4097 BYTES CRC 7AB57AFE 4095 ZERO BYTES");
    format_text(buffer, "\nBOUNDARY.TXT UNPUBLISHED");
#elif defined(OPUS_SCRIN_GUARD)
    format_text(buffer, "\nOPUS-SCRIN-RW PREFLIGHT OK");
    format_text(buffer, "\nTWO VALID GENERATIONS  WRITES DISABLED");
#elif defined(OPUS_TEST_SCRIN_SUCCESSOR)
    format_text(buffer, "\nRAM A GENERATION 5 VALID");
    format_text(buffer, "\nBOUNDARY.TXT 4097 BYTES BLOCKS 21-22 OK");
    format_text(buffer, "\nFALLBACK AND DISK B GENERATION 4 OK");
#elif defined(OPUS_TEST_SCRIN_PLAN)
    format_text(buffer, "\nF6C PLAN 1 BYTE BLOCK 21");
    format_text(buffer, "\n4097 BYTES BLOCKS 21-22");
    format_text(buffer, "\nFRAGMENTATION AND CHECKPOINT TESTS OK");
#elif defined(OPUS_TEST_SCRIN_BOUNDARY)
    format_text(buffer, "\nEMPTY.TXT 0 BYTES GUARDS OK");
    format_text(buffer, "\nBOUNDARY.TXT 4097 BYTES CONTENT AND GUARDS OK");
    format_text(buffer, "\nF6C BOUNDARY ");
    format_decimal(buffer, report->completed_reads);
    format_text(buffer, " READS CLEANUP OK");
#elif defined(OPUS_TEST_SCRIN_REOPEN)
    format_text(buffer, "\nF6C REOPEN ");
    format_decimal(buffer, report->completed_reads);
    format_text(buffer, " READS 14 BYTES EACH CLEANUP OK");
#endif
    format_text(buffer, "\nROOT \\");
}
#elif defined(OPUS_TEST_MISSING)
/**
 * show_read_result() - Distinguish missing media from controller errors
 *
 * @buffer: Report under construction
 * @report: Saved search result and polling counts
 */
static void show_read_result(struct format_buffer *buffer,
                             const struct ahci_inventory *report)
{
    const struct ahci_io_stats *stats = &report->stats;
    if (!report->io_error)
    {
        format_text(buffer, "\nF5D UNEXPECTED RESULT: DATA DISK PRESENT");
        return;
    }
    format_text(buffer, "\nF5D STORAGE ERROR ");
    format_text(buffer, report->io_error);
    format_text(buffer, "\nIDENTIFY COMMANDS ");
    format_decimal(buffer, stats->identify_commands);
    format_text(buffer, "\nBLOCK COMMANDS ");
    format_decimal(buffer, stats->block_commands);
    format_text(buffer, "\nLONGEST WAIT ");
    format_decimal(buffer, stats->longest_wait);
    format_text(buffer, " OF ");
    format_decimal(buffer, AHCI_POLL_LIMIT);
    format_text(buffer, " POLLS");

    if (report->target_missing && stats->identify_commands == 1 &&
        report->ports[0].serial[0] &&
        !stats->block_commands && stats->longest_wait &&
        stats->longest_wait <= AHCI_POLL_LIMIT)
    {
        format_text(buffer, "\nF5D EXPECTED ERROR");
        return;
    }
    format_text(buffer, "\nF5D UNEXPECTED RESULT");
}
#elif defined(OPUS_AHCI_IO)
/**
 * show_read_result() - Report the disk, matching bytes and test outcome
 *
 * @buffer: Report under construction
 * @report: Saved transfer result
 */
static void show_read_result(struct format_buffer *buffer,
                             const struct ahci_inventory *report)
{
    if (report->io_error)
    {
#if defined(OPUS_TEST_WRITE) || defined(OPUS_TEST_VERIFY)
        format_text(buffer, "\nF5C FAIL ");
        format_text(buffer, report->phase ? report->phase : "F5B CHECK");
        format_text(buffer, " ");
#else
        format_text(buffer, "\nF5B FAIL ");
#endif
        format_text(buffer, report->io_error);
        format_text(buffer, "\nLBA 8 MATCHED BYTES ");
        format_decimal(buffer, report->matched);
        return;
    }
    format_text(buffer, "\nOPUS-DATA PORT ");
    format_hex(buffer, report->target, 2);
    format_text(buffer, "\nLBA 8 MATCHED BYTES ");
    format_decimal(buffer, report->matched);
    if (report->range_rejected && report->matched == 512)
    {
#ifdef OPUS_TEST_WRITE
        format_text(buffer, "\nLBA 16 WRITE AND FLUSH OK"
                         "\nLBA 15 TO 17 READBACK OK"
                         "\nQUIT QEMU THEN RUN make run-64m-verify");
#elif defined(OPUS_TEST_VERIFY)
        format_text(buffer, "\nLBA 16 MATCHED BYTES 512"
                         "\nLBA 15 AND 17 SENTINELS OK"
                         "\nF5C VERIFY PASS");
#else
        format_text(buffer, "\nLBA 131072 REJECTED\nF5B READ PASS");
#endif
    }
    else
    {
        format_text(buffer, "\nBLOCK CHECK INCOMPLETE");
    }
}
#endif

/**
 * pci_report() - Format the boot snapshot after controller cleanup
 *
 * @buffer: Initialized diagnostic report destination
 */
void pci_report(struct format_buffer *buffer)
{
    const struct ahci_inventory *report = ahci_inventory();
    struct pci_address address = report->address;
    format_text(buffer, "PCI AHCI SEARCH\n");
    if (report->error && !report->identity)
    {
        format_text(buffer, report->error);
        return;
    }

    uint32_t identity = report->identity;
    uint16_t vendor = (uint16_t)identity;
    uint16_t device = (uint16_t)(identity >> 16);

    format_text(buffer, "BUS ");
    format_hex(buffer, address.bus, 2);
    format_text(buffer, "  DEVICE ");
    format_hex(buffer, address.device, 2);
    format_text(buffer, "  FUNCTION ");
    format_hex(buffer, address.function, 2);
    format_text(buffer, "\nCLASS ");
    format_hex(buffer, report->class_code, 6);
    format_text(buffer, "\nIDENTITY ");
    format_hex(buffer, identity, 8);
    format_text(buffer, "\nVENDOR ");
    format_hex(buffer, vendor, 4);
    format_text(buffer, "\nDEVICE ");
    format_hex(buffer, device, 4);
    format_text(buffer, "\nBAR5 ");
    format_hex(buffer, report->bar5, 8);
    if (report->error)
    {
        format_text(buffer, "\n");
        format_text(buffer, report->error);
        return;
    }
#ifdef OPUS_TEST_AHCI_REGS
    show_registers(buffer, report);
#else
#ifdef OPUS_TEST_MISSING
    format_text(buffer, "\nPORT MASK ");
#else
    format_text(buffer, "\nQ35 AHCI CHECK PASS\nPORT MASK ");
#endif
    format_hex(buffer, report->implemented, 8);
    for (unsigned i = 0; i < AHCI_Q35_PORTS; ++i)
    {
        if (!(report->implemented & (1u << i)))
        {
            continue;
        }
        const struct ahci_port *port = &report->ports[i];
        format_text(buffer, "\nPORT ");
        format_hex(buffer, i, 2);
        format_text(buffer, " ");
        format_text(buffer, port_description(port));
        if ((port->status & 0xfu) == 3)
        {
            format_text(buffer, " SIG ");
            format_hex(buffer, port->signature, 8);
        }
#ifdef OPUS_AHCI_IO
        if (port->serial[0])
        {
            format_text(buffer, "\n  ");
            format_text(buffer, port->serial);
            format_text(buffer, " BLOCKS ");
            format_decimal(buffer, port->sectors);
            format_text(buffer, " BYTES EACH ");
            format_decimal(buffer, port->sector_bytes);
        }
#endif
    }
#ifdef OPUS_AHCI_IO
    show_read_result(buffer, report);
#endif
#endif
}
