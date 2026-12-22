#ifndef OPUS_POWER_H
#define OPUS_POWER_H

/* Request a machine reset. A return means the request failed. */
void power_reboot(void);

/* Request power-off on a supported guest. Returns only on failure. */
const char *power_shutdown(void);

#endif
