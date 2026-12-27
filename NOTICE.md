# Notices

## Eggbert Editor

Copyright the Eggbert Editor contributors. Licensed under the GNU General Public License version 3 only (SPDX `GPL-3.0-only`); the full text is in `COPYING`. The corresponding source code and build instructions are in the project repository.

The editor executable contains no artwork, sound, world file, executable code or data table taken from Speedy Blupi, Speedy Eggbert, Speedy Blupi II or Speedy Eggbert 2. Its icon and its schematic drawing are original. The two documentation screenshots show new demonstration levels using graphics from the separately published GPLv3 Speedy Blupi art collection. The artwork visible there is copyright Daniel Roux and EPSITEC SA. [Original sources and license](https://github.com/blupi-games/speedyblupi-data/tree/7f5cbffb925e06951fff65a71b275e8be76ce12b) Knowledge of the world file format and of the games' level-editor behavior was obtained by reading the publicly available reconstruction listed in `docs/research/evidence.md`; the implementation and all test data were written independently.

"Speedy Blupi", "Speedy Eggbert" and related names belong to their respective owners. This project is not affiliated with or endorsed by them.

## Third-party software

| Component | Use | License |
| --- | --- | --- |
| Qt 6 (Core, Gui, Widgets) | application framework, dynamically linked | GNU LGPL version 3 (also available under GPL and commercial licenses), <https://www.qt.io/licensing> |
| Qt 6 Test | automated tests only, not part of the installed program | GNU LGPL version 3 / GPL |

Qt is used unmodified through shared libraries. The packages for Linux do not bundle Qt, its plugins or any fonts and depend on the distribution's Qt packages instead. The packages for Windows and macOS carry Qt's shared libraries and plugins, which can be replaced; they are passed on under GPL version 3, whose text is in `COPYING`. Their source is at <https://download.qt.io/official_releases/qt/>, and the third-party code inside Qt is listed at <https://doc.qt.io/qt-6/licenses-used-in-qt.html>. The package for Windows also carries the runtime libraries of Microsoft Visual C++ (`msvcp140*.dll`, `vcruntime140*.dll` and those beside them), unmodified, as Microsoft allows for programs built with it.

The example screenshots and their artwork credits are documented above.
