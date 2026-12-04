/* The asset layer calls that the game loaders use. The implementation is in assets.c: the layer of
 * OverRosa when SV_OVERROSA_COMPAT is on, and the game files when it is off. The full interface is in
 * the vendored src/overrosa/common/assets.h. */
#ifndef SR_GAME_ASSETS_H
#define SR_GAME_ASSETS_H

/* The file to read for a game path such as "data/block/wall.sbl": the mod file of the layer or the
 * game file. Return NULL when it does not open. */
void *asset_open(const char *path);

/* Fill list number "list" with the names of a slot folder ("data/block"), with no extension, and
 * return the count. Return -1 for a folder that is not a slot folder. */
int asset_list(const char *folder, int list);

#endif /* SR_GAME_ASSETS_H */
