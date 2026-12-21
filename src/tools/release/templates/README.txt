Final Fight 2 Arcade Edition: @LABEL@
Build id: @LABEL@, @DATE@, game commit @COMMIT@ (pack: @NAME@; pack tools commit @PACKCOMMIT@)
Author: AMMO

@ABOUT@: Capcom's 1993 Super NES Final Fight 2, rebuilt from the ground up to run on a real CPS-1 arcade board, the same hardware as Final Fight, Street Fighter II and Mega Man: The Power Battle.

As far as we know, this is the first time a home-console game has been brought to the CPS-1 as a complete arcade game: coin-op play from attract mode to ending, up to three players at once, and its own music and sound on the board's own sound chips.

The game shows this text at power-on:

    DISCLAIMER
    This work is neither official nor licensed by CAPCOM.
    This is a free fan game.
    AMMO does not hold any copyright over the assets and the Final Fight trademark, as these are all properties of CAPCOM.

WHAT'S NEW IN 1.1
-----------------

- Characters no longer slide 1 pixel against the floor while the screen scrolls. Sprite
  positions now round the same way as the background's scroll, so a standing character
  stays put on the ground.
- Characters no longer jump 1 pixel when they turn around. Left-facing sprites now line
  up with the stretched Super NES picture as closely as right-facing ones.
- Gameplay is unchanged. Only the three program ROM files differ from 1.0; the graphics
  and sound ROMs are the same.

ABOUT THIS PORT
---------------

Final Fight 2 Arcade Edition brings Capcom's 1993 Super NES game Final Fight 2 to the CPS-1
arcade board, the hardware the original Final Fight ran on.

It is a close port. It does not copy the SNES video frame for frame, and it does not copy the
music note for note. The aim is to keep what the Super NES version does well, carry over to the
CPS-1 what made it a great console game, and make it play strong as an arcade game. It runs as
a coin-op from attract mode to the ending, with up to three players at once.

Where the CPS-1 is more limited than the SNES:

Sound.
- The SNES sound system (Sony SPC700 with its S-DSP) plays 8 sampled voices at 32 kHz. Each
  voice has its own pitch, and the system has a hardware echo.
- The CPS-1 has a Z80 sound CPU driving two chips:
  - a Yamaha YM2151 FM synthesiser (8 channels);
  - an OKI MSM6295 sample player: 4 channels of 4-bit ADPCM at about 7.6 kHz, each sample at
    one fixed pitch, and no echo.
- On the SNES, Final Fight 2's music is made entirely of samples. So every song was re-arranged
  for FM synthesis plus ADPCM samples, and the sound effects were converted to the OKI's lower
  sample rate.
- The OKI can't change a sample's pitch, so a sound played at several pitches is stored once
  per pitch. The cymbal crash is an example.

Transparency.
- The SNES can blend layers for see-through effects.
- The CPS-1 has no blending: each pixel is either drawn or left clear.
- Where the SNES game shows something see-through, FF2AE uses dithering: a checkerboard of
  drawn and clear pixels.

Where the CPS-1 is stronger:

CPU. The CPS-1's main CPU is a Motorola 68000 with sixteen 32-bit registers. FF2AE uses the
board of Mega Man: The Power Battle, which runs it at 12 MHz (Final Fight's own board runs it
at 10 MHz). The SNES CPU, a 65C816-based chip, runs at up to 3.58 MHz. The 68000 has
considerably more processing power. That extra power, together with the CPS-1's room for more
sprites on screen, is a large part of what makes three players at once possible; the Super NES
version allows two.

Screen. The CPS-1 screen is 384 x 224 pixels, against the SNES's 256 x 224. The Super NES art
was adapted to fill the wider screen.

Open tool chains. Open-source compilers support both the 68000 and the Z80 well. FF2AE is built
with GCC (the 68000 game code) and SDCC (the Z80 sound driver). Both are included in the
builder's Docker image.

WHAT IS IN THE PACK
-------------------
The game runs on Capcom's CPS-1 board in Mega Man: The Power Battle's ROM layout (B-board
RCM63B, CPS-B-21, 68000 at 12 MHz).

  README.txt       this file
  LICENSE.txt      the licence of FF2AE's own code (GNU GPL, version 2 or later)
  THIRD_PARTY_NOTICES.txt  the licences of the emulators and libraries in the pack, and where
                   their source code is
  THIRD-PARTY.txt  where each emulator and library comes from, with checksums
  BUG_REPORT.txt   a bug report template
  CHECKSUMS.txt    MD5 of every file in the pack
  Windows/MAME     MAME 0.264, built with the CPS-1 driver only; the game as "megaman", the ff2ae plugin
  Windows/HBMAME   HBMAME with this game's own driver "ff2ae" (native player 3)
  Linux/MAME       MAME 0.264, built with the CPS-1 driver only, x86-64 Linux, its libraries in lib/
  Linux/HBMAME     HBMAME "ff2ae" for x86-64 Linux, its libraries in lib/
  macOS/MAME-arm64 SDLMAME 0.264 for Apple Silicon Macs, SDL2 in Frameworks/
  macOS/MAME-intel SDLMAME 0.264 for Intel Macs, SDL2 in Frameworks/
  Darksoft         the game folder for Darksoft's CPS-1 Multi
  MiSTer           MRA, ROM zip and the JTCPS1 core for MiSTer FPGA

MAME 0.264 is the version this game was tested on. The Windows and Linux MAME here are MAME
0.264 built from its official source with the CPS-1 driver only (so they list CPS-1 games only);
the emulation is the same as the full MAME 0.264. macOS uses SDLMAME 0.264, the full build.

Nothing is installed. Run everything from the pack's folders: the launchers keep the
emulators' settings, saves, screenshots, videos and recordings inside their own folder
(cfg/, nvram/, snap/, inp/ ...). To remove the pack, delete its folder.

2 OR 3 PLAYERS
--------------
The default is a 2-player cabinet. To play with 3 players: use a "3 players" launcher (MAME,
HBMAME), or set "Players: 3" in the DIP switch menu (HBMAME, MiSTer's OSD), or switch DIP C5
On (Darksoft or a real board).

HOW TO LAUNCH
-------------
Every MAME and HBMAME folder has these launchers:
  Play FF2AE (2 players)              the game, 2-player cabinet (the factory setting)
  Play FF2AE (3 players)              the game, 3-player cabinet (DIP C5 On)
  Play and record FF2AE (2 players)   the same, recording your inputs to inp/ (see BUG REPORTS)
  Play and record FF2AE (3 players)
Windows: .bat files. Linux: .sh files (and .desktop files for the file manager; GNOME may ask
you to "Allow Launching" once). macOS: .command files.

Windows (64-bit Windows 10 or 11):
  MAME:   double-click "Play FF2AE (2 players).bat" (or the others).
  HBMAME: the same .bat names in Windows/HBMAME. The 3-player launcher keeps its settings in
          cfg_3p/ (DIP C5 On there); the 2-player one in cfg/.

Linux (x86-64; uses the system's glibc, OpenGL, X11 or Wayland, and ALSA or PulseAudio):
  ./"Play FF2AE (2 players).sh" and the others in Linux/MAME and Linux/HBMAME. If the files
  lost their execute bit (some unzip tools): chmod +x *.sh launch.sh mame hbmameff2ae

macOS (not tested by us, and the binaries are not signed by us):
  Apple Silicon: macOS/MAME-arm64. Intel Macs: macOS/MAME-intel (needs macOS 14).
  Double-click "Play FF2AE (2 players).command" (or the others). SDL2 is in the pack
  (Frameworks/), nothing to install.
  Gatekeeper blocks unsigned files downloaded from the internet. This is a one-time permission
  step, not an install. Either right-click (Control-click) the .command file, choose Open and
  confirm (or allow it in System Settings -> Privacy & Security -> "Open Anyway"; you may need
  this again for mame and SDL2), or clear the quarantine flag of the whole folder once in
  Terminal:  xattr -dr com.apple.quarantine "<the folder you unzipped>"

Darksoft CPS-1 Multi: see Darksoft/README-Darksoft.txt.

MiSTer: copy the MiSTer folder's contents to the SD card's root (/media/fat):
  _Arcade/Final Fight 2 Arcade Edition (CPS-1).mra, games/mame/ff2ae.zip and
  _Arcade/cores/jtcps1.rbf (the JTCPS1 core build this release was tested on; it replaces a
  jtcps1.rbf already there, so keep a copy of yours if you want it back). Cold-boot the MiSTer
  after copying a new ROM zip, then load the game from the arcade list.
  If you played an earlier FF2AE build on the MiSTer and changed its DIP switches, reset them in
  the OSD: MiSTer keeps DIP settings per MRA, and the Players switch's meaning has flipped
  (Off is now 2 players).

MAME NEEDS MEGA MAN'S TEN PLD FILES
-----------------------------------
MAME's megaman set includes ten PLD files from Capcom's original board, and MAME will not start
the set without them ("Required files are missing, the machine cannot be run"). They are
Capcom's, so this pack does not include them. Before the first launch, copy the ten PLD files
from your own MAME megaman.zip (Mega Man: The Power Battle) into a folder named "megaman" inside
the roms folder of each MAME folder you use, beside this pack's megaman.zip:

  Windows/MAME/roms/megaman/       Linux/MAME/roms/megaman/
  macOS/MAME-arm64/roms/megaman/   macOS/MAME-intel/roms/megaman/

  The ten files: buf1  ioa1  prg1  rom1  sou1  rcm63b.1a  iob1.12d  bprg1.11d  ioc1.ic7  c632.ic1

MAME then reports "WRONG CHECKSUMS" for the game files (they are not Mega Man's) and runs.
HBMAME, MiSTer and Darksoft need no PLD files.

Do not copy this pack's megaman.zip into another MAME's roms folder: it would replace the real
Mega Man: The Power Battle set. It belongs in this pack's own roms folders only.

CONTROLS
--------
MAME and HBMAME default keys (change them in the emulator's menu, Tab -> Input Settings):

              Player 1               Player 2              Player 3
  Move        Arrow keys             R F D G               I K J L
                                     (up down left right)  (up down left right)
  Attack      Left Ctrl              A                     Right Ctrl
  Jump        Left Alt               S                     Right Shift
  Special     Attack + Jump together (every player); under MAME also button 3:
              Space (P1), Q (P2)
  Coin        5                      6                     7
  Start       1                      2                     3

  Service coin 9. Test switch F2 (MAME with the plugin: a toggle; HBMAME: a toggle).
  Reset F3. Pause P. Menu Tab. Screenshot F12. Video Shift+F12 (start / stop). Quit Esc.
  Game pads: the first three pads are players 1-3.

Player 3 under MAME (megaman): MAME's Mega Man driver has no third player, so the ff2ae plugin
(plugins/ff2ae, enabled by mame.ini and the launchers) answers the game's player 3 input. The
driver has no player 3 input fields to read, so the plugin reads MAME's general input
settings: Tab -> Input Settings -> Input Assignments (general) -> Player 3 Controls (P3 Up,
Down, Left, Right, P3 Button 1, P3 Button 2) and Other Controls (Coin 3, 3 Players Start), with
MAME's default keys and pads for them. Change player 3's keys there, not under "(this system)".
Player 3 under HBMAME (ff2ae) is native: listed under Input Assignments (this system) with
players 1 and 2. No plugin.

MiSTer: pads as mapped in MiSTer ("Define joystick buttons"): Attack, Jump, Start, Coin; player 3
is the third pad. The OSD (F12 or the pad's menu button) has the DIP switches. The core also
takes MAME-style keys on a keyboard (P1 arrows, Ctrl, Alt; 1 / 5 start / coin).

CONTINUES AND THE THREE ENDINGS
-------------------------------
Continuing: when the last player still in play loses their last life, to the enemies or to the
clock, the CONTINUE countdown starts at once (10 down to 0). Press Start, or button 1 or 2, with a
credit in the machine (or with free play on) to continue, then choose a fighter in the PLAYER
SELECT countdown. Every player who continues drops back in where the players fell, with the
enemies, the clock and the screen as they were (after a time-out the clock starts again at 99). A
player who runs out of lives while the others are still playing can continue from their own panel
and drop straight back in. DIP switch C7 turns continues off; with A7 On a start costs 2 credits
and a continue 1.

The endings: on the Super NES the ending depends on the difficulty mode. In this arcade edition it
depends on how many continues were used in the whole game, all players added together:

  none          the full ending: Maki's letter, Guy on the ship and THANK YOU FOR PLAYING
  one           the middle ending
  two or more   the short ending

With one or more continues, the last screen reads TRY WITH FEWER CONTINUES! in place of the
Super NES's CHALLENGE THE OTHER MODE!.

DIP SWITCHES
------------
Every switch Off is the factory setting. The game's own sheet (HBMAME and MiSTer show these
names; the test menu's "6 DIP SWITCH" screen shows them too):

  A1-3  Coin A (slots 1 and 3)     1 coin 1 credit*, as Final Fight's sheet
  A4-6  Coin B (slot 2)            1 coin 1 credit*
  A7    2 credits to start, 1 to continue   Off*, On
  A8    Infinite time              Off*, On
  B1-3  Difficulty                 Normal* (all Off) ... Medium (all On), 8 levels
  B4-5  Difficulty 2               Normal*, Easy, Hardest, Hard
  B6-7  Extra life                 100k*, 200k, 100k and every 200k, none
  B8    Players hit each other     Yes* (Off), No (On)
  C1-2  Lives                      2*, 3, 4, 1
  C3    Free play                  Off*, On
  C4    Freeze                     Off*, On
  C5    Players                    2* (Off), 3 (On)
  C6    Demo sounds                On* (Off), Off (On)
  C7    Allow continue             Yes* (Off), No (On)
  C8    Game mode                  Game* (Off), Test (On)

Under MAME (megaman), MAME's DIP menu shows Mega Man's names for the same switches. The ff2ae
plugin makes every switch read Off (the factory settings above; the 3-player launcher sets C5
On) unless a setting in MAME's DIP menu is changed from Mega Man's default: the switches of a
changed setting then reach the game as the menu sets them. The test menu's DIP SWITCH screen
shows what the game makes of them.
Mega Man's names in MAME's DIP menu, the switches they move, and this game's use of them:
  Coinage A1-5: Coin A, part of Coin B         Coin slots A6-7: part of Coin B, 2 credits to start
  Unknown A8: infinite time                    Difficulty B1-2: part of Difficulty
  Time B3-4: part of Difficulty, Difficulty 2  Voice B7: part of Extra life
  Unknown B8: players hit each other           Flip Screen C1, Demo Sounds C2: Lives
  Allow Continue C3: Free play                 Unknown C7: Allow continue
  Game Mode C8: Test mode
Switches B5, B6, C4, C5 and C6 have no setting in Mega Man's sheet: for 3 players use the
3-player launcher. HBMAME shows this game's own sheet and is easier for DIP changes.

Service / test menu (Mega Man's layout): press the test switch (F2) during the attract, or set
C8 On at power-on. The plugin (MAME) and HBMAME make F2 a toggle, as a cabinet's switch: press it
again to turn it off. 1P up/down chooses, 1P button 1 selects. Screens: 1 INPUT, 2 OUTPUT,
3 SOUND & VOICE, 4 COLOR BAR, 5 DOT CROSS HATCH, 6 DIP SWITCH, 7 MEMORY CHECK, 8 EXIT.

KNOWN ISSUES
------------
- MAME says the megaman set has wrong checksums (and lists the files): MAME expects Capcom's
  Mega Man ROMs; these are this game's. Expected; press a key or OK to go on.
- The HUD sometimes takes two frames to update (a split frame).
- A wall or object that breaks can show its broken tiles 1 to 3 frames late.
- The two G's in "HAGGAR" above the life bar do not match.
- HBMAME draws the darkest colour shade as black (HBMAME's own palette code for every CPS-1 game).
- macOS: not tested by us; the binaries are not signed (see "macOS" above). Intel Macs need
  macOS 14.

BUG REPORTS
-----------
Found something wrong? Fill in BUG_REPORT.txt, one report per bug, and send it through the
issue tracker at https://github.com/CodyTravers/FF2AE_CPS1_AMMO/issues. What helps most:
  - screenshots: F12 in MAME / HBMAME (saved in that folder's snap/);
  - videos: Shift+F12 starts and stops a recording (snap/);
  - input recordings: start with a "Play and record" launcher, play until the bug happens, quit
    with Esc. The recording is in that folder's inp/, named with the date and time; send it with
    the launcher's name. We play it back on the same build to see the bug ourselves.
    Under MAME the plugin's player 3 inputs are not in the recording; for a 3-player bug use
    HBMAME's recorder, or a video.
  - for a crash or freeze: the last screen, and what you pressed just before.

BUILD THE ROMS FROM YOUR OWN COPY OF THE GAME
---------------------------------------------
The ROM builder makes this game's ROM files for MAME, HBMAME, MiSTer and Darksoft from your own,
legally obtained Final Fight 2 (USA) Super NES ROM. It contains no Capcom data and can be freely
shared. It runs in Docker on Windows and Linux PCs (Intel or AMD). It holds the game's complete
source code too:

  https://github.com/CodyTravers/FF2AE_CPS1_AMMO

LICENCE
-------
FF2AE's own code (the game program, the conversion and build tools, the ff2ae MAME plugin, the
launchers and the MRA) is by AMMO, and is free software under the GNU General Public License,
version 2 or (at your option) any later version (SPDX: GPL-2.0-or-later). See LICENSE.txt. Its
source code is in the builder repository above.

The game's ROM files in this pack (MAME/roms/megaman.zip, HBMAME/roms/ff2ae.zip,
MiSTer/games/mame/ff2ae.zip and the Darksoft folder) hold Capcom's graphics, music, sound and
data from Final Fight 2. Those bytes are Capcom's. They are not AMMO's, AMMO does not license
them, and the licence above covers only AMMO's code. Final Fight 2 and the Final Fight trademark
are the property of Capcom. This work is neither official nor licensed by Capcom.

The emulators, the MiSTer core and the libraries in this pack are other people's work under
their own licences (GPL-2.0, GPL-3.0, zlib and others): see THIRD_PARTY_NOTICES.txt,
which also says where to get their source code.
