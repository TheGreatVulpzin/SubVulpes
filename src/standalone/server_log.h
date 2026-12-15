/* Log of the server, status file and start banner (standalone server only). */
#ifndef SERVER_LOG_H
#define SERVER_LOG_H

#include <stddef.h>

/* Call first in main, before any log call. */
void sv_log_init(void);
/* Opens the log file (SV_LOG, or logs/latest.log) and rotates the old one. */
void sv_log_open(void);
/* Waits for the packer and closes the log file. */
void sv_log_close(void);
/* A server run puts the time and the level before each line. Command line modes print plain lines. */
void sv_log_stamp(int on);
/* Writes the banner to the console with colors, and as plain text to the log file. */
void sv_log_banner(const char *version);

/* Banner text builder (banner.c). Colors are ANSI codes when color is not zero. Returns the length. */
size_t sv_banner_text(char *out, size_t size, const char *version, int width, int color);

/* Status file (server_status.c). SV_STATUS names the file. Without it, all calls do nothing. */
void sv_status_open(const char *version);
void sv_status_state(const char *state);
void sv_status_update(double ticks_per_second, int players, int bots, int max_players, int behind_ms, unsigned port);

#endif
