#include "ahci.h"
#include "paging.h"
#ifdef OPUS_TEST_SCRIN_REOPEN
#include "memory.h"
#endif

enum
{
    AHCI_CLASS = 0x010601,
    PCI_MEMORY_ENABLE = 1u << 1,
    HOST_CAPABILITIES = 0x00,
    HOST_CONTROL = 0x04,
    PORTS_IMPLEMENTED = 0x0c,
    AHCI_VERSION = 0x10,
    PORT_SIGNATURE = 0x24,
    PORT_STATUS = 0x28
};

/* The paging visitor runs synchronously on the boot CPU. */
static struct ahci_inventory inventory;

/* Issue one aligned 32-bit read from the mapped controller page. */
static uint32_t read_register(uintptr_t base, unsigned offset)
{
    return *(const volatile uint32_t *)(base + offset);
}

#ifdef OPUS_TEST_AHCI_REGS
#if !defined(OPUS_TEST_PCI) || defined(OPUS_TEST_READ)
#error "AHCI register discovery requires PCI without storage I/O"
#endif

#ifdef OPUS_TEST_AHCI_PORTS
/* Sample only implemented ports. Leave inactive links undisturbed. */
static void inspect_selected_ports(uintptr_t base)
{
    static const unsigned numbers[AHCI_SELECTED_PORTS] = {0, 5};
    for (unsigned i = 0; i < AHCI_SELECTED_PORTS; ++i)
    {
        struct ahci_port *p = &inventory.selected[i];
        p->number = numbers[i];
        if (!(inventory.implemented & (1u << p->number)))
        {
            continue;
        }

        unsigned offset = AHCI_PORT_BASE + p->number * AHCI_PORT_STRIDE;
        p->status = read_register(base, offset + PORT_STATUS);
        unsigned det = p->status & 0xfu;
        unsigned ipm = (p->status >> 8) & 0xfu;
        if (det != 3 || ipm != 1)
        {
            continue;
        }
        p->signature = read_register(base, offset + PORT_SIGNATURE);
        p->signature_read = 1;
    }
}
#endif

/* Snapshot global registers only. Report device errors through inventory
 * so the paging visitor can report mapping and cleanup failures separately. */
static int inspect_registers(uintptr_t base)
{
    inventory.control = read_register(base, HOST_CONTROL);
    if (inventory.control == UINT32_MAX || !(inventory.control & (1u << 31)))
    {
        inventory.error = "AHCI DISABLED OR UNAVAILABLE";
        return 1;
    }
    if (inventory.control & 1u)
    {
        inventory.error = "AHCI RESET IN PROGRESS";
        return 1;
    }

    inventory.capabilities = read_register(base, HOST_CAPABILITIES);
    inventory.implemented = read_register(base, PORTS_IMPLEMENTED);
    inventory.version = read_register(base, AHCI_VERSION);
    if (inventory.capabilities == UINT32_MAX ||
        inventory.version == UINT32_MAX || !inventory.version)
    {
        inventory.error = "INVALID AHCI CAPABILITIES OR VERSION";
        return 1;
    }

    /* CAP.NP is zero-based. PI may have gaps between implemented ports. */
    unsigned limit = (inventory.capabilities & 0x1fu) + 1u;
    unsigned count = 0;
    for (uint32_t mask = inventory.implemented; mask; mask >>= 1)
    {
        count += mask & 1u;
    }
    if (!count || count > limit)
    {
        inventory.error = "INVALID AHCI PORT MASK";
        return 1;
    }
#ifdef OPUS_TEST_AHCI_PORTS
    inspect_selected_ports(base);
#endif
    return 1;
}
#else
/* Inspect the ports and run the selected diagnostic before unmapping BAR5. */
static int inspect_ports(uintptr_t base)
{
    uint32_t control = read_register(base, HOST_CONTROL);
    if (control == UINT32_MAX || !(control & (1u << 31)))
    {
        inventory.error = "AHCI DISABLED OR UNAVAILABLE";
        return 1;
    }

    uint32_t mask = read_register(base, PORTS_IMPLEMENTED);
    if (!mask || (mask >> AHCI_Q35_PORTS))
    {
        inventory.error = "INVALID Q35 PORT MASK";
        return 1;
    }
    inventory.implemented = mask;
    for (unsigned i = 0; i < AHCI_Q35_PORTS; ++i)
    {
        if (!(mask & (1u << i)))
        {
            continue;
        }
        unsigned port = AHCI_PORT_BASE + i * AHCI_PORT_STRIDE;
        struct ahci_port *p = &inventory.ports[i];
        p->status = read_register(base, port + PORT_STATUS);
        if (p->status == UINT32_MAX)
        {
            inventory.error = "PORT STATUS UNAVAILABLE";
            return 1;
        }
        if ((p->status & 0xfu) == 3)
        {
            p->signature = read_register(base, port + PORT_SIGNATURE);
        }
    }
#ifdef OPUS_TEST_READ
    ahci_check_io(base, &inventory);
#endif
    return 1;
}
#endif

/* Validate PCI configuration before mapping the controller for one visit. */
static void probe_once(void)
{
    if (!pci_find_class(AHCI_CLASS, &inventory.address))
    {
        inventory.error = "NO AHCI CONTROLLER ON BUS 00";
        return;
    }

    struct pci_address a = inventory.address;
    inventory.identity = pci_read_config32(a.bus, a.device, a.function, 0);
    inventory.class_code =
        pci_read_config32(a.bus, a.device, a.function, 0x08) >> 8;
    int q35 = inventory.identity == 0x29228086u;
#ifdef OPUS_TEST_AHCI_REGS
    /* Only the register visitor may inspect the T440p controller. */
    int t440p = inventory.identity == 0x8c038086u;
    if ((!q35 && !t440p) || inventory.class_code != AHCI_CLASS ||
        a.bus != 0 || a.device != 0x1f || a.function != 2)
    {
        inventory.error = "UNSUPPORTED AHCI CONTROLLER";
        return;
    }
#else
    if (!q35 || inventory.class_code != AHCI_CLASS)
    {
        inventory.error = "Q35 AHCI CHECK FAIL";
        return;
    }
#endif

    uint32_t bar = pci_read_config32(a.bus, a.device, a.function, 0x24);
    inventory.bar5 = bar;
    /* Require a non-prefetchable 32-bit memory BAR aligned to 4 KiB. */
    if (!bar || (bar & 0xfffu))
    {
        inventory.error = "INVALID OR UNSUPPORTED BAR5";
        return;
    }
    uint32_t command = pci_read_config32(a.bus, a.device, a.function, 0x04);
    if (command == UINT32_MAX || !(command & PCI_MEMORY_ENABLE))
    {
        inventory.error = "PCI MEMORY ACCESS DISABLED";
        return;
    }
#ifdef OPUS_TEST_READ
    if (!(command & (1u << 2)))
    {
        inventory.error = "PCI BUS MASTER DISABLED";
        return;
    }
#endif
#ifdef OPUS_TEST_AHCI_REGS
    int visited = paging_visit_device(bar, inspect_registers);
#else
    int visited = paging_visit_device(bar, inspect_ports);
#endif
    if (!visited)
    {
        inventory.error = "AHCI MAPPING OR CLEANUP FAILED";
    }
}

/* Only the reopen diagnostic repeats the entire controller visit. */
void ahci_probe(void)
{
#ifdef OPUS_VIGIL_DISK
    for (size_t i = 0; i < sizeof inventory; ++i)
    {
        ((volatile unsigned char *)&inventory)[i] = 0;
    }
#endif
#ifdef OPUS_TEST_SCRIN_REOPEN
#ifdef OPUS_TEST_SCRIN_BOUNDARY
    const unsigned visits = 3;
#else
    const unsigned visits = 2;
#endif
    uint64_t baseline = memory_allocated_bytes();
    for (unsigned visit = 0; visit < visits; ++visit)
    {
        /* Only the number of successful visits carries over. */
        for (size_t i = 0; i < sizeof inventory; ++i)
        {
            ((unsigned char *)&inventory)[i] = 0;
        }
        inventory.completed_reads = visit;
        probe_once();
        if (inventory.error || inventory.io_error)
        {
            return;
        }
        if (memory_allocated_bytes() != baseline)
        {
            inventory.error = "SCRIN VISIT LEAKED MEMORY";
            return;
        }
        ++inventory.completed_reads;
    }
#else
    probe_once();
#endif
}

/* Expose the boot snapshot without retaining access to device memory. */
const struct ahci_inventory *ahci_inventory(void)
{
    return &inventory;
}
