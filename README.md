# Escape From Lavender Town — PSP

An unofficial native C port of **Escape From Lavender Town** for the Sony PlayStation Portable, optimized for the original PSP-1000 (32 MB RAM).

The original Windows game was created by supmaster004 (Adrien Dittrick) using GameMaker 8.0. This project is a fan port, not an official release or an emulator.

## Features

- All seven story rooms, with the original maps, dialogue, music and horror effects adapted to the PSP.
- Tested on real PSP-1000 hardware at 222 MHz CPU / 111 MHz bus, with 30 Hz game logic and a square, non-stretched display mode.
- Configurable buttons, D-pad and analog movement, and native-resolution menu and story text.
- Cached MP3 playback with streaming fallback, short PCM sound effects, smooth stereo mixing and lossless LZ4 graphics compression.
- Approximately 10 MiB of generated resources (about 91% smaller than the earlier uncompressed PSP build).
- Optimized scanline rendering, unchanged-frame skipping and DMA framebuffer transfers where supported.
- Improved normal-world dialogue layout and VBR encoding for the introductory music.
- No automatic diagnostic logs or screenshot files are written during gameplay.

## Build from source (Linux / WSL)

The original Windows executable and extracted game assets are **not included**. Obtain your own copy of the original game. The extractor supports the specific GameMaker 8.0 executable with SHA-256:

```text
9036c65dff966ce6cbc5a2e48ff046f32ee5466f705abcd23040f7685ac6da4f
```

Install PSPSDK/PSPDEV and the host tools. On Ubuntu/WSL:

```sh
sudo apt update
sudo apt install build-essential python3 python3-pil ffmpeg libfluidsynth3 liblz4-1 timgm6mb-soundfont curl
```

Package names may vary by distribution. A working PSPSDK toolchain (`psp-config`, `psp-gcc`, `pack-pbp`) is also required.

From the repository root:

```sh
bash prepare_assets.sh /path/to/escape_from_lavender_town.exe
bash build_psp.sh
```

Use `PSPDEV=/path/to/pspdev bash build_psp.sh` if the toolchain is not installed in `~/pspdev`. You can optionally pass a GM SoundFont as the second argument to `prepare_assets.sh`. The default is TimGM6mb.sf2. MIDI rendering and MP3 output can vary slightly with host library versions; the Windows EXE is parsed without being executed.

The asset preparation step creates local `original/`, `data/`, `compact/` and generated headers in `src/`. These are excluded from version control. The build verifies all seven MP3 streams with the host decoder before compiling and packaging the PSP executable. The pinned minimp3 source is bundled or fetched by `tools/fetch_minimp3.sh` if missing.

## Installation

Copy the entire generated directory `dist/PSP/GAME/EscapeFromLavenderTown/` into `PSP/GAME/` on the Memory Stick of a PSP that supports homebrew. Keep `EBOOT.PBP` and its `data/` directory together. Launch the game from the XMB.

## Controls

| Button | Default action |
| --- | --- |
| D-pad / analog stick | Move |
| Cross (X) | Action / interact |
| START | Start game |
| SELECT | Controls menu (during the introduction) |
| L | Switch display mode |
| HOME | Story transition to the cursed world (when available); exit at the ending |

The controls menu supports remapping and resetting to defaults. Only control settings are saved alongside the executable. HOME handling during the story is adapted to PSP system behavior. Square is available for custom bindings.

**Content warning:** the game includes sudden sounds, unsettling imagery and flashing visuals. Use moderate volume.

## Tests

After preparing the assets:

```sh
bash tests/run.sh
```

This exercises all seven rooms, 22 interactions, 11 traversed warps, all 11 sound IDs, pixel equality when unchanged frames are skipped, controls, dialogue layout, menu animation and audio mixing. MP3 playback tests run as part of the PSP build.

## Credits and rights

- Original game: supmaster004 (Adrien Dittrick).
- PSP port: askq5-sys.
- GameMaker executable format reference: [OpenGMK](https://github.com/OpenGMK/OpenGMK).
- MP3 decoder: [minimp3](https://github.com/lieff/minimp3), with its original license retained in `third_party/minimp3/` when bundled.
- Original game assets, music, characters and other third-party material belong to their respective rights holders. This repository does not distribute the original executable or generated game resource packs. No license to the original game assets is granted by this project.
