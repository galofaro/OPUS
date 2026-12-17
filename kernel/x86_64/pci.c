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
