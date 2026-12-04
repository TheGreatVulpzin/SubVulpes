/* Unpack a .svmod into overrosa/mods/<id>. See docs/svmod.md. */
#ifndef SV_SVMOD_H
#define SV_SVMOD_H

/* Read a .svmod, check every entry and its hash, and unpack it into overrosa/mods/<id>. Return 0 on
 * success. On failure it writes one line to the log and returns non-zero. */
int sv_mod_unpack(const char *path);

#endif /* SV_SVMOD_H */
