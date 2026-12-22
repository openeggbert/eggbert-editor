# Notices

## Eggbert Editor

Copyright the Eggbert Editor contributors. Licensed under the GNU General Public License version 3 only (SPDX `GPL-3.0-only`); the full text is in `COPYING`. An additional permission under its section 7, in `COPYING.EXCEPTION`, allows conveying the editor combined with CNA, which is under the Microsoft Public License. The corresponding source code and build instructions are in the project repository.

The editor executable contains no artwork, sound, world file, executable code or data table taken from Speedy Blupi, Speedy Eggbert, Speedy Blupi II or Speedy Eggbert 2. Its icon and its schematic drawing are original. The two documentation screenshots show new demonstration levels using graphics from the separately published GPLv3 Speedy Blupi art collection. The artwork visible there is copyright Daniel Roux and EPSITEC SA. [Original sources and license](https://github.com/blupi-games/speedyblupi-data/tree/7f5cbffb925e06951fff65a71b275e8be76ce12b) Knowledge of the world file format and of the games' level-editor behavior was obtained by reading the publicly available reconstruction listed in `docs/research/evidence.md`; the implementation and all test data were written independently.

"Speedy Blupi", "Speedy Eggbert" and related names belong to their respective owners. This project is not affiliated with or endorsed by them.

## Third-party software

| Component | Use | License |
| --- | --- | --- |
| cna-ui | windows and controls, linked into the program | MIT, copyright 2026 Robert Vokac, <https://github.com/libcna/cna-ui> |
| DejaVu Sans, DejaVu Sans Bold | the default font, inside cna-ui | Bitstream Vera and Arev licenses, <https://dejavu-fonts.github.io/License.html> |
| stb_image | reads pictures, inside cna-ui | MIT or public domain |
| HarfBuzz | arranges letters, linked into the program | Old MIT license, <https://github.com/harfbuzz/harfbuzz/blob/main/COPYING> |
| FreeType | draws letters; the system's shared library on Linux, linked into the program on Windows and macOS | FreeType License |
| zlib | compresses PNG files; the system's shared library, linked into the program on Windows | zlib license |
| CNA (`libcna`) with sharp-runtime | native window, input, sound and graphics; shared library inside the packages for Linux, linked into the program on Windows and macOS | Microsoft Public License; portions derived from FNA, copyright 2009-2021 Ethan Lee and the MonoGame Team; further notices in its `THIRD_PARTY_NOTICES.md`, <https://github.com/libcna/cna> |
| easy-gl, meta-gl | graphics, inside CNA on Linux | MIT, copyright 2026 Robert Vokac |
| Draco, cgltf, FAudio reverb | parts of CNA that the editor does not use | Apache License 2.0, MIT, zlib license |
| SDL 3, SDL_mixer 3 | access to the desktop, for CNA; shared libraries inside the packages | zlib license, <https://www.libsdl.org> |
| mingw-w64 runtime, winpthreads, GCC runtime libraries | what C and C++ programs need, linked into the program on Windows | mingw-w64 and winpthreads licenses; GPL-3.0 with the GCC Runtime Library Exception |

Portions of this software are copyright The FreeType Project (<https://www.freetype.org>). All rights reserved.

The packages for Linux contain the shared libraries of CNA and SDL in `lib/eggbert-editor`, unmodified except that the debugging names are removed and CNA finds SDL beside itself. Those for Windows and macOS contain the shared libraries of SDL beside the program or in its bundle; CNA is linked into the program. The license texts of these and of the libraries linked into the program are in `share/doc/eggbert-editor/licenses`. Everything else comes from the distribution or the operating system.

The example screenshots and their artwork credits are documented above.
