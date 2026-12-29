# Ys VI PS2 Voices

Play the Steam/GOG version *Ys VI: The Ark of Napishtim* with Japanese or English voices from the US PlayStation 2 release. You can also pick between XSEED or Konami's English script.

## v1.1.1

The first boss's cutscene timing has been fixed. To update from v1.1.0, replace only the Voices mod's `dsound.dll`. Keep your existing `ps2` folder, so no new extraction is needed.

## Install

1. Download **ys6-voices-v1.1.1.zip** from **Releases**.
2. Close the game and launcher. Extract the ZIP beside `ys6_win_dx9.exe`.
3. Place your own US PS2 disc image (`SLUS_209.80`, `.iso`) in the root game folder. Start `ys6_win_dx9.exe` and let it import both voice packs, English dialogue and textures. You can move or delete the ISO afterward.
4. Japanese voices are selected by default. To switch languages or adjust settings, close the game and open `config_dx9.exe` and select the new **Voices Mod** tab.

The mod requires the Windows DX9 game. It has been tested on Steam and GOG. Game executables, recordings, the ISO and the extracted dialogue are not included in the downloads, so I probably won't be sued.

## Features

- Choose between Japanese or English voice acting.
- Adjust voice volume in the game or launcher and optionally lower the music volume when a voice file is playing.
- Press **Use Special** during dialogue to toggle autoplay on keyboard or controller, with adjustable autoplay speed.
- Option to use Konami's English localization, which is recommended for those who want to play with the English voices.
- Additional options can be tweaked in `ps2/ys6voice.ini`, but it is not necessary for the average user.
- Built-in Verify / Repair feature in the launcher for missing or damaged voice files.

  **How to update** Put your US ISO back beside the game for one launch to add the pictures to `ps2/assets`. Existing audio and settings are preserved by the importer.
- Check imported files with **Verify / Repair**. Replacing changed files requires confirmation and creates numbered backups.

Some lines have no matching recording. Menus and some dialogue keep the PC text. See the [full reference](Voice%20Mod%20Reference.txt) for manual installation, compatibility and troubleshooting.

## Reporting problems

Include the PC store, game language, voice language, scene and character. Logging is on by default. To disable logging, set `Enable logging=false` in `ps2/ys6voice.ini` and restart.

## Development

[Build and test instructions](BUILDING.md) cover the 32-bit Windows toolchain. The [dialogue map](ys6voice_map.txt) pairs PC dialogue identifiers and caption names with audio filenames.

The mod code is licensed under [GPL-3.0-only](LICENSE). See [NOTICE.md](NOTICE.md) for attribution and third-party terms. This is an unofficial fan project. Game assets belong to their respective owners.

## Credit

- **zzRed255** — Project creator and testing.
- **OpenAI Codex (ChatGPT)** — Primary programming, reverse engineering assistance, debugging and optimization.
- **Anthropic Claude** — Initial research and implementation.
