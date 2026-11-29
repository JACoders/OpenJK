# OpenJK-rpmod

A Jedi Academy multiplayer client, built on [OpenJK](https://github.com/JACoders/OpenJK), with tools that work alongside **RPMod**, the JEDI clan's roleplay mod.

[![build](https://github.com/Ber-til/OpenJK-rpmod/actions/workflows/build.yml/badge.svg)](https://github.com/Ber-til/OpenJK-rpmod/actions/workflows/build.yml)
[![release](https://img.shields.io/github/v/release/Ber-til/OpenJK-rpmod)](https://github.com/Ber-til/OpenJK-rpmod/releases/latest)

## What it is, and what it isn't

OpenJK-rpmod is not a replacement for RPMod, and doesn't try to recreate what RPMod does. It adds tools on top of what RPMod and OpenJK already give you, to make building scenes, events and stories easier, plus quality-of-life features for everyone.

Most of it lives in the engine, so it works with the game module RPMod's server loads. The tools send RPMod's own commands (`rpmodel`, `rpeffect`, `npc`, `rpsound`...), so your usual RPMod permissions apply.

## What's in it

- **Managers** for models, NPCs, shaders, effects, sounds and music: browse every asset your game has, preview it, place it from a free camera, and send it with one click
- **Storyteller**: missions made of steps, played on cue or armed to play when someone walks in, says or uses something
- **Cinematic Manager**: whole cut scenes on one timeline, camera shots, actors, effects and sounds, played for everyone at once
- **Map Editor**: move or hide parts of the map, add models, lights, fog, sounds and triggers, and share them
- **Chat and console**: languages, long chat in parts, capitals, colours while typing, console settings, selection and find, a console key of your own
- **Small things**: radial menus, saber styles, saber light, emote preview, wall stick, toggle crouch, widescreen text and more

Everything is described in [FEATURES.md](FEATURES.md), the commands and settings are in [COMMANDS.md](COMMANDS.md), and what changed in each version is in [CHANGELOG.md](CHANGELOG.md).

### Shared through C1B3R

A few features reach other players through C1B3R, until RPMod supports them itself. Only players with this client, up to date, see them, and C1B3R decides who may send them (a game linked in Discord; the tools for RPMod admins). They're listed in [FEATURES.md](FEATURES.md#shared-through-c1b3r).

## Installing

You need Jedi Academy installed, from [Steam](https://store.steampowered.com/app/6020/) or [GOG](https://www.gog.com/game/star_wars_jedi_knight_jedi_academy) for example.

The RPMod launcher installs it for you. By hand:

1. Install [OpenJK](https://github.com/JACoders/OpenJK/releases) into Jedi Academy's `GameData` folder, if it isn't there yet (the RPMod launcher's **Use OpenJK if available** does it): OpenJK-rpmod uses its SDL2 and OpenAL.
2. [Download the latest release](https://github.com/Ber-til/OpenJK-rpmod/releases/latest) for your system: `OpenJK-rpmod-windows-x86.zip` on Windows.
3. Extract everything in it into `GameData` too. For Steam that's `<Steam folder>/steamapps/common/Jedi Academy/GameData/`. On Linux and macOS, extract the archive there the same way.

Its files have names of their own, `openjk-rpmod.x86.exe` and the renderers `rd-rpmod-vanilla_x86.dll` and `rd-rpmod-vulkan_x86.dll`, so OpenJK-rpmod and vanilla OpenJK sit side by side without overwriting each other. `cl_renderer` keeps the usual names (`rd-vanilla`, `rd-vulkan`), and OpenJK-rpmod loads its own renderer for each.

## Building

The client is built 32-bit (x86), as RPMod's game modules are. On Windows, from an *x86 Native Tools Command Prompt* for Visual Studio:

```
cmake -B build-x86 -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build-x86 --target openjk-rpmod.x86 rd-rpmod-vanilla_x86 rd-rpmod-vulkan_x86
```

then copy `build-x86/openjk-rpmod.x86.exe` and the renderers (`rd-rpmod-*_x86.dll`) into `GameData`. OpenJK's [compilation guide](https://github.com/JACoders/OpenJK/wiki/Compilation-guide) covers the rest, Linux and macOS included.

Bugs and ideas go in the [issues](https://github.com/Ber-til/OpenJK-rpmod/issues).

## License and credits

OpenJK-rpmod is free software under the GPLv2, as OpenJK is: see [LICENSE.txt](LICENSE.txt).

It's built on the work of the [OpenJK team](https://github.com/JACoders/OpenJK#maintainers-full-list-jacoders) and [its contributors](https://github.com/JACoders/OpenJK/graphs/contributors), who keep Jedi Academy running on today's systems. Changes to OpenJK itself belong [upstream](https://github.com/JACoders/OpenJK).

The icon is the logo of the [JEDI](https://www.jediholo.net) clan, used with JEDI's leave under its own license, not the GPL: CC BY-NC-ND 3.0, with an exception for JEDI's members (see [shared/icons/OpenJK-rpmod-LICENSE.txt](shared/icons/OpenJK-rpmod-LICENSE.txt)).
