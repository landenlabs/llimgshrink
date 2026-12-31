<table border="0">
  <tr>
    <td>
      <!-- VERSION -->v1.00.00<br>
      <!-- DATE -->31-Dec-2026<br>
      Windows<br>
      <a href="https://landenlabs.com">Home</a>
    </td>
    <td>
      <a href="https://landenlabs.com">
        <img src="screens/landenlabs.webp" width="300" alt="LanDen Labs">
      </a>
    </td>
  </tr>
</table>

# llimgshrink

[![Build status](https://github.com/landenlabs/llimgshrink/actions/workflows/build.yml/badge.svg)](https://github.com/landenlabs/llimgshrink/actions/workflows/build.yml)

Download: [latest release](https://github.com/landenlabs/llimgshrink/releases/latest)

Side by side image viewer for converting images and tuning their compression.
See the original next to the converted result, how much smaller the file gets, and exactly which
pixels changed. Both images zoom and pan together.

![Original and heatmap side by side, light theme](screens/lite-side-by-side.jpg)

A trail camera photo saved as JPG at quality 82: 91% smaller. The heatmap on the right shows where
the picture changed.

## Features

* Converts to **JPG**, **PNG** and **GIF**. Also opens WebP, TIFF, BMP, SVG, ICO and TGA.
* Bit depths: JPG 8 (grayscale) / 24, PNG 8 (palette) / 24 / 32, GIF 8 (palette).
* JPG quality, chroma subsampling, and baseline / progressive / MozJPEG compression.
* PNG level and filter; palette size and dithering for 8-bit PNG and GIF.
* **Auto quality** finds the lowest JPG quality that
  [smallfry](https://github.com/dwbuiten/smallfry) scores as having no obvious visible loss.
* Either side can show changed pixels, the amplified difference, a heatmap or an SSIM map.
* Light and dark theme: follows the system until you pick one with the toolbar button.
* Statistics: file size, changed pixels, largest change, MAE, RMSE, PSNR, SSIM, smallfry score.

## Screens

**Stacked layout** gives wide pictures more room. Switch with the *Stack* button or F6.

![Images stacked above each other, light theme](screens/lite-stack.jpg)

**Dark theme**. Switch with the *Dark* / *Light* button at the right end of the toolbar.

![Images stacked above each other, dark theme](screens/dark-stack.jpg)

## How to use

1. Pick a folder and an image on the left, or drop an image on the window.
2. Choose the format, bit depth and compression under *Convert*. The result updates as you go.
   For JPG, *Auto quality* picks the quality for you.
3. Use *Show* above either image to see what changed, and *Differences* for the numbers.
4. *Save as* writes the converted image.

## Keys

| Key | Action |
|---|---|
| Wheel / drag / double-click | Zoom / pan / switch between fit and 100% |
| PageUp, PageDown | Previous, next image |
| Ctrl+0, Ctrl+1 | Fit, 100% |
| Ctrl+O, Ctrl+S | Open, save as |
| F6 | Stack the images above each other (for wide pictures) or side by side |
| F1 | About |
| F7, F8, F9 | Show or hide Folders, Convert, Differences |

## Good to know

* What you save is exactly what is shown on the right, byte for byte.
* Metadata (EXIF, GPS, color profile) is not copied. Camera rotation is applied and colors are
  converted to sRGB first, so the picture still looks right.
* Transparency is compared as it looks on the chosen background color.
* Only the first frame of an animation is used. 16-bit images are reduced to 8 bits per channel.

## Build

**Windows**: needs Visual Studio with C++ and its vcpkg component, CMake and Python.

    build.bat test

The first run downloads Qt and builds the libraries into `deps\`. The program and everything it
needs ends up in `dist\llimgshrink\`.

    build.bat single test

Makes `dist\llimgshrink.exe`, a single file that can be copied anywhere. The first run compiles Qt.

**Mac** (not tested yet): needs Xcode, CMake, Qt 6.8 or newer, and vcpkg.

    cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH=<Qt>/macos \
        -DCMAKE_TOOLCHAIN_FILE=$VCPKG_ROOT/scripts/buildsystems/vcpkg.cmake
    cmake --build build --parallel

`vcpkg.json` lists the libraries. MozJPEG is no longer in the vcpkg catalog, so its last official
recipe is kept in `ports/mozjpeg`. Set `LLIMGSHRINK_BENCH=1` to include the timing test.

## Release

Commit and push everything first: `set-version` only commits the version files. Then

    ..\..\..\common\set-version.ps1 1.00.01 "What changed"

pushes a tag, and the [GitHub action](.github/workflows/build.yml) builds, tests and publishes it.
Compiling Qt takes an hour or more on GitHub unless it is cached. To fill the cache, run the *Build*
action on `main` before tagging; a change to the libraries does that by itself.

## Third-party code

Qt 6 (LGPL 3), MozJPEG (IJG / BSD), libpng, zlib, giflib (MIT), OpenCV (Apache 2.0) and smallfry
(ISC, `third_party/smallfry`; one fix for images whose error sum overflowed 32 bits).

The single-file program contains Qt, so if you distribute it, the LGPL requires that recipients can
relink it with their own Qt. Publishing this source and build script covers that.

smallfry's author notes that its method may be covered by patents; check before distributing.

## License

Copyright (c) 2026 Dennis Lang

[Apache License 2.0](LICENSE)
