#include "ahci.h"
#include "paging.h"

enum
{
    AHCI_CLASS = 0x010601,
    PCI_MEMORY_ENABLE = 1u << 1,
    HOST_CONTROL = 0x04,
    PORTS_IMPLEMENTED = 0x0c,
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

/* Limit device memory access to the verified single-page Q35 layout. */
void ahci_probe(void)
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
    if (inventory.identity != 0x29228086u ||
        inventory.class_code != AHCI_CLASS)
    {
        inventory.error = "Q35 AHCI CHECK FAIL";
        return;
    }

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
    if (!paging_visit_device(bar, inspect_ports))
    {
        inventory.error = "AHCI MAPPING OR CLEANUP FAILED";
    }
}

/* Expose the boot snapshot without retaining access to device memory. */
const struct ahci_inventory *ahci_inventory(void)
{
    return &inventory;
}
