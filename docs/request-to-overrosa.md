# Request to OverRosa

SubVulpes Server (SVS) vendors the host module of OverRosa (`src/overrosa/`, pinned to `modular-s1`).
It asks for one change.

## Request: remove the domain approval, keep GitHub

The offer can list external download addresses per file (`urls.txt`). The OverRosa client asks the
player to trust each domain before it downloads (`consentsources` in the smoke test), and SVS has no
way to keep that list short.

**Ask:**
1. Remove the domain-approval system (the trust prompt). A download from **GitHub** (the hosts that
   GitHub serves, `raw.githubusercontent.com` and `github.com`) is trusted without a prompt.
2. Do not accept any other domain. A server can use GitHub for the offload, and no arbitrary website.

The server still computes the SHA-256 of each file and the client checks it, so a file that GitHub
serves must match the offer. GitHub can serve a different file, but the client refuses it.

SVS writes `overrosa/mods/<id>/urls.txt` with the GitHub raw addresses of the files, from the base that
the owner sets in `overrosa/mods.ini` (`github=<id> <base>`). See `docs/overrosa-base.md` in the
SubVulpes repo.
