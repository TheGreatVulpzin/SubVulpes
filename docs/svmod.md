# The .svmod file

A `.svmod` is a packed mod for OverRosa. The SubVulpes server unpacks it into
`overrosa/mods/<id>/` (step 3 of [overrosa-base.md](overrosa-base.md)) before the host offers it.

The file is a simple, deterministic container. It is not a zip: a small fixed header and a table of
length-prefixed entries make a safe reader in C without an inflate or a zip parser. The Workshop
(`tools/build_mod.ps1`, step 8) writes it.

## Layout

Every number is a little-endian unsigned 32-bit integer.

```
Header (16 bytes):
  magic    4 bytes  "SVMD"
  version  4 bytes  1
  count    4 bytes  the number of entries, from 1 to 4096
  reserved 4 bytes  0 (a reader refuses any other value)

Entry table ("count" entries), in order:
  name_len  4 bytes  from 1 to 512
  name      name_len bytes  a UTF-8 relative path, no NUL, forward slashes
  size      4 bytes  from 0 to 16777216 (16 MiB) for one file
  sha256    32 bytes the SHA-256 of the file content

Data section: for each entry in the order of the table, "size" bytes of the file content.
```

The file ends exactly after the last data block. No padding and no trailing bytes.

## Rules of the reader

The reader refuses the whole file on the first bad thing and writes one line to the log:

- The magic is `SVMD`, the version is 1 and the reserved word is 0.
- The count is from 1 to 4096, and the total of the sizes is at most 268435456 (256 MiB).
- Each name: no NUL, no backslash, no leading or trailing slash, no empty part, no `.` or `..`
  part, no `:` (a drive letter). Each part is 1 to 64 bytes, starts with a letter or a digit, and
  holds only letters, digits, dot, underscore, hyphen and space. Two entries never share a name.
- The size of one file is at most 16777216 (16 MiB).
- The SHA-256 of each data block matches its entry.
- One entry is `mod.ini` at the root. Its `id` is a safe id and becomes the folder name
  `overrosa/mods/<id>`. A file outside a slot folder is left out (the host checks the same thing).
- No entry is `scripts/...`, an executable, a library or a nested archive. The content rules of the
  host (`media_check.c`, `map_check.c`) still check each file again when the host scans the folder.

The unpack writes to a temporary folder and renames it, so a half-written folder never appears. A
mod folder that already exists is not replaced.

## Why not a zip

A zip needs a parser for its central directory and its local headers, and STORE or DEFLATE. A wrong
parser is an attack surface (a name that differs between the two headers, a bomb, an overlapping
entry). The fixed table of the `.svmod` has one name, one size and one hash per entry, with no
second place that a reader must reconcile.
