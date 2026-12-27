# Building Ys VI PS2 Voices

Install [MSYS2](https://www.msys2.org/) on Windows. In an MSYS2 terminal, run

    pacman -S --needed mingw-w64-i686-gcc mingw-w64-i686-zlib

Open PowerShell in the folder containing main.c and run

    $env:Path = "C:\msys64\mingw32\bin;$env:Path"
    .\build.ps1

Adjust the MSYS2 path if needed. The game needs a 32-bit DLL even on 64-bit Windows. The build script checks the compiler target and writes out\dsound.dll. No game data is needed to compile.

## Testing a local build

Install the player ZIP as described in [README.md](README.md). Close the game and launcher, back up dsound.dll, and replace it with out\dsound.dll. Keep the release's ps2 folder for the menu artwork and launcher previews. The source includes ys6voice_map.txt and ys6voice.ini.example for the map and default settings. The installed INI is named ps2\ys6voice.ini.

Run this logging smoke test from the source directory. It checks the default, explicit opt-out and re-enabling with temporary files.

    New-Item -ItemType Directory -Force build | Out-Null
    gcc -O2 tests/test_logging.c -o build/test_logging.exe -luser32 -lkernel32 -lwinmm '-l:libz.a' -lcomctl32 -lgdi32 -lgdiplus
    .\build\test_logging.exe

## Launcher and autoplay tests

The launcher uses Windows GDI+ to scale the optional PNG. To run the launcher
test from the source directory, create a build folder and compile with

    gcc -O2 tests/config.c -o build/config.exe -luser32 -lkernel32 -lwinmm -l:libz.a -lcomctl32 -lgdi32 -lgdiplus

Pass the path to config_dx9.exe as the first argument. For image checks, put
script-comparison.png and auto-preview.png in build/config-test/assets and pass image as the second
argument.

For autoplay tests, compile tests/test_read_auto.c with the same libraries
as the launcher test. Run the resulting executable from the source directory.
The test uses build/auto-feedback for its temporary audio and settings.

## Timed dialogue test

Build tests/test_auto_advance.c with the launcher test libraries. Run it
without arguments. The test simulates an active audio queue and runs
the x86 timing hook for all 90 entries. Both localizations of Isha's
first boss scream must resume at the native textbox close instruction
with audio still active. The other 88 entries retain their voice waits.

## Tabula playback test

Compile tests/test_tabula.c with the launcher test libraries. Pass the
installed ps2 directory with a trailing slash. This reads both imported
voice sets and simulates the audio device and picture callbacks. It checks
all 40 recordings and early dismissal without modifying the game files.

The US disc uses S_4000/SelTaburasu1 through SelTaburasu5. After showing
the picture and waiting 60 ticks, each script branches on language and
issues 0x1290 commands for individual recordings. Both PC languages
retain the show, delay, input wait and hide. The mod starts at the input
wait and chains parts on audio completion. To check in game, try each
colour in both languages and dismiss a reading partway through. Check
the TABULA entries in the log for order and cancellation.

## Compact dialogue tests

Compile tests/test_script.c and tests/test_disc_repair.c with the same
libraries as the launcher test. Run test_script with the ps2 directory
containing script/konami.bin followed by a reference directory containing
Data.ysd and ys6voice_map.txt. End both paths with a forward slash.
It compares formatted text for every indexed page and checks mapping routes.

Run test_disc_repair with the ISO directory and a new scratch directory.
Allow 2 GB for temporary audio. It creates a fresh import, tests damaged
files and checks their recovery. Keep generated game data out of releases.

## Import and verification

The importer checks both archive CRCs before publishing new audio on a
fresh install. It collects sector-aligned headers in the same pass. The
decoder reserves space for the WAV header so each clip takes one write.
Bulk work runs on one thread at reduced priority where supported, with
periodic pauses. The normal startup check skips this work.

Verify compares the actual bytes using a reusable 256 KiB buffer. On
differences it retains a short-lived plan with clip offsets, filenames,
flags and optionally the compact dialogue. Keep the read-only ISO handle
open across the confirmation prompt so repair uses the same validated
source. Repair rechecks flagged destinations before backing up and
replacing them. Cancel releases the plan. No scan cache is written to disk.

## English picture tests

Compile tests/test_captions.c with the launcher test libraries. Pass the
directory containing the US ISO and a new scratch directory. The test
uses stand-in audio indexes to exercise an upgrade, then checks the 23
images, all four voice and script combinations, caching, fallback and repair. It simulates D3D
texture creation. The scratch directory contains private game data.

caption_import.h reads four compressed scene blocks and expands their
indexed textures to BGRA. caption_draw.h substitutes the texture at the
native texture comparison before SetTexture. The three-entry cache loads on demand. Check in-game with both
voice languages and the Konami dialogue option off and on.
