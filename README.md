[Leia o README em português aqui! / Read the README in Portuguese here!](README.pt-BR.md)

<!-- Logo: docs/images/logo.png -->

# SubVulpes

[![CI](https://github.com/TheGreatVulpzin/SubVulpes/actions/workflows/ci.yml/badge.svg)](https://github.com/TheGreatVulpzin/SubVulpes/actions/workflows/ci.yml)
[![Release](https://img.shields.io/github/v/release/TheGreatVulpzin/SubVulpes)](https://github.com/TheGreatVulpzin/SubVulpes/releases)
[![License: GPL v3](https://img.shields.io/badge/License-GPLv3-blue.svg)](LICENSE)
![Language: C](https://img.shields.io/badge/language-C-A8B9CC?logo=c&logoColor=white)
![Platform: Windows x86](https://img.shields.io/badge/platform-Windows%20x86-lightgrey)
![Last commit](https://img.shields.io/github/last-commit/TheGreatVulpzin/SubVulpes)

<img src="docs/images/kit-bodega.jpg" alt="Kit, the fox of version 0.x" width="220" align="right">

### A Sub Rosa server with plugins!!

Welcome! SubVulpes is a server base for Sub Rosa 0.24, based on [OpenSubRosa](https://github.com/TheGreatVulpzin/OpenSubRosa24). It has a lot of new and better stuff, such as plugins with cool stuff, a Workshop to download more of them, better admin tools, and of course a much better launcher!

Don't worry about compatibility! You can join the server with the vanilla game or with the OpenSubRosa client!!

Oh, also, every version is named after a fox. 0.x.x is Kit!!!

![The Server page of the launcher](docs/images/launcher-server.png)

## What's in It?

- **A Launcher:** Launch and manage your server with a live graph, a console with commands and information, a better way to configure your server, and more!!!
- **Plugins:** Turn them on and off right in the launcher. Every plugin shows what it can do before you let it run.
- **Workshop:** Don't like the built-in plugins? Download more plugins with one click, like death rules, a spawn selector and even a jukebox that plays MIDI!
- **Admin tools:** A built-in plugin that brings better tools, such as spawning cars, getting items, teleporting, moderation tools such as `/kick` and `/ban`, and much much more. You can also make groups for commands with a permission system!
- **More stuff!** Want more stuff? We have an API that lets you make your own plugins in C and, in the near future, Lua!!

<img src="docs/images/launcher-plugins.png" alt="The list of plugins in the launcher" width="49%"> <img src="docs/images/launcher-workshop.png" alt="The Workshop in the launcher" width="49%">

## Quick Start

1. Download the latest server (`SubVulpes-server-<version>.zip`) from [Releases](https://github.com/TheGreatVulpzin/SubVulpes/releases).
2. Extract the zip into a new folder.
3. Open `subvulpes_launcher.exe`.
4. In **Settings**, set the server name, the port and the admin password. Click **Save**.
5. In **Server**, click **Start**.
6. Open the UDP port (27584 by default) in the Windows firewall and in your router.

To become an admin, type `/admin` and your password in the game chat.

Do you want more plugins? Go to **Plugins** and open the **Workshop** tab!

## Development

- [How to Build](https://github.com/TheGreatVulpzin/SubVulpes/wiki/How-to-Build)
- [How to Make a Plugin](docs/sdk-first-steps.md)
- [How to Publish on the Workshop](docs/sdk-workshop.md)
- [Plugin Documentation](docs/plugins.md)
- [How to Contribute](CONTRIBUTING.md)

## Related Projects

| Project | Description |
| --- | --- |
| [OpenSubRosa](https://github.com/TheGreatVulpzin/OpenSubRosa24) | The recompiled game and server that SubVulpes is based on. |
| [SubVulpes Workshop](https://github.com/TheGreatVulpzin/SubVulpes-Workshop) | The repo where plugins and mods for SubVulpes are stored! |
| [OverRosa](https://github.com/TheGreatVulpzin/OverRosa) | Client with extra features and mod support. |

## License

SubVulpes is licensed under the GNU General Public License v3.0. See [LICENSE](LICENSE) for details.

## Disclaimer

Sub Rosa was created by Cryptic Sea. SubVulpes and related projects are unofficial and fan-made, with code decompiled from the original game. Cryptic Sea does not endorse them or have anything to do with them.

However, the downloads do include original game files. Those belong to Cryptic Sea, and our license doesn't cover them.

## AI Disclaimer

This repository was created with the help of OpenAI Codex, Claude Code and DeepSeek Harness for the code and the instrumentation. Howeverrr, I had to give the AI a lot of guidance to get what I wanted...
