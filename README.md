# Final Fight 2 Arcade Edition: ROM builder

[![Final Fight 2 Arcade Edition V1.0: a 3-player run on MiSTer (JTCPS1)](https://img.youtube.com/vi/qDyi2uDTB10/maxresdefault.jpg)](https://www.youtube.com/watch?v=qDyi2uDTB10)

**[Watch on YouTube](https://www.youtube.com/watch?v=qDyi2uDTB10):** the 1.0 release on MiSTer's JTCPS1 core, three
players at once, from power-on and attract mode into the game.

Final Fight 2 Arcade Edition (FF2AE) is Capcom's 1993 Super NES game Final Fight 2, ported by AMMO to a real
Capcom CPS-1 arcade board: the same hardware as Final Fight, Street Fighter II and Mega Man: The Power Battle. The game
was rebuilt from the ground up as a coin-op game: a new engine in C on the board's 68000, attract mode to ending, up to
three players at once, and its music and sound on the board's own YM2151 and OKI sound chips. It runs on the CPS-1 in
Mega Man: The Power Battle's ROM layout (B-board RCM63B, CPS-B-21, 68000 at 12 MHz), so it plays on a real board, on
MAME and HBMAME, on MiSTer (JTCPS1 core) and on Darksoft's CPS-1 Multi.

As far as we know, this is the first time a home-console game has been brought to the CPS-1 as a complete arcade
game: coin-op play from attract mode to ending, up to three players at once, and its own music and sound on the
board's own sound chips.

This repository builds the game's ROM files from **your own copy of the Super NES game**.

**It contains no Capcom copyrighted material, and it can be freely distributed.** Every Capcom graphic, sound and
data byte in the output is read from the Final Fight 2 ROM you supply (and, for the MAME set, the PLD files from your
own `megaman.zip`), on your own computer, at build time. The
repository and its Docker image hold only the game's source code, the conversion tools and a standard Linux
toolchain.

## What's new in 1.1

- Characters no longer slide 1 pixel against the floor while the screen scrolls. Sprite positions now round the same
  way as the background's scroll, so a standing character stays put on the ground.
- Characters no longer jump 1 pixel when they turn around. Left-facing sprites now line up with the stretched Super NES
  picture as closely as right-facing ones.
- Gameplay is unchanged. Only the three program ROM files differ from 1.0; the graphics and sound ROMs are the same. To
  update, build again with the 1.1 image (`expected_hashes.txt` lists the 1.1 files).

## Quick start: make the ROMs from the release

You need an Intel or AMD PC with Windows 10/11 or Linux, Docker (on Windows: [Docker Desktop](https://www.docker.com/products/docker-desktop/), started), and your own **Final Fight 2 (USA)** Super NES ROM.

1. Make a folder named `ff2ae`, and inside it a folder named `in`. Put your ROM in `in` and name it `ff2.sfc`.
   For MAME, also put your own `megaman.zip` in `in` (see "MAME and the PLD files").
2. Download [`ff2ae-builder.tar.gz`](https://github.com/CodyTravers/FF2AE_CPS1_AMMO/releases/download/v1.1/ff2ae-builder.tar.gz)
   from the [v1.1 release](https://github.com/CodyTravers/FF2AE_CPS1_AMMO/releases/tag/v1.1) into the `ff2ae` folder.
3. Open a terminal in the `ff2ae` folder (Windows: PowerShell) and load the builder. You only do this once:

   ```
   docker load -i ff2ae-builder.tar.gz
   ```

4. Make the ROMs.

   Windows (PowerShell):

   ```
   mkdir out
   docker run --rm -v "${PWD}\in:/in:ro" -v "${PWD}\out:/out" ff2ae-builder
   ```

   Linux:

   ```
   mkdir -p out
   docker run --rm --user "$(id -u):$(id -g)" -v "$PWD/in:/in:ro" -v "$PWD/out:/out" ff2ae-builder
   ```

   It takes about 15 minutes. The last line should read `RESULT: every file matches the official build`.
5. The ROMs are in `out`, one folder per system: `MiSTer`, `Darksoft`, `MAME` and `HBMAME`. See "What comes out"
   for where each one goes. MiSTer, Darksoft and MAME work as they are. HBMAME needs a build that has the `ff2ae`
   game added: standard HBMAME does not include it, and the source patch for it is `src/tools/hbmame/ff2ae_entry.patch`.

Podman, Fedora and other SELinux systems, and building the image yourself instead of downloading it, are covered in
"Steps" below.

## About this port

Final Fight 2 Arcade Edition brings Capcom's 1993 Super NES game Final Fight 2 to the CPS-1 arcade board, the hardware the original Final Fight ran on.

It is a close port. It does not copy the SNES video frame for frame, and it does not copy the music note for note. The aim is to keep what the Super NES version does well, carry over to the CPS-1 what made it a great console game, and make it play strong as an arcade game. It runs as a coin-op from attract mode to the ending, with up to three players at once.

### Where the CPS-1 is more limited than the SNES

**Sound.**
- The SNES sound system (Sony SPC700 with its S-DSP) plays 8 sampled voices at 32 kHz. Each voice has its own pitch, and the system has a hardware echo.
- The CPS-1 has a Z80 sound CPU driving two chips:
  - a Yamaha YM2151 FM synthesiser (8 channels);
  - an OKI MSM6295 sample player: 4 channels of 4-bit ADPCM at about 7.6 kHz, each sample at one fixed pitch, and no echo.
- On the SNES, Final Fight 2's music is made entirely of samples. So every song was re-arranged for FM synthesis plus ADPCM samples, and the sound effects were converted to the OKI's lower sample rate.
- The OKI can't change a sample's pitch, so a sound played at several pitches is stored once per pitch. The cymbal crash is an example.

**Transparency.**
- The SNES can blend layers for see-through effects.
- The CPS-1 has no blending: each pixel is either drawn or left clear.
- Where the SNES game shows something see-through, FF2AE uses dithering: a checkerboard of drawn and clear pixels.

### Where the CPS-1 is stronger

**CPU.** The CPS-1's main CPU is a Motorola 68000 with sixteen 32-bit registers. FF2AE uses the board of Mega Man: The Power Battle, which runs it at 12 MHz (Final Fight's own board runs it at 10 MHz). The SNES CPU, a 65C816-based chip, runs at up to 3.58 MHz. The 68000 has considerably more processing power. That extra power, together with the CPS-1's room for more sprites on screen, is a large part of what makes three players at once possible; the Super NES version allows two.

**Screen.** The CPS-1 screen is 384 × 224 pixels, against the SNES's 256 × 224. The Super NES art was adapted to fill the wider screen.

**Open tool chains.** Open-source compilers support both the 68000 and the Z80 well. FF2AE is built with GCC (the 68000 game code) and SDCC (the Z80 sound driver). Both are included in the builder's Docker image.

## Legal note

FF2AE is a free fan project. It is not official, and it is not licensed, endorsed or supported by Capcom. Capcom owns
Final Fight 2, the Final Fight trademark and every one of the game's assets: its graphics, music, sound and data.

No ROMs and no Capcom data are included here, and none will be provided. Please do not ask for them. To use this
builder you must own the Super NES game and supply your own, legally obtained dump of it.

The game shows this text at power-on:

```
DISCLAIMER
This work is neither official nor licensed by CAPCOM.
This is a free fan game.
AMMO does not hold any copyright over the assets and the Final Fight trademark, as these are all properties of CAPCOM.
```

## Requirements

- An x86-64 PC (Intel or AMD) running Windows 10 or 11 or Linux. ARM computers (Apple Silicon Macs, ARM Windows
  laptops) are not supported.
- Windows: [Docker Desktop](https://www.docker.com/products/docker-desktop/) with its WSL 2 back end.
  Linux: Docker Engine or Podman.
- About 4 GB of free memory and 2 GB of free disk space.
- **Final Fight 2 (USA) for the Super NES**, unmodified, as a file named `ff2.sfc`:

  | | |
  | --- | --- |
  | Size | 1,310,720 bytes |
  | CRC32 | `8c37ff55` |
  | SHA-256 | `744d1a16c3f99970283597ae8f43b7c3621c5f995c4566ef24b8d70b0692007b` |

  A copy with a 512-byte copier header (1,311,232 bytes) is accepted too: the header is dropped. Rename your file to
  `ff2.sfc` if it has another name. Other regions, revisions, patched ROMs and bad dumps are refused.
- **MAME only:** your own MAME `megaman` set (`megaman.zip`, Mega Man: The Power Battle). See "MAME and the PLD files"
  below. HBMAME, MiSTer and Darksoft need only the Super NES ROM.

## Steps

### 1. Prepare a folder

Make a working folder with an `in` folder inside it, and put your ROM there:

```
ff2ae/
  in/
    ff2.sfc          your Final Fight 2 (USA) ROM
    megaman.zip      optional: your MAME megaman set (for the MAME set's PLD files)
```

### 2. Get the builder image (once)

Build the image from this repository's `Dockerfile`, or load the ready-made image file. Both give the same tools
and the same output.

**Build it from the Dockerfile (the main way).** Clone or download this repository, open a terminal in its folder,
and run:

```
docker build -t ff2ae-builder .
```

(Podman: `podman build -t ff2ae-builder .`.) This downloads Ubuntu 24.04 and its packages, at the fixed versions the
`Dockerfile` pins, and takes a few minutes.

**Or load the image file (a convenience download).** Download `ff2ae-builder.tar.gz` from this repository's Releases
page, <https://github.com/CodyTravers/FF2AE_CPS1_AMMO/releases>, into the working folder. Its SHA-256 is
`f684d4b6131af02d32cbaabfbc1cdbe1dcb9bde5e55f7fb37cba0393d209f4cf` (1.1). Then:

- Windows (PowerShell, in the working folder): `docker load -i ff2ae-builder.tar.gz`
- Linux, Docker: `docker load -i ff2ae-builder.tar.gz`
- Linux, Podman: `podman load -i ff2ae-builder.tar.gz`

### 3. Run it

Open a terminal in the working folder (the one that holds `in`).

**Windows** (PowerShell, Docker Desktop running):

```
mkdir out
docker run --rm -v "${PWD}\in:/in:ro" -v "${PWD}\out:/out" ff2ae-builder
```

**Linux, Docker:**

```
mkdir -p out
docker run --rm --user "$(id -u):$(id -g)" -v "$PWD/in:/in:ro" -v "$PWD/out:/out" ff2ae-builder
```

**Linux, Podman** (rootless; the `:Z` labels are needed on SELinux systems such as Fedora and are harmless elsewhere):

```
mkdir -p out
podman run --rm -v "$PWD/in:/in:ro,Z" -v "$PWD/out:/out:Z" ff2ae-builder
```

On a Linux system with SELinux enforcing (Fedora, RHEL and similar), Docker needs the same labels: add `,Z` to the
`in` volume and `:Z` to the `out` volume as in the Podman line, or the builder cannot read your ROM (it then stops
with exit code 2, as for a refused ROM).

A loaded image file is named `docker.io/library/ff2ae-builder:latest`; if your Podman does not find `ff2ae-builder`
by that short name, give the full name instead.

The builder needs no network connection (you can add `--network=none`). A build takes about 15 minutes. It prints
each step, and its last line says whether the result matches the official build (see "Exit codes").

## What comes out

Everything is written to `out/`:

| Path | For |
| --- | --- |
| `MAME/roms/megaman.zip` | MAME 0.264 or later: the game as the `megaman` set |
| `MAME/plugins/ff2ae/` | the `ff2ae` MAME plugin: player 3, the game's factory DIP switches, the test switch as a toggle |
| `HBMAME/roms/ff2ae.zip` | HBMAME with the `ff2ae` driver entry (native player 3, the game's own DIP sheet) |
| `MiSTer/_Arcade/Final Fight 2 Arcade Edition (CPS-1).mra` | MiSTer: the MRA, for the JTCPS1 core |
| `MiSTer/games/mame/ff2ae.zip` | MiSTer: the ROM zip the MRA loads |
| `Darksoft/games/ff2ae/` | Darksoft CPS-1 Multi: the game folder |
| `SHA256SUMS.txt` | the SHA-256 of every file above |

- **MAME:** copy `megaman.zip` into a ROM folder of its own (not over a real Mega Man: The Power Battle set) and the
  `ff2ae` folder into MAME's `plugins` folder, then start `megaman` with `-plugin ff2ae`. MAME reports "WRONG
  CHECKSUMS" for the game files, because they are not Mega Man's; that is expected, and the game runs. Without the
  plugin the game runs with two players only.
- **HBMAME:** copy `ff2ae.zip` into HBMAME's `roms` folder. Your HBMAME must have the `ff2ae` driver entry.
- **MiSTer:** copy the `MiSTer` folder's contents to the root of the SD card (`/media/fat`), cold-boot the MiSTer, and
  load the game from the arcade list. The JTCPS1 core is not included; it comes with MiSTer's own updates.
- **Darksoft CPS-1 Multi:** copy `games/ff2ae/` into the `games/` folder of the Multi's microSD card, then run FAT
  Sorter on the card. The folder is set for Mega Man: The Power Battle's board. Player 3 needs Darksoft's 3P/4P cable
  add-on.

On every target the game starts as a 2-player cabinet. For 3 players, set DIP switch C5 On ("Players: 3" in HBMAME's
and MiSTer's DIP menus), or under MAME start it with the environment variable `FF2AE_PLAYERS=3`.

## Continues and the three endings

**Continuing.** When the last player still in play loses their last life, to the enemies or to the clock, the
CONTINUE countdown starts at once (10 down to 0). Press Start, or button 1 or 2, with a credit in the machine (or with
free play on) to continue, then choose a fighter in the PLAYER SELECT countdown. Every player who continues drops
back in where the players fell, with the enemies, the clock and the screen as they were (after a time-out the clock
starts again at 99). A player who runs out of lives while the others are still playing can continue from their own
panel and drop straight back in. DIP switch C7 turns continues off; with A7 On a start costs 2 credits and a continue 1.

**The endings.** On the Super NES the ending depends on the difficulty mode. In this arcade edition it depends on
how many continues were used in the whole game, all players added together:

| Continues used | Ending |
| --- | --- |
| none | the full ending: Maki's letter, Guy on the ship and THANK YOU FOR PLAYING |
| one | the middle ending |
| two or more | the short ending |

With one or more continues, the last screen reads TRY WITH FEWER CONTINUES! in place of the Super NES's CHALLENGE
THE OTHER MODE!.

## DIP switches

Every switch Off is the factory setting. These are the game's own names: HBMAME and MiSTer's DIP menu show them,
and so does the test menu's "6 DIP SWITCH" screen. On a real board or a Darksoft Multi, set them on the B-board's
switch banks A, B and C.

| Switches | Setting | Choices (* = factory) |
| --- | --- | --- |
| A1-3 | Coin A (slots 1 and 3) | 1 coin 1 credit*, as Final Fight's sheet |
| A4-6 | Coin B (slot 2) | 1 coin 1 credit*, as Final Fight's sheet |
| A7 | 2 credits to start, 1 to continue | Off*, On |
| A8 | Infinite time | Off*, On |
| B1-3 | Difficulty | Normal* (all Off) ... Medium (all On), 8 levels |
| B4-5 | Difficulty 2 | Normal*, Easy, Hardest, Hard |
| B6-7 | Extra life | 100k*, 200k, 100k and every 200k, none |
| B8 | Players hit each other | Yes* (Off), No (On) |
| C1-2 | Lives | 2*, 3, 4, 1 |
| C3 | Free play | Off*, On |
| C4 | Freeze | Off*, On |
| C5 | Players | 2* (Off), 3 (On) |
| C6 | Demo sounds | On* (Off), Off (On) |
| C7 | Allow continue | Yes* (Off), No (On) |
| C8 | Game mode | Game* (Off), Test (On) |

**MAME** runs the game as Mega Man, so its DIP menu shows Mega Man's names for the same switches. The `ff2ae` plugin
makes every switch read Off (the factory settings above) unless a setting in MAME's DIP menu is changed from Mega
Man's default; the switches of a changed setting then reach the game as the menu sets them. The test menu's DIP
SWITCH screen shows what the game makes of them.

| Mega Man's name in MAME | Switches | This game's use |
| --- | --- | --- |
| Coinage | A1-5 | Coin A, part of Coin B |
| Coin slots | A6-7 | part of Coin B, 2 credits to start |
| Unknown | A8 | Infinite time |
| Difficulty | B1-2 | part of Difficulty |
| Time | B3-4 | part of Difficulty, Difficulty 2 |
| Voice | B7 | part of Extra life |
| Unknown | B8 | Players hit each other |
| Flip Screen, Demo Sounds | C1, C2 | Lives |
| Allow Continue | C3 | Free play |
| Unknown | C7 | Allow continue |
| Game Mode | C8 | Test mode |

Switches B5, B6, C4, C5 and C6 have no setting in Mega Man's sheet. For 3 players under MAME, start it with the
environment variable `FF2AE_PLAYERS=3`. HBMAME shows this game's own sheet and is easier for DIP changes.

**Test menu** (Mega Man's layout): press the test switch (F2 in MAME and HBMAME) during the attract, or set C8 On at
power-on. Under MAME with the plugin, and in HBMAME, F2 is a toggle like a cabinet's switch: press it again to turn
it off. 1P up/down chooses, 1P button 1 selects. Screens: 1 INPUT, 2 OUTPUT, 3 SOUND & VOICE, 4 COLOR BAR,
5 DOT CROSS HATCH, 6 DIP SWITCH, 7 MEMORY CHECK, 8 EXIT.

## MAME and the PLD files

MAME's `megaman` set includes ten PLD files from the original board. MAME will not start the set without them
("Required files are missing, the machine cannot be run"). They are Capcom's, so the builder cannot carry them. Any
one of these works:

- put your `megaman.zip` in `in/` before the build: the builder checks its ten PLD files against MAME 0.264's CRCs and
  copies them into the MAME set (nothing else is taken from it); or
- keep your original `megaman.zip` in a second ROM folder listed after this one, for example
  `-rompath "roms;roms_original"`; or
- extract the ten PLD files (`buf1`, `ioa1`, `prg1`, `rom1`, `sou1`, `rcm63b.1a`, `iob1.12d`, `bprg1.11d`,
  `ioc1.ic7`, `c632.ic1`) into a folder `roms/megaman/` beside `roms/megaman.zip`.

A copy of your original set under another file name (for example `roms/megaman_original.zip`) is not searched by
MAME. HBMAME's `ff2ae` set, MiSTer and Darksoft need no PLD files.

## Exit codes and the ROM check

The first step checks your ROM: its size, its internal header and checksum, then its CRC32 and SHA-256. If anything
differs, the builder prints `ROM REFUSED:` with the reason, writes nothing, and stops.

| Exit code | Meaning |
| --- | --- |
| 0 | built, and every output file matches the official build |
| 2 | ROM refused (wrong file, wrong region or revision, modified or bad dump, or no `ff2.sfc` in `in/`) |
| 3 | built, but some files differ from the official build (they are listed) |
| any other | the build failed (the last lines of the failing step's log are printed) |

On Linux the exit code is in `$?` after the run; in PowerShell it is in `$LASTEXITCODE`.

## Checking the output

`expected_hashes.txt` in this repository holds the SHA-256 of every file of the official build. At the end of every run
the builder writes `out/SHA256SUMS.txt` and compares it with that list. It prints `RESULT: every file matches the
official build` (exit 0), or lists each file that differs (exit 3).

The line marked `#noplds` is the MAME set as written without the PLD files (no `megaman.zip` given); the builder uses it
when you build without PLDs.

To check the files yourself on Linux, with PLDs:

```
grep -v '^#' expected_hashes.txt | (cd out && sha256sum -c -)
```

On Windows, `Get-FileHash -Algorithm SHA256 <file>` in PowerShell prints one file's SHA-256, to compare with the list.

## Licence

SPDX-License-Identifier: GPL-2.0-or-later

The code in this repository (the game's source in `src/game`, the tools in `src/tools` and the builder's own scripts)
is by AMMO and is free software: you can redistribute it and/or modify it under the terms of the GNU General Public
License as published by the Free Software Foundation, either version 2 of the License, or (at your option) any later
version. It is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied
warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See `LICENSE` for the full text.

The licence covers AMMO's code only. Final Fight 2 and all of its graphics, music, sound and data belong to Capcom.
They are not part of this repository, they are not covered by this or any other licence here, and the ROM files you
build hold Capcom's data from your own copy of the game: they are for your own use. The Docker image's operating
system and tools come under their own licences: see `THIRD_PARTY_NOTICES.md`, which also says where to get their
source code.

## Credits

- Final Fight 2 Arcade Edition: AMMO.
- Final Fight 2: Capcom.
- [CCPS](https://github.com/fabiensanglard/ccps), Fabien Sanglard's CPS-1 development kit (MIT licence), and his
  writing on the CPS-1, from which this project started.
- MAME and HBMAME, the reference for how the CPS-1 works and the emulators the game was tested on; JTCPS1 by Jotego
  for MiSTer.
- The tools in the Docker image: Ubuntu 24.04, GCC and GNU binutils (the 68000 program and the host tools), SDCC
  (the Z80 sound program), Python with NumPy and Pillow (the conversion tools), and GNU awk.

## For maintainers

`src/` is a copy of the main FF2AE repository's `game/` and `tools/` folders at the commit named in
`src/SOURCE_COMMIT`, less the development-only scripts the build never runs. After `src/` is updated,
`expected_hashes.txt` is remade from a reference run of `build.sh` outside the image
(`FF2AE_SRC=src FF2AE_IN=<in> FF2AE_OUT=<out> ./build.sh`, with `megaman.zip`; then its `SHA256SUMS.txt`, plus the
`#noplds` line for the MAME set written without the PLD files), and `make_dist.sh` exports the built image as
`dist/ff2ae-builder.tar.gz`. `tools/scan_capcom_bytes.py --ref <ff2.sfc> --ref <megaman.zip> <paths>` is the check
that no Capcom data is in the repository or the image: it compares every file against your own ROMs, given on its
command line (`--image` for an image's root).
