# Third-party notices

This file lists everything in this repository and in its Docker image (`ff2ae-builder.tar.gz`) that is not AMMO's own
work, with its licence and where its source code is.

AMMO's own code (everything in this repository not named below) is under the GNU General Public License, version 2 or
(at your option) any later version: see `LICENSE`.

SPDX-License-Identifier: GPL-2.0-or-later

## Capcom's material

Final Fight 2, the Final Fight trademark, and all of the game's graphics, music, sound and data are the property of
Capcom. None of it is in this repository or in the Docker image, none of it is distributed here, and none of it is
covered by any licence in this repository. The builder reads it from the Super NES ROM you supply (and, for MAME, the
PLD files from your own `megaman.zip`) on your own computer, at build time. The ROM files it writes hold Capcom's data
and are for your own use.

Mega Man: The Power Battle and the CPS-1 hardware are also Capcom's. The game uses that board's ROM layout; it holds
none of that game's data.

## In this repository

| Item | Where | Licence | Notes |
| --- | --- | --- | --- |
| HBMAME patches | `src/tools/hbmame/ff2ae_entry.patch`, `src/tools/hbmame/ff2ae_small_build.patch` | GPL-2.0 (HBMAME's licence, as the files they change; the new build-target file says `license:GPL_2.0`) | Changes to HBMAME's source: the `ff2ae` driver entry and a build target with only the CPS-1 drivers. HBMAME: <https://github.com/Robbbert/hbmame> |
| SDL2_ttf declarations | inside `ff2ae_small_build.patch` (`build-local/include/SDL2/SDL_ttf.h`) | zlib (SDL2_ttf's licence) | A short header that declares the part of the SDL2_ttf 2.22 interface MAME's font code calls, as a local build aid. SDL2_ttf: <https://github.com/libsdl-org/SDL_ttf> |
| MAME plugins | `src/tools/mame/plugins/ff2ae`, `src/tools/mame/plugins/ff2ae_p3` | GPL-2.0-or-later (AMMO's) | Written for MAME's Lua plugin interface; they contain no MAME code. MAME: <https://github.com/mamedev/mame> |

Used as documentation only (read for facts about the hardware and file formats; no code copied):

- MAME's CPS-1 driver (`src/mame/capcom/cps1.cpp` and related files): the memory map, the CPS-B registers, the
  `megaman` ROM set and its PLD files' CRCs.
- HBMAME's CPS-1 driver: the format of its CPS-B configuration file.
- VGMTrans's reader for Capcom's Super NES sound driver (zlib licence): the sequence format.

### CCPS

The project started from [CCPS](https://github.com/fabiensanglard/ccps), Fabien Sanglard's CPS-1 development kit.
No CCPS file is in this repository or in the image, and the builder does not run it. The game's start-up code
(`src/game/m0/crt0.s`) is AMMO's own, but it follows the same conventions as CCPS's start-up code (the vector table
layout, the initial stack and the coin-control reset at `$800030`), so CCPS's notice is reproduced here:

```
MIT License

Copyright (c) 2021 Fabien

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
```

## In the Docker image

The image is Ubuntu 24.04 (x86-64) with a fixed set of Ubuntu packages, plus this repository's `src/` (at
`/opt/ff2ae`) and the builder's scripts (at `/opt/builder`). Every Ubuntu package comes with its own licence. Each
package's copyright and licence file is in the image at `/usr/share/doc/<package>/copyright`, and
`/opt/PACKAGES.txt` lists every installed package and its exact version.

- **Base image:** `docker.io/library/ubuntu:24.04`, pinned by digest
  `sha256:77eb101c607d6e3d4f5ad0c8a02c2136c689b98aba1f359e6502ba517e5c57ec` (amd64). Canonical's Ubuntu image; its
  packages are listed in the full table below.
- **Package source:** every package is installed from the Ubuntu snapshot archive at the time stamp in the
  Dockerfile (`ARG SNAPSHOT=20261219T000000Z`), <https://snapshot.ubuntu.com/ubuntu/20261219T000000Z/>, after a
  `dist-upgrade` to that snapshot. `ca-certificates` is installed first, from the base image's own sources,
  because the snapshot service is HTTPS only.

### The tools the Dockerfile installs

These are the packages the Dockerfile names, at the exact versions it pins. Their dependencies are in the full table
below.

| Binary package | Version | Source package | Source version | Licence (main) | Used for |
| --- | --- | --- | --- | --- | --- |
| gcc-13-m68k-linux-gnu, cpp-13-m68k-linux-gnu, libgcc-13-dev-m68k-cross | 13.3.0-6ubuntu2~24.04cross1 | gcc-13-cross-ports | 16ubuntu3.3 | GPL-3.0-or-later; libgcc: GPL-3.0-or-later with the GCC Runtime Library Exception | the 68000 compiler |
| gcc-m68k-linux-gnu | 4:13.2.1-2ubuntu1 | gcc-defaults-ports | 1.209ubuntu1 | GPL-2.0-or-later | the `m68k-linux-gnu-gcc` command name |
| libc6-dev-m68k-cross, libc6-m68k-cross | 2.39-0ubuntu8.2cross1 | cross-toolchain-base-ports | 64ubuntu4.3 | LGPL-2.1-or-later (glibc) | the C headers the 68000 build includes |
| linux-libc-dev-m68k-cross | 6.8.0-39.39cross1 | cross-toolchain-base-ports | 64ubuntu4.3 | GPL-2.0 with the Linux syscall note | kernel headers (pulled in by the C headers) |
| binutils-m68k-linux-gnu | 2.42-4ubuntu2.12 | binutils | 2.42-4ubuntu2.12 | GPL-3.0-or-later | the 68000 assembler, linker, objcopy, objdump |
| gcc-13, cpp-13, libgcc-13-dev | 13.3.0-6ubuntu2~24.04.2 | gcc-13 | 13.3.0-6ubuntu2~24.04.2 | GPL-3.0-or-later with the GCC Runtime Library Exception | host compiler for the tools the build compiles and runs |
| gcc | 4:13.2.0-7ubuntu1 | gcc-defaults | 1.214ubuntu1 | GPL-2.0-or-later | the `gcc` command name |
| binutils | 2.42-4ubuntu2.12 | binutils | 2.42-4ubuntu2.12 | GPL-3.0-or-later | host linker |
| libc6-dev | 2.39-0ubuntu8.13 | glibc | 2.39-0ubuntu8.13 | LGPL-2.1-or-later | host C library headers |
| sdcc, sdcc-libraries | 4.2.0+dfsg-1 | sdcc | 4.2.0+dfsg-1 | GPL-2.0-or-later (compiler); its libraries mostly GPL-2.0-or-later with a linking exception (see the package's copyright file) | the Z80 sound program |
| python3 | 3.12.3-0ubuntu2.1 | python3-defaults | 3.12.3-0ubuntu2.1 | PSF-2.0 | the conversion and packing tools |
| python3.12 | 3.12.3-1ubuntu0.19 | python3.12 | 3.12.3-1ubuntu0.19 | PSF-2.0 | the conversion and packing tools |
| python3-numpy | 1:1.26.4+ds-6ubuntu1 | numpy | 1:1.26.4+ds-6ubuntu1 | BSD-3-Clause | the conversion tools, the sound kit |
| python3-pil | 10.2.0-1ubuntu1.5 | pillow | 10.2.0-1ubuntu1.5 | MIT-CMU (the PIL licence) | the conversion tools |
| gawk | 1:5.2.1-2ubuntu0.1 | gawk | 1:5.2.1-2ubuntu0.1 | GPL-3.0-or-later | the game build script |
| ca-certificates | 20261130ubuntu0.24.04.1 | ca-certificates | 20261130ubuntu0.24.04.1 | MPL-2.0 (the certificate data), GPL-2.0-or-later (scripts) | HTTPS to the snapshot archive while the image is built |

The m68k cross compiler packages are built by Ubuntu from its `gcc-13-cross-ports` source package, which in turn uses
the `gcc-13` source (GCC 13.3.0); `cross-toolchain-base-ports` builds the cross C library and kernel headers from the
`glibc` and `linux` sources. All of these sources are in the snapshot archive. The "Licence (main)" column is a
summary; the copyright file of each package is the authority.

## Source code for the image's software

Many of the programs in the image are under the GNU GPL (among them GCC, binutils, SDCC, gawk, bash, coreutils, sed,
grep, tar, dpkg and the other base system tools), or the GNU LGPL. Their complete corresponding source code is
available in two ways:

1. **From the Ubuntu snapshot archive**, at the same time stamp the image was built from. For each source package in
   the table below, the source files (`.dsc`, `.orig.tar.*`, `.debian.tar.*`) are under

   ```
   https://snapshot.ubuntu.com/ubuntu/20261219T000000Z/pool/<component>/<prefix>/<source>/
   ```

   where `<component>` is `main` or `universe`, and `<prefix>` is the source name's first letter (or its first four
   letters for names starting with `lib`). Examples:
   `https://snapshot.ubuntu.com/ubuntu/20261219T000000Z/pool/main/g/gcc-13/` and
   `https://snapshot.ubuntu.com/ubuntu/20261219T000000Z/pool/universe/s/sdcc/`.

   Or with apt on an Ubuntu 24.04 system: add source lines for the snapshot,

   ```
   deb-src https://snapshot.ubuntu.com/ubuntu/20261219T000000Z noble main universe
   deb-src https://snapshot.ubuntu.com/ubuntu/20261219T000000Z noble-updates main universe
   deb-src https://snapshot.ubuntu.com/ubuntu/20261219T000000Z noble-security main universe
   ```

   (as lines in a `.list` file under `/etc/apt/sources.list.d/`), run `apt-get update`, then fetch each source
   package at its version, for example:

   ```
   apt-get source gcc-13=13.3.0-6ubuntu2~24.04.2
   apt-get source gcc-13-cross-ports=16ubuntu3.3
   apt-get source binutils=2.42-4ubuntu2.12
   apt-get source sdcc=4.2.0+dfsg-1
   ```

2. **On request.** For at least three years after AMMO last distributes the image file, AMMO will provide the
   complete corresponding source code of every GPL or LGPL program in it, at no charge beyond the cost of providing
   it. Ask through the issue tracker at <https://github.com/CodyTravers/FF2AE_CPS1_AMMO/issues>.

### Every source package in the image

The source packages of every package installed in the image, at the versions installed (binary package versions are in
`/opt/PACKAGES.txt`; where a binary's version differs from its source's, the table gives the source's).

| Source package | Version | Binary packages in the image |
| --- | --- | --- |
| acl | 2.3.2-1build1.1 | libacl1 |
| apt | 2.8.4ubuntu0.1 | apt, libapt-pkg6.0t64 |
| attr | 1:2.5.2-1ubuntu0.1 | libattr1 |
| audit | 1:3.1.2-2.1ubuntu0.1 | libaudit-common, libaudit1 |
| base-files | 13ubuntu10.5 | base-files |
| base-passwd | 3.6.3build1 | base-passwd |
| bash | 5.2.21-2ubuntu4 | bash |
| binutils | 2.42-4ubuntu2.12 | binutils, binutils-common, binutils-m68k-linux-gnu, binutils-x86-64-linux-gnu, libbinutils, libctf-nobfd0, libctf0, libgprofng0, libsframe1 |
| brotli | 1.1.0-2ubuntu0.1 | libbrotli1 |
| bzip2 | 1.0.8-5.1ubuntu0.1 | libbz2-1.0 |
| ca-certificates | 20261130ubuntu0.24.04.1 | ca-certificates |
| cdebconf | 0.271ubuntu3 | libdebconfclient0 |
| coreutils | 9.4-3ubuntu6.3 | coreutils |
| cross-toolchain-base-ports | 64ubuntu4.3 | libc6-dev-m68k-cross, libc6-m68k-cross, linux-libc-dev-m68k-cross |
| dash | 0.5.12-6ubuntu5 | dash |
| db5.3 | 5.3.28+dfsg2-7 | libdb5.3t64 |
| debconf | 1.5.86ubuntu1 | debconf |
| debianutils | 5.17build1 | debianutils |
| diffutils | 1:3.10-1ubuntu0.1 | diffutils |
| dpkg | 1.22.6ubuntu6.7 | dpkg |
| e2fsprogs | 1.47.0-2.4~exp1ubuntu4.1 | e2fsprogs, libcom-err2, libext2fs2t64, libss2, logsave |
| expat | 2.6.1-2ubuntu0.9 | libexpat1 |
| findutils | 4.9.0-5build1 | findutils |
| freetype | 2.13.2+dfsg-1ubuntu0.2 | libfreetype6 |
| fribidi | 1.0.13-3build1 | libfribidi0 |
| gawk | 1:5.2.1-2ubuntu0.1 | gawk |
| gcc-13 | 13.3.0-6ubuntu2~24.04.2 | cpp-13, cpp-13-x86-64-linux-gnu, gcc-13, gcc-13-base, gcc-13-x86-64-linux-gnu, libgcc-13-dev |
| gcc-13-cross-ports | 16ubuntu3.3 | cpp-13-m68k-linux-gnu, gcc-13-cross-base-ports, gcc-13-m68k-linux-gnu, gcc-13-m68k-linux-gnu-base, libgcc-13-dev-m68k-cross |
| gcc-14 | 14.2.0-4ubuntu2~24.04.2 | gcc-14-base, libasan8, libatomic1, libcc1-0, libgcc-s1, libgfortran5, libgomp1, libhwasan0, libitm1, liblsan0, libquadmath0, libstdc++6, libtsan2, libubsan1 |
| gcc-14-cross-ports | 5ubuntu4.2 | gcc-14-cross-base-ports, libatomic1-m68k-cross, libgcc-s2-m68k-cross, libgomp1-m68k-cross |
| gcc-defaults | 1.214ubuntu1 | cpp, cpp-x86-64-linux-gnu, gcc, gcc-x86-64-linux-gnu |
| gcc-defaults-ports | 1.209ubuntu1 | cpp-m68k-linux-gnu, gcc-m68k-linux-gnu |
| glib2.0 | 2.80.0-6ubuntu3.10 | libglib2.0-0t64 |
| glibc | 2.39-0ubuntu8.13 | libc-bin, libc-dev-bin, libc6, libc6-dev |
| gmp | 2:6.3.0+dfsg-2ubuntu6.1 | libgmp10 |
| gnupg2 | 2.4.4-2ubuntu17.7 | gpgv |
| gnutls28 | 3.8.3-1.1ubuntu3.6 | libgnutls30t64 |
| graphite2 | 1.3.14-2ubuntu0.24.04.1 | libgraphite2-3 |
| grep | 3.11-4build1 | grep |
| gzip | 1.12-1ubuntu3.2 | gzip |
| harfbuzz | 8.3.0-2ubuntu0.1 | libharfbuzz0b |
| hostname | 3.23+nmu2ubuntu2 | hostname |
| init-system-helpers | 1.66ubuntu1 | init-system-helpers |
| isl | 0.26-3build1.1 | libisl23 |
| jansson | 2.14-2build2 | libjansson4 |
| jbigkit | 2.1-6.1ubuntu2 | libjbig0 |
| lapack | 3.12.0-3build1.1 | libblas3, liblapack3 |
| lcms2 | 2.14-2ubuntu0.1 | liblcms2-2 |
| lerc | 4.0.0+ds-4ubuntu2 | liblerc4 |
| libassuan | 2.5.6-1build1 | libassuan0 |
| libbsd | 0.12.1-1build1.1 | libbsd0 |
| libcap-ng | 0.8.4-2build2 | libcap-ng0 |
| libcap2 | 1:2.66-5ubuntu2.4 | libcap2 |
| libdeflate | 1.19-1build1.1 | libdeflate0 |
| libffi | 3.4.6-1build1 | libffi8 |
| libgcrypt20 | 1.10.3-2ubuntu0.2 | libgcrypt20 |
| libgpg-error | 1.47-3build2.1 | libgpg-error0 |
| libidn2 | 2.3.7-2build1.1 | libidn2-0 |
| libimagequant | 2.18.0-1build1 | libimagequant0 |
| libjpeg-turbo | 2.1.5-2ubuntu2 | libjpeg-turbo8 |
| libjpeg8-empty | 8c-2ubuntu11 | libjpeg8 |
| libmd | 1.1.0-2build1.1 | libmd0 |
| libpng1.6 | 1.6.43-5ubuntu0.7 | libpng16-16t64 |
| libseccomp | 2.5.5-1ubuntu3.1 | libseccomp2 |
| libselinux | 3.5-2ubuntu2.1 | libselinux1 |
| libsemanage | 3.5-1build5 | libsemanage-common, libsemanage2 |
| libsepol | 3.5-2build1 | libsepol2 |
| libsigsegv | 2.14-1ubuntu2 | libsigsegv2 |
| libtasn1-6 | 4.19.0-3ubuntu0.24.04.2 | libtasn1-6 |
| libunistring | 1.1-2build1.1 | libunistring5 |
| libwebp | 1.3.2-0.4build3 | libsharpyuv0, libwebp7, libwebpdemux2, libwebpmux3 |
| libxau | 1:1.0.9-1build6 | libxau6 |
| libxcb | 1.15-1ubuntu2 | libxcb1 |
| libxcrypt | 1:4.4.36-4build1 | libcrypt-dev, libcrypt1 |
| libxdmcp | 1:1.1.3-0ubuntu6 | libxdmcp6 |
| libzstd | 1.5.5+dfsg2-2ubuntu0.1 | libzstd1 |
| linux | 6.8.0-155.155 | linux-libc-dev |
| lz4 | 1.9.4-1build1.1 | liblz4-1 |
| mawk | 1.3.4.20240123-1build1 | mawk |
| media-types | 10.1.0 | media-types |
| mpclib3 | 1.3.1-1build1.1 | libmpc3 |
| mpfr4 | 4.2.1-1build1.1 | libmpfr6 |
| ncurses | 6.4+20240113-1ubuntu2.2 | libncursesw6, libtinfo6, ncurses-base, ncurses-bin |
| netbase | 6.4 | netbase |
| nettle | 3.9.1-2.2build1.1 | libhogweed6t64, libnettle8t64 |
| npth | 1.6-3.1build1 | libnpth0t64 |
| numpy | 1:1.26.4+ds-6ubuntu1 | python3-numpy |
| openjpeg2 | 2.5.0-2ubuntu0.6 | libopenjp2-7 |
| openssl | 3.0.13-0ubuntu3.18 | libssl3t64, openssl |
| p11-kit | 0.25.3-4ubuntu2.2 | libp11-kit0 |
| pam | 1.5.3-5ubuntu5.7 | libpam-modules, libpam-modules-bin, libpam-runtime, libpam0g |
| pcre2 | 10.42-4ubuntu2.2 | libpcre2-8-0 |
| perl | 5.38.2-3.2ubuntu0.9 | perl-base |
| pillow | 10.2.0-1ubuntu1.5 | python3-pil |
| procps | 2:4.0.4-4ubuntu3.3 | libproc2-0, procps |
| python3-defaults | 3.12.3-0ubuntu2.1 | libpython3-stdlib, python3, python3-minimal |
| python3.12 | 3.12.3-1ubuntu0.19 | libpython3.12-minimal, libpython3.12-stdlib, python3.12, python3.12-minimal |
| raqm | 0.10.1-1build1 | libraqm0 |
| readline | 8.2-4build1 | libreadline8t64, readline-common |
| rpcsvc-proto | 1.4.2-0ubuntu7 | rpcsvc-proto |
| sdcc | 4.2.0+dfsg-1 | sdcc, sdcc-libraries |
| sed | 4.9-2ubuntu0.24.04.1 | sed |
| sensible-utils | 0.0.22 | sensible-utils |
| setuptools | 68.1.2-2ubuntu1.3 | python3-pkg-resources |
| shadow | 1:4.13+dfsg1-4ubuntu3.4 | login, passwd |
| sqlite3 | 3.45.1-1ubuntu2.12 | libsqlite3-0 |
| systemd | 255.4-1ubuntu8.19 | libsystemd0, libudev1 |
| sysvinit | 3.08-6ubuntu3 | sysvinit-utils |
| tar | 1.35+dfsg-3ubuntu0.5 | tar |
| tiff | 4.5.1+git230720-4ubuntu2.7 | libtiff6 |
| tzdata | 2026f-0ubuntu0.24.04.1 | tzdata |
| ubuntu-keyring | 2023.11.28.1 | ubuntu-keyring |
| unminimize | 0.2.1 | unminimize |
| util-linux | 2.39.3-9ubuntu6.7 | bsdutils, libblkid1, libmount1, libsmartcols1, libuuid1, mount, util-linux |
| xxhash | 0.8.2-2build1 | libxxhash0 |
| xz-utils | 5.6.1+really5.4.5-1ubuntu0.4 | liblzma5 |
| zlib | 1:1.3.dfsg-3.1ubuntu2.3 | zlib1g |
