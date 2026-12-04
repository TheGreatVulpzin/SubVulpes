/* The manifest of a mod (mod.ini). The client and the host read it with the same code. See mod_manifest.c. */
#ifndef SR_MOD_MANIFEST_H
#define SR_MOD_MANIFEST_H

typedef struct ModManifest {
    char id[64];
    char name[65];
    char version[32];
    /* The lowest API that the mod needs, or 0 when the value is missing or is not a number from 1 to 1000. */
    int min_api;
    /* The key "required" is for the host: 1 or 0, and has_required says if the key is there. */
    int required;
    int has_required;
} ModManifest;

/* Read the text of a manifest. The text is changed. A line is key=value. A line that starts with # or
 * ; is a comment. Spaces around the key and the value are cut. Keys that the reader does not know
 * are ignored. Return 0 when a text is longer than its field (the id, the name or the version). */
int mod_manifest_parse(char *text, ModManifest *out);

#endif /* SR_MOD_MANIFEST_H */
