# llimgshrink

Side by side image viewer for converting images and tuning their compression.
The original is on the left, the converted result on the right, and both zoom and pan together.

[https://landenlabs.com](https://landenlabs.com)

## Features

* Converts to **JPG**, **PNG** and **GIF**. Also opens WebP, TIFF, BMP, SVG, ICO and TGA.
* Bit depths: JPG 8 (grayscale) / 24, PNG 8 (palette) / 24 / 32, GIF 8 (palette).
* JPG quality, chroma subsampling, and baseline / progressive / MozJPEG compression.
* PNG level and filter; palette size and dithering for 8-bit PNG and GIF.
* **Auto quality** finds the lowest JPG quality that
  [smallfry](https://github.com/dwbuiten/smallfry) scores as having no obvious visible loss.
* Either side can show changed pixels, the amplified difference, a heatmap or an SSIM map.
* Statistics: file size, changed pixels, largest change, MAE, RMSE, PSNR, SSIM, smallfry score.

## Keys

| Key | Action |
|---|---|
| Wheel / drag / double-click | Zoom / pan / switch between fit and 100% |
| PageUp, PageDown | Previous, next image |
| Ctrl+0, Ctrl+1 | Fit, 100% |
| Ctrl+O, Ctrl+S | Open, save as |
| F6 | Stack the images above each other (for wide pictures) or side by side |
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

**Mac** (not tested yet): needs Xcode, CMake, Qt 6.5 or newer, and vcpkg.

    cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH=<Qt>/macos \
        -DCMAKE_TOOLCHAIN_FILE=$VCPKG_ROOT/scripts/buildsystems/vcpkg.cmake
    cmake --build build --parallel

`vcpkg.json` lists the libraries. MozJPEG is no longer in the vcpkg catalog, so its last official
recipe is kept in `ports/mozjpeg`. Set `LLIMGSHRINK_BENCH=1` to include the timing test.

## Third-party code

Qt 6 (LGPL 3), MozJPEG (IJG / BSD), libpng, zlib, giflib (MIT), OpenCV (Apache 2.0) and smallfry
(ISC, `third_party/smallfry`; one fix for images whose error sum overflowed 32 bits).

The single-file program contains Qt, so if you distribute it, the LGPL requires that recipients can
relink it with their own Qt. Publishing this source and build script covers that.

smallfry's author notes that its method may be covered by patents; check before distributing.
