# DW3 Port

A PC and Android port of **Digimon World 3** (Europe), built from the community
[decompilation](https://github.com/ReGame-Labs/dw3_decomp) of the game. It adds Latin American
Spanish (es-419) as an extra language and a mod platform (data tables, new content, images, audio,
stages, models) with a visual editor, the DW3 Mod Studio. *[Leer en español](LEEME.md)*

> **The game is not included.** This repository holds no game data: no text, graphics, audio,
> executables or disc files. You need your own disc image of Digimon World 3 (Europe), the
> En/Fr/De/Es/It one, as `.cue` + `.bin` or a single `.bin`; the port reads everything from it on
> your machine. It is a fan project, not affiliated with or endorsed by Bandai Namco or Sony.

**Players:** [download version 2.2.1](https://github.com/MxAlfredo/dw3_port/releases/latest), install it, and point it at your own disc.
**Modders:** open the [DW3 Mod Studio](#dw3-mod-studio) (included in the Windows and Linux downloads) or start with the [modding guide](docs/modding/README.en.md): a first mod in 5 minutes, where mods go on
each system (including Android), the tools and the file formats. Bugs and ideas: [issues](https://github.com/MxAlfredo/dw3_port/issues).

## Download

Get version **2.2.1** from **[Releases](https://github.com/MxAlfredo/dw3_port/releases/latest)** (each file is listed in
`SHA256SUMS`; older versions are on the same page):

| System | File |
|---|---|
| Windows (recommended) | `DW3Port-2.2.1-Setup.exe`: installer; it asks for your disc and, optionally, an emulator memory card |
| Windows, portable | `DW3Port-2.2.1-windows-portable.zip`: unzip anywhere, put your disc in `game/`, run `DW3.exe` |
| Linux (x86_64, glibc 2.34+, i.e. 2022 or newer) | `DW3Port-2.2.1-x86_64.AppImage`: make it executable and open it |
| Android 10+ (arm64) | `DW3Port-2.2.1-android.apk`: copy it to the device, open it and allow installing from this source; the app asks for your disc through the system file picker |

Each download has a `README.txt` / `LEEME.txt` with the controls, where your saves are and what to
do if something goes wrong.

## Quick start

1. Download the file for your system.
2. Install or unzip it, then start it.
3. When asked, pick your disc image (`.cue` or `.bin`). Optionally import a memory card from an
   emulator (`.mcd` / `.mcr`) to continue your saves.
4. Language: the game language menu lists Latin American Spanish next to the original languages.

## Status

Version 2.2.1 is a quick fix: the first start shows a progress screen instead of a black one and writes only the data the game reads, Android touch controls show on the first start, and the Studio has crash fixes.

Version 2.2.0 adds moddable DNA digivolution pairs, battle speed x3, safari seabed and tunnel stages, the Digimon Lab chart for mod partners, and a Studio with a tabbed partner window, inline techniques, upload buttons for every replaceable picture and motion slots grouped into whole techniques. Saves, settings and 2.1.0 mods load as they are (see the release notes). Bugs are welcome as issues: see [CONTRIBUTING.md](CONTRIBUTING.md) for what to include.

## DW3 Mod Studio

The downloads for Windows and Linux include the **DW3 Mod Studio**, a visual editor for mods (not on Android). Open it
by starting the game with `--studio`: `DW3.exe --studio` on Windows (from a terminal in the install folder, or a shortcut
with that argument), `./DW3Port-2.2.1-x86_64.AppImage --studio` on Linux. The game has to know your disc first (start it
once normally). With it you can:

- **Build stages** like in a game engine, by modes (Terrain, Objects, Characters & events, Story, Test): paint with the
  original stages' textures or your own materials, place pieces (stairs, bridges, ledges, buildings) and any object of the
  294 original stages with their collision copied exactly, add characters, talks, exits, events and battle zones, and
  press **Test (F5)** to play the stage at once. Original stages are changed through small patches that never touch them.
- **Edit content** with forms that read as words: Digimon (with their 3D model and motions), partners and their
  evolutions, techniques and attacks, items, cards, data tables, texts, audio and art, each showing what it changes
  against the original.
- **Preview** a Digimon's model in a 3D panel (battle camera, motions named by their use) and play a technique's whole
  animation in the game's own battle test.
- **Digivolve your way**: partners in tabs (evolution links, DNA pairs, lab chart and pictures, techniques edited in place),
  with upload buttons for every picture and model texture.
- **Add your own** emotes (from pictures or GIFs), materials and pieces, and check everything with the Problems panel
  before you share the mod.

The Studio never copies game data into a mod: art and models are used by reference and read from each player's own
disc. Its full description is in the [modding guide](docs/modding/README.en.md#2-where-things-live) (section 2, "DW3 Mod Studio").


## Modding

Everything a modder needs is in this repository:

- [`docs/modding/README.en.md`](docs/modding/README.en.md) (Spanish: [`README.md`](docs/modding/README.md)): the guide: mod folders,
  data tables, new Digimon, items, cards, images, audio, video, stages, models and how to load them. Assets live in one folder per topic
  (`stages/`, `cards/`, `partners/`, `digimon/`, `sprites/`, `menus/`...), the same in `data/` and in a mod; mods made for an earlier
  version move with the guide's [migration table](docs/modding/README.en.md#11-migrating-from-the-previous-format).
- [`pc/examples/`](pc/examples/README.md): two complete example mods (`training-field`: new stages with its own material and emote; `betamon-pack`: a partner pack with a quest) and a template; both are also in each release as zips.
- [`docs/`](docs/): file formats (`formats.md`), data tables, extended game state, stage data and the design
  decisions (`docs/decisions/`).
- [`tools/`](tools/): `model_export.py` / `model_import.py` (glTF models), `techcompat.py`,
  `file_names.py`, `image_atlas_preview.py`, `image_mod_palette.py`, with their tests. After
  `scripts/fetch_deps.sh`, `tools/extract_disc.py` is also there. All of them read your own disc.

Mods are read once at startup; the guide explains where the game looks for them.

## Building from source

You build the game's code from this repository plus its public dependencies, pinned in
`deps.lock`: the decompilation ([ReGame-Labs/dw3_decomp](https://github.com/ReGame-Labs/dw3_decomp)),
[OpenDriver2/PsyCross](https://github.com/OpenDriver2/PsyCross) and the PsyQ headers. `patches/`
holds our changes to the first two. The build produces a game that reads your disc at run time;
it does not need the disc to compile.

### Linux

Needs `git`, `gcc`, `make`, `cmake`, `python3` and the SDL2 and OpenAL development packages
(Debian/Ubuntu: `sudo apt install git build-essential cmake python3 libsdl2-dev libopenal-dev`).

```sh
scripts/fetch_deps.sh      # clone the dependencies at their pinned commits and apply patches/
make -C pc -j$(nproc)      # builds pc/build/boot
pc/build/boot              # asks for your disc
```

### Windows (cross-compiled from Linux with MinGW-w64)

Also needs `mingw-w64` and `curl`; the SDL2 and OpenAL Windows development packages are
downloaded, pinned and checksum-verified, into `~/.cache/dw3-win`.

```sh
scripts/fetch_deps.sh
pc/win/fetch_deps.sh
make -C pc TARGET=windows -j$(nproc)    # builds pc/build-win/boot.exe (make_release renames it DW3.exe)
```

### Android (Docker)

Needs Docker. The image (JDK, Android SDK, NDK) and every download are pinned and checksum-verified.

```sh
scripts/fetch_deps.sh
pc/android/build.sh apk                 # debug APK: pc/android/app/build/outputs/apk/debug/app-debug.apk
```

`pc/android/build.sh release <version>` makes the signed release APK; see "Maintainers" below.

### Tests

Host tests with no disc build and run with, for example, `make -C pc tabletest`, `make -C pc modeltest`
or `make -C pc stagemodtest`. The Python tool tests run with `python3 -I tools/test_model_import.py`
(also `test_model_export.py`, `test_techcompat.py`). Checks that read a disc take `DISC=<your .bin>`.

## Maintainers: how releases are made

Releases are built on a Linux machine with MinGW-w64, NSIS (`makensis`), Docker and the tools
above, from a clean checkout after `scripts/fetch_deps.sh`:

```sh
pc/make_release.sh <version>      # e.g. 2.2.1
```

It writes `pc/build-release/<version>/`: the Windows installer and portable zip, the Linux AppImage
(built in an old-glibc container), the signed Android APK, `SHA256SUMS`, and the player guides
`README.txt` / `LEEME.txt`. It refuses to finish if any download carries a disc image, memory card or
settings file. The Android signing key is **never** in the repository: it lives in `DW3_KEY_DIR`
(default `~/.config/dw3port`: `android-release.keystore` plus its password file, created on first
use). Back it up: an APK signed with another key cannot update an installed one. Upload the files
and `SHA256SUMS` to a new GitHub release.

## Credits and license

The port's own code is MIT licensed ([LICENSE](LICENSE)). It builds on the work of others: see
[CREDITS.md](CREDITS.md) and [pc/release/THIRD-PARTY.txt](pc/release/THIRD-PARTY.txt). The license
covers our code, not the text, graphics or audio of the game. Contributions: see
[CONTRIBUTING.md](CONTRIBUTING.md).
