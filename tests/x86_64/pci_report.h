#ifndef OPUS_PCI_REPORT_H
#define OPUS_PCI_REPORT_H

#include "format.h"

/* Append the controller snapshot and selected boot diagnostic result. */
void pci_report(struct format_buffer *buffer);

#endif
