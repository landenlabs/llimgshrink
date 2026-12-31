// Copyright (c) 2026 Dennis Lang
// Image loading and PNG / JPG / GIF encoding.
#pragma once
#include <QByteArray>
#include <QColor>
#include <QImage>
#include <QString>

enum class Format { Jpg, Png, Gif };
enum class JpegType { Baseline, Progressive, MozJpeg };
enum class Subsampling { S444, S422, S420 };
enum class PngFilter { Auto, None, Sub, Up, Average, Paeth };

struct ConvertOptions {
    Format format = Format::Jpg;
    int depth = 24;                 // 8, 24 or 32; see depthAllowed()
    // JPG
    int quality = 80;               // 1..100
    JpegType jpegType = JpegType::MozJpeg;
    Subsampling subsampling = Subsampling::S420;
    // PNG
    int pngLevel = 6;               // 0..9
    PngFilter pngFilter = PngFilter::Auto;
    // 8-bit palette (PNG and GIF)
    int colors = 256;               // 2..256
    bool dither = true;
    // Replaces transparency when the output cannot store it
    QColor background = Qt::white;

    bool operator==(const ConvertOptions&) const = default;
};

struct LoadedImage {
    QImage image;                   // Format_RGB32 or Format_ARGB32, sRGB
    QString error;
    qint64 fileSize = 0;
    int sourceDepth = 0;            // bits per pixel in the file, as reported by Qt
    bool animated = false;          // only the first frame is loaded
};

struct Encoded {
    QByteArray data;                // complete file contents
    QString error;
    int paletteSize = 0;            // 0 when not a palette image
    bool ok() const { return error.isEmpty() && !data.isEmpty(); }
};

// JPG: 8 (grayscale), 24.  PNG: 8 (palette), 24, 32.  GIF: 8 (palette).
bool depthAllowed(Format format, int depth);
QString formatExtension(Format format);

LoadedImage loadImage(const QString& path);
Encoded encodeImage(const QImage& image, const ConvertOptions& options);
QImage decodeImage(const QByteArray& data);         // RGB32 or ARGB32
QImage flatten(const QImage& image, const QColor& background);   // RGB32
