#ifndef OPUS_DIAGNOSTIC_COMMANDS_H
#define OPUS_DIAGNOSTIC_COMMANDS_H

#include "format.h"

/* Append only commands available in this diagnostic build. */
void diagnostic_help(struct format_buffer *buffer);

#ifdef OPUS_TEST_MEMMAP
/* Extend the ordinary MEMORY reply with the map and pool details. */
void diagnostic_memory(struct format_buffer *buffer);
#endif

/* Return a reply or null to let the shell handle an unknown command. */
const char *diagnostic_command(const char *command,
                               struct format_buffer *buffer);

#endif
