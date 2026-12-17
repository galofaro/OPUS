#include "pci.h"

enum
{
    PCI_CONFIG_ADDRESS = 0xcf8,
    PCI_CONFIG_DATA = 0xcfc
};

/* Construct a PCI configuration address from its fields. */
static uint32_t config_address(uint8_t bus, uint8_t device,
                               uint8_t function, uint8_t offset)
{
    return (1u << 31)
         | ((uint32_t)bus << 16)
         | ((uint32_t)device << 11)
         | ((uint32_t)function << 8)
         | (offset & 0xfcu);
}

/* Select one aligned configuration register and read its 32-bit value. */
uint32_t pci_read_config32(uint8_t bus, uint8_t device,
                           uint8_t function, uint8_t offset)
{
    if (device > 31 || function > 7 || (offset & 3u) != 0)
    {
        return UINT32_MAX;
    }

    uint32_t address = config_address(bus, device, function, offset);
    uint32_t value;

    /* The two ports share one selector. Keep PCI access on the boot CPU. */
    __asm__ volatile ("outl %0, %w1" : : "a"(address), "d"(PCI_CONFIG_ADDRESS));
    __asm__ volatile ("inl %w1, %0" : "=a"(value) : "d"(PCI_CONFIG_DATA));
    return value;
}

/* Skip absent functions and ignore the revision byte of present ones. */
static int matches_class(struct pci_address address, uint32_t class_code)
{
    uint32_t identity = pci_read_config32(address.bus, address.device,
                                          address.function, 0x00);
    if ((uint16_t)identity == UINT16_MAX)
    {
        return 0;
    }

    uint32_t info = pci_read_config32(address.bus, address.device,
                                      address.function, 0x08);
    return (info >> 8) == class_code;
}

/* Scan bus zero in device and function order, stopping at the first match. */
int pci_find_class(uint32_t class_code, struct pci_address *result)
{
    if (!result || class_code > 0xffffffu)
    {
        return 0;
    }

    for (uint8_t device = 0; device < 32; ++device)
    {
        for (uint8_t function = 0; function < 8; ++function)
        {
            struct pci_address address = {0, device, function};
            if (matches_class(address, class_code))
            {
                *result = address;
                return 1;
            }
        }
    }
    return 0;
}
