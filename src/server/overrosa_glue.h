/* The OverRosa host module inside the SubVulpes server.
 *
 * The module answers the rings and serves the offer and the files of the mods. It sees each UDP
 * datagram before the game does, and a thread serves the HTTP requests on the game port. The host
 * code comes from OverRosa (src/overrosa/host), vendored at the pinned commit.
 *
 * The runtime option overrosa_compat in user/overrosa.ini turns this on. A build without the host
 * (SV_OVERROSA_COMPAT off) ignores the option. See docs/overrosa-base.md.
 */
#ifndef SV_OVERROSA_GLUE_H
#define SV_OVERROSA_GLUE_H

#include <stdint.h>

/* 1 when user/overrosa.ini sets overrosa_compat=1. */
int overrosa_enabled(void);

/* Make the game read the map of the mods. Call it once, before the game loads its map. */
void overrosa_server_prepare_world(void);

/* One call each game tick: run the holding game of a client that cannot load the map. It does
 * nothing when the host is off or no client is held. */
void overrosa_server_tick(void);

/* Start the host on the game port. Return 1 when the host runs, and 0 when there is no
 * overrosa/mods folder or the host cannot start (the server then runs as before). */
int overrosa_server_start(uint16_t port);

/* Stop the threads and free the host. Safe to call when the host does not run. */
void overrosa_server_stop(void);

#endif /* SV_OVERROSA_GLUE_H */
