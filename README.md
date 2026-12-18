# Ys VI PS2 Voices

Play *Ys VI: The Ark of Napishtim* on Windows with Japanese or English voices from the US PlayStation 2 release. Keep the PC translation or switch supported dialogue to Konami's English script.

## Install

1. Download **ys6-voices.zip** from **Releases**. GitHub's automatic source archives are for developers.
2. Close the game and launcher. Extract the ZIP beside `ys6_win_dx9.exe`. Back up custom settings before updating. If a different mod uses `dsound.dll`, keep that file and check compatibility before installing.
3. Put your own uncompressed US PS2 disc image (`SLUS_209.80`, `.iso`) beside the executable. Allow about 2 GB of free space. Start the DX9 game and let it import both voice packs and the English dialogue. You can move the ISO away afterward.
4. Japanese voices are selected by default. To switch languages or adjust settings, close the game and open **config_dx9.exe → Voices Mod**.

The mod requires the Windows DX9 game. It has been tested on GOG, and a player has confirmed Steam support. Game executables, recordings, the ISO and the extracted dialogue are excluded from downloads.

## Features

- Adjust voice volume in the game or launcher and optionally lower the music during speech.
- Press **Use Special** during dialogue to toggle autoplay on keyboard or controller. The game remembers your choice.
- Hear Alma and Napishtim during voiced image captions.
- Check imported files with **Verify / Repair**. Replacing changed files requires confirmation and creates numbered backups.

Some lines have no matching recording. Menus and some dialogue keep the PC text. See the [full reference](Voice%20Mod%20Reference.txt) for manual installation, compatibility and troubleshooting.

## Reporting problems

Include the PC store, game language, voice language, scene and character. Logging is on by default. Copy the relevant `SAY` entry from `ps2/ys6voice.log` before restarting. To disable logging, set `Enable logging=false` in `ps2/ys6voice.ini` and restart. Please keep disc images, recordings and extracted scripts private.

## Development

[Build and test instructions](BUILDING.md) cover the 32-bit Windows toolchain. The [dialogue map](ys6voice_map.txt) pairs PC dialogue identifiers and caption names with audio filenames.

The mod code is licensed under [GPL-3.0-only](LICENSE). See [NOTICE.md](NOTICE.md) for attribution and third-party terms. This is an unofficial fan project. Game assets belong to their respective owners.

## Credit

- **zzRed255** — Project creator and testing.
- **OpenAI Codex (ChatGPT)** — Primary programming, reverse engineering assistance, debugging and optimization.
- **Anthropic Claude** — Initial research and implementation.
