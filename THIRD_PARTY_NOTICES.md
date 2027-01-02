# Dependencies and artwork

Glancelot is free software under the GNU General Public License, version 3 or later. The text is the file LICENSE. The source of each version is at https://github.com/dvortsis/glancelot, under the version's tag.

Each Windows and Linux package has a folder `licenses`. Its file `COMPONENTS.md` names every program file in the package, the software inside it, the copyright lines and the licence, and the licence texts are beside it. That list is made from the files in the package, and a package can't be made when one of them is unknown. The folder `qt-sbom` holds the same facts about Qt in a form that programs can read (SPDX).

## Qt

Glancelot uses Qt 6.8.3, Copyright (C) The Qt Company Ltd. and other contributors, under the GNU Lesser General Public License, version 3. Qt is in separate shared libraries, which you can replace with your own build of the same version. The exact sources are these archives in https://download.qt.io/archive/qt/6.8/6.8.3/submodules/ :

- `qtbase-everywhere-src-6.8.3.tar.xz`
- `qtdeclarative-everywhere-src-6.8.3.tar.xz`
- `qtimageformats-everywhere-src-6.8.3.tar.xz`

They hold the sources and licence texts of the libraries inside Qt too, such as FreeType, HarfBuzz, libjpeg-turbo, libpng, libwebp, PCRE2 and zlib.

## Image formats

Image decoding uses Qt's image handlers and the libraries bundled with them. The decoder reads JPEG, PNG, GIF, WebP, TIFF, BMP, TGA, WBMP and ICO files, and the JPEG preview embedded in camera RAW files (`docs/SUPPORTED-CAPABILITIES.md` in the source tree lists the limits of each). JPEG, PNG, GIF, BMP and ICO support comes from Qt Base, with libjpeg-turbo, libpng and zlib; WebP, TIFF, TGA and WBMP support comes from Qt Image Formats, with libwebp and libtiff. The TIFF plugin is not the file from Qt's binary release: Glancelot builds it from the source of Qt Image Formats 6.8.3 (LGPL-3.0/GPL, https://download.qt.io/archive/qt/6.8/6.8.3/submodules/qtimageformats-everywhere-src-6.8.3.tar.xz) and of libtiff 4.7.2 (libtiff license, https://download.osgeo.org/libtiff/tiff-4.7.2.tar.gz), with `cmake/TiffPlugin.cmake` in the source tree. That file also holds the one change to Qt's source, made by the Glancelot project on December 23, 2026: each tile starts empty. libtiff's source is unchanged. The plugin is a separate shared library (`qtiff.dll` or `libqtiff.so`) that can be rebuilt and replaced. On Windows it uses the zlib inside Qt; on Linux it uses the system's `libz.so.1`, which the Linux package does not contain. Packages hold only the image-format plugins listed in `cmake/ImagePlugins.cmake`. The `qt-sbom` document for Qt Image Formats is corrected for the rebuilt plugin and the plugin that is left out (`tools/platform/qt_sbom.py`); the others are as Qt published them. No codec patent clearance is claimed for unimplemented formats.

## Windows

The Windows packages hold Microsoft's Visual C++ runtime (`msvcp140*.dll`, `vcruntime140*.dll` and `concrt140.dll` in `bin`), unchanged, under Microsoft's terms for redistributable files. It isn't part of Glancelot's source. The installer and the uninstaller are made with Inno Setup, https://jrsoftware.org/isinfo.php. Its licence is copied to `licenses\Inno-Setup.txt`.

## Linux

The Linux package holds the ICU libraries that come with Qt's Linux build (`qt/lib/libicu*.so.*`), https://icu.unicode.org/. All other system libraries, such as the C library, OpenGL, X11 and zlib, come from your Linux distribution.

## Artwork and typefaces

Slate & Ice icons, palette and mascot artwork were provided by the project owner in glancelot-slate-ice-assets-v1.zip. Original package README, asset manifest and checksums are retained in assets/brand. No external artwork-generation script is executed. The name, the logo and the mascot artwork aren't under the GPL: all rights are reserved. You may pass them on unchanged, together with Glancelot. Other theme palettes are locally generated project data, not imports of third-party named themes.

Interface typefaces Geist and Geist Mono (Light, Regular, Medium and SemiBold weights; Mono Regular) are Copyright 2024 The Geist Project Authors (https://github.com/vercel/geist-font), as stated in the font files, and are licensed under the SIL Open Font License 1.1. The font files were taken unmodified from the `geist` npm package version 1.7.2 (`dist/fonts`); the license text is the upstream `OFL.txt` from github.com/vercel/geist-font, whose copyright line matches the files; the full license text is `assets/fonts/geist/OFL.txt` in the source tree and is copied into the portable package and the Docker image as `Geist-OFL.txt`. The font files are compiled into the application's Qt resources. The interface icons are original outline drawings in `ui/UiIcon.qml`, not an imported icon set.

## Docker image

The optional Docker browser image also contains Ubuntu-packaged TigerVNC, noVNC, websockify, Openbox, Mesa and tini. Distribution-provided package copyright/license notices remain under `/usr/share/doc` in that image; Qt manifests remain under `/opt/Qt/sbom`. These desktop-streaming components are not in the Windows and Linux packages.

## LibTIFF license

Copyright © 1988-1997 Sam Leffler
Copyright © 1991-1997 Silicon Graphics, Inc.

Permission to use, copy, modify, distribute, and sell this software and
its documentation for any purpose is hereby granted without fee, provided
that (i) the above copyright notices and this permission notice appear in
all copies of the software and related documentation, and (ii) the names of
Sam Leffler and Silicon Graphics may not be used in any advertising or
publicity relating to the software without the specific, prior written
permission of Sam Leffler and Silicon Graphics.

THE SOFTWARE IS PROVIDED "AS-IS" AND WITHOUT WARRANTY OF ANY KIND,
EXPRESS, IMPLIED OR OTHERWISE, INCLUDING WITHOUT LIMITATION, ANY
WARRANTY OF MERCHANTABILITY OR FITNESS FOR A PARTICULAR PURPOSE.

IN NO EVENT SHALL SAM LEFFLER OR SILICON GRAPHICS BE LIABLE FOR
ANY SPECIAL, INCIDENTAL, INDIRECT OR CONSEQUENTIAL DAMAGES OF ANY KIND,
OR ANY DAMAGES WHATSOEVER RESULTING FROM LOSS OF USE, DATA OR PROFITS,
WHETHER OR NOT ADVISED OF THE POSSIBILITY OF DAMAGE, AND ON ANY THEORY OF
LIABILITY, ARISING OUT OF OR IN CONNECTION WITH THE USE OR PERFORMANCE
OF THIS SOFTWARE.

## Lempel-Ziv & Welch Compression (tif_lzw.c) license
The code of tif_lzw.c is derived from the compress program whose code is
derived from software contributed to Berkeley by James A. Woods,
derived from original work by Spencer Thomas and Joseph Orost.

The original Berkeley copyright notice appears below in its entirety:

Copyright (c) 1985, 1986 The Regents of the University of California.
All rights reserved.

This code is derived from software contributed to Berkeley by
James A. Woods, derived from original work by Spencer Thomas
and Joseph Orost.

Redistribution and use in source and binary forms are permitted
provided that the above copyright notice and this paragraph are
duplicated in all such forms and that any documentation,
advertising materials, and other materials related to such
distribution and use acknowledge that the software was developed
by the University of California, Berkeley.  The name of the
University may not be used to endorse or promote products derived
from this software without specific prior written permission.
THIS SOFTWARE IS PROVIDED ``AS IS'' AND WITHOUT ANY EXPRESS OR
IMPLIED WARRANTIES, INCLUDING, WITHOUT LIMITATION, THE IMPLIED
WARRANTIES OF MERCHANTIBILITY AND FITNESS FOR A PARTICULAR PURPOSE.
