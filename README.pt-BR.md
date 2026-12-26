[Read the README in English here! / Leia o README em inglês aqui!](README.md)

<!-- Logo: docs/images/logo.png -->

# SubVulpes

[![CI](https://github.com/TheGreatVulpzin/SubVulpes/actions/workflows/ci.yml/badge.svg)](https://github.com/TheGreatVulpzin/SubVulpes/actions/workflows/ci.yml)
[![Release](https://img.shields.io/github/v/release/TheGreatVulpzin/SubVulpes)](https://github.com/TheGreatVulpzin/SubVulpes/releases)
[![License: GPL v3](https://img.shields.io/badge/License-GPLv3-blue.svg)](LICENSE)
![Language: C](https://img.shields.io/badge/language-C-A8B9CC?logo=c&logoColor=white)
![Platform: Windows x86](https://img.shields.io/badge/platform-Windows%20x86-lightgrey)
![Last commit](https://img.shields.io/github/last-commit/TheGreatVulpzin/SubVulpes)

<img src="docs/images/kit-bodega.jpg" alt="Kit, a raposa da versão 0.x" width="220" align="right">

### Uma base de servidor do Sub Rosa com plugins!!

Hellooo! O SubVulpes é uma base de servidor para o Sub Rosa 0.24, baseada no [OpenSubRosa](https://github.com/TheGreatVulpzin/OpenSubRosa24). Ele tem um monteee de coisa nova e melhor, como plugins com coisas legais, uma Workshop para baixar mais deles, ferramentas de admin melhores e, claro, um launcher muito melhor!

Não se preocupe com compatibilidade! Você pode entrar no servidor com o jogo vanilla ou com o client do OpenSubRosa!!

Ah, e cada versão tem o nome de uma raposa. A 0.x.x é a Kit!!!

![A página Server do launcher](docs/images/launcher-server.png)

## O Que Tem Nele?

- **Um Launcher!:** Abra e gerencie seu servidor com um gráfico ao vivo, um console com comandos e informações, um jeito melhor de configurar o servidor e mais!!!
- **Plugins:** Ligue e desligue direto no launcher. Cada plugin mostra o que pode fazer antes de você deixar ele rodar.
- **Workshop:** Não gostou dos plugins que já vêm? Baixe mais com um clique, como regras de morte, um seletor de spawn e até uma jukebox que toca MIDI!
- **Ferramentas de admin:** Um plugin que já vem junto e traz ferramentas melhores, como spawnar carros, pegar itens, teleportar, comandos de moderação como `/kick` e `/ban`, e muito mais. Você também pode criar grupos para os comandos com um sistema de permissões!
- **Mais coisas!** Quer mais coisas? Temos uma API para você fazer seus próprios plugins em C e, em breve, em Lua!!

<img src="docs/images/launcher-plugins.png" alt="A lista de plugins no launcher" width="49%"> <img src="docs/images/launcher-workshop.png" alt="A Workshop no launcher" width="49%">

## Início Rápido

1. Baixe o servidor mais recente (`SubVulpes-server-<version>.zip`) em [Releases](https://github.com/TheGreatVulpzin/SubVulpes/releases).
2. Extraia o zip em uma pasta nova.
3. Abra `subvulpes_launcher.exe`.
4. Em **Settings**, defina o nome do servidor, a porta e a senha de admin. Clique em **Save**.
5. Em **Server**, clique em **Start**.
6. Abra a porta UDP (27584 por padrão) no firewall do Windows e no roteador.

Para virar admin, digite `/admin` e a sua senha no chat do jogo.

Quer mais plugins? Vá em **Plugins** e abra a aba **Workshop**!

## Desenvolvimento

- [Como Compilar](https://github.com/TheGreatVulpzin/SubVulpes/wiki/Como-Compilar)
- [Como Fazer um Plugin](docs/sdk-first-steps.md)
- [Como Publicar na Workshop](docs/sdk-workshop.md)
- [Documentação de Plugins](docs/plugins.md)
- [Como Contribuir](CONTRIBUTING.md)

## Projetos Relacionados

| Projeto | Descrição |
| --- | --- |
| [OpenSubRosa](https://github.com/TheGreatVulpzin/OpenSubRosa24) | O jogo e o servidor recompilados em que o SubVulpes se baseia. |
| [SubVulpes Workshop](https://github.com/TheGreatVulpzin/SubVulpes-Workshop) | O repositório onde ficam os plugins e mods do SubVulpes! |
| [OverRosa](https://github.com/TheGreatVulpzin/OverRosa) | Client com recursos extras e suporte a mods. |

## Licença

O SubVulpes está licenciado sob a GNU General Public License v3.0. Veja [LICENSE](LICENSE) para detalhes.

## Aviso

O Sub Rosa foi criado pela Cryptic Sea. O SubVulpes e os projetos relacionados são não oficiais e feitos por fãs, com código descompilado do jogo original. A Cryptic Sea não endossa nem tem nada a ver com eles.

Porém, os downloads incluem arquivos originais do jogo. Eles pertencem à Cryptic Sea, e nossa licença não cobre esses arquivos.

## Aviso de IA

Este repositório foi criado com a ajuda do OpenAI Codex, Claude Code e DeepSeek Harness para o código e a instrumentação. Maaaaasss, eu tive que orientar bastante a caçamba da IA para fazer o que eu queria da forma que queria...
