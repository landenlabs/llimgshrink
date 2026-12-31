// Copyright (c) 2026 Dennis Lang
// Reduces an image to a palette of at most 256 colors.
#pragma once
#include <QImage>
#include <QList>

enum class AlphaMode {
    Full,       // palette entries carry their own alpha (PNG)
    Binary      // pixels are opaque or use one fully transparent entry (GIF)
};

struct Quantized {
    int width = 0, height = 0;
    QList<QRgb> palette;
    QByteArray pixels;              // width * height palette indexes
    int transparentIndex = -1;      // Binary mode only
};

// Lossless when the image already has no more than maxColors colors.
Quantized quantize(const QImage& image, int maxColors, bool dither, AlphaMode alphaMode);
