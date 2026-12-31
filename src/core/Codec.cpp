// Copyright (c) 2026 Dennis Lang

#include "Codec.h"
#include "Quantizer.h"

#include <QBuffer>
#include <QColorSpace>
#include <QCoreApplication>
#include <QFile>
#include <QImageReader>

#include <csetjmp>
#include <cstdio>
#include <cstdlib>
#include <vector>

#include <gif_lib.h>
#include <jpeglib.h>
#include <png.h>

#ifdef _MSC_VER
#pragma warning(disable : 4324)     // jmp_buf alignment padding
#pragma warning(disable : 4611)     // setjmp: no C++ objects are created between setjmp and longjmp
#endif

namespace {

QString tr(const char* text) { return QCoreApplication::translate("Codec", text); }

QImage normalizeFormat(QImage image)
{
    if (image.isNull())
        return image;
    // The encoders write no color profile, so pixels must be sRGB to look right.
    const QColorSpace srgb(QColorSpace::SRgb);
    if (image.colorSpace().isValid() && image.colorSpace() != srgb) {
        // Grayscale and indexed images can only be converted once they are RGB.
        if (image.pixelFormat().colorModel() != QPixelFormat::RGB) {
            const QColorSpace space = image.colorSpace();
            image = image.convertToFormat(image.hasAlphaChannel() ? QImage::Format_ARGB32 : QImage::Format_RGB32);
            image.setColorSpace(space);
        }
        image.convertToColorSpace(srgb);
    }
    image.setColorSpace(QColorSpace());
    return image.convertToFormat(image.hasAlphaChannel() ? QImage::Format_ARGB32 : QImage::Format_RGB32);
}

// ---- JPG ---------------------------------------------------------------------------------------

struct JpegError {
    jpeg_error_mgr base;
    jmp_buf jump;
    char message[JMSG_LENGTH_MAX];
};

void jpegFail(j_common_ptr info)
{
    auto* error = reinterpret_cast<JpegError*>(info->err);
    info->err->format_message(info, error->message);
    longjmp(error->jump, 1);
}

void jpegSilent(j_common_ptr) {}

// Kept free of C++ objects because libjpeg reports errors with longjmp.
bool writeJpeg(const uchar* pixels, qsizetype stride, int width, int height, bool gray,
               const ConvertOptions& o, unsigned char** out, unsigned long* outSize, JpegError* error)
{
    jpeg_compress_struct c;
    c.err = jpeg_std_error(&error->base);
    error->base.error_exit = jpegFail;
    error->base.output_message = jpegSilent;
    if (setjmp(error->jump)) {
        jpeg_destroy_compress(&c);
        return false;
    }
    jpeg_create_compress(&c);
    jpeg_mem_dest(&c, out, outSize);
    c.image_width = JDIMENSION(width);
    c.image_height = JDIMENSION(height);
    c.input_components = gray ? 1 : 4;
    c.in_color_space = gray ? JCS_GRAYSCALE : JCS_EXT_BGRX;     // QImage RGB32 on little-endian

    const bool moz = o.jpegType == JpegType::MozJpeg;
    jpeg_c_set_int_param(&c, JINT_COMPRESS_PROFILE, moz ? JCP_MAX_COMPRESSION : JCP_FASTEST);
    jpeg_set_defaults(&c);
    jpeg_set_quality(&c, o.quality, TRUE);
    c.optimize_coding = TRUE;
    if (!moz) {
        c.scan_info = nullptr;
        c.num_scans = 0;
        if (o.jpegType == JpegType::Progressive)
            jpeg_simple_progression(&c);
    }
    if (!gray) {
        c.comp_info[0].h_samp_factor = o.subsampling == Subsampling::S444 ? 1 : 2;
        c.comp_info[0].v_samp_factor = o.subsampling == Subsampling::S420 ? 2 : 1;
        for (int i = 1; i < 3; i++)
            c.comp_info[i].h_samp_factor = c.comp_info[i].v_samp_factor = 1;
    }
    jpeg_start_compress(&c, TRUE);
    while (c.next_scanline < c.image_height) {
        JSAMPROW row = const_cast<JSAMPROW>(pixels + qsizetype(c.next_scanline) * stride);
        jpeg_write_scanlines(&c, &row, 1);
    }
    jpeg_finish_compress(&c);
    jpeg_destroy_compress(&c);
    return true;
}

Encoded encodeJpeg(const QImage& image, const ConvertOptions& o)
{
    Encoded result;
    QImage source = flatten(image, o.background);
    const bool gray = o.depth == 8;
    if (gray)
        source = source.convertToFormat(QImage::Format_Grayscale8);

    unsigned char* buffer = nullptr;
    unsigned long size = 0;
    JpegError error{};
    if (writeJpeg(source.constBits(), source.bytesPerLine(), source.width(), source.height(), gray, o,
                  &buffer, &size, &error))
        result.data = QByteArray(reinterpret_cast<const char*>(buffer), qsizetype(size));
    else
        result.error = tr("JPG encoder: %1").arg(QString::fromLatin1(error.message));
    std::free(buffer);
    return result;
}

// ---- PNG ---------------------------------------------------------------------------------------

void pngFail(png_structp png, png_const_charp message)
{
    std::snprintf(static_cast<char*>(png_get_error_ptr(png)), 200, "%s", message);
    longjmp(png_jmpbuf(png), 1);
}

void pngWarn(png_structp, png_const_charp) {}

void pngWrite(png_structp png, png_bytep data, png_size_t size)
{
    static_cast<QByteArray*>(png_get_io_ptr(png))->append(reinterpret_cast<const char*>(data), qsizetype(size));
}

void pngFlush(png_structp) {}

struct PngImage {
    int width, height;
    int colorType, bitDepth;
    png_bytepp rows;
    const png_color* palette;
    int paletteSize;
    const png_byte* alpha;
    int alphaSize;
};

bool writePng(const PngImage& in, const ConvertOptions& o, QByteArray* out, char* message)
{
    png_structp png = png_create_write_struct(PNG_LIBPNG_VER_STRING, message, pngFail, pngWarn);
    if (!png)
        return false;
    png_infop info = png_create_info_struct(png);
    if (!info || setjmp(png_jmpbuf(png))) {
        png_destroy_write_struct(&png, &info);
        return false;
    }
    png_set_write_fn(png, out, pngWrite, pngFlush);
    png_set_compression_level(png, o.pngLevel);

    int filter = 0;
    switch (o.pngFilter) {
    // Filtering palette indexes nearly always makes the file larger.
    case PngFilter::Auto:    filter = in.palette ? PNG_FILTER_NONE : PNG_ALL_FILTERS; break;
    case PngFilter::None:    filter = PNG_FILTER_NONE; break;
    case PngFilter::Sub:     filter = PNG_FILTER_SUB; break;
    case PngFilter::Up:      filter = PNG_FILTER_UP; break;
    case PngFilter::Average: filter = PNG_FILTER_AVG; break;
    case PngFilter::Paeth:   filter = PNG_FILTER_PAETH; break;
    }
    png_set_filter(png, PNG_FILTER_TYPE_BASE, filter);

    png_set_IHDR(png, info, png_uint_32(in.width), png_uint_32(in.height), in.bitDepth, in.colorType,
                 PNG_INTERLACE_NONE, PNG_COMPRESSION_TYPE_DEFAULT, PNG_FILTER_TYPE_DEFAULT);
    if (in.palette)
        png_set_PLTE(png, info, in.palette, in.paletteSize);
    if (in.alphaSize)
        png_set_tRNS(png, info, in.alpha, in.alphaSize, nullptr);
    png_write_info(png, info);
    png_set_packing(png);           // rows hold one index per byte
    png_write_image(png, in.rows);
    png_write_end(png, info);
    png_destroy_write_struct(&png, &info);
    return true;
}

Encoded encodePng(const QImage& image, const ConvertOptions& o)
{
    Encoded result;
    PngImage png{};
    png.width = image.width();
    png.height = image.height();
    png.bitDepth = 8;

    QImage source;
    Quantized indexed;
    std::vector<png_color> palette;
    std::vector<png_byte> alpha;
    std::vector<png_bytep> rows(size_t(image.height()));

    if (o.depth == 8) {
        indexed = quantize(image, o.colors, o.dither, AlphaMode::Full);
        int lastTransparent = -1;
        for (int i = 0; i < indexed.palette.size(); i++) {
            const QRgb p = indexed.palette[i];
            palette.push_back({ png_byte(qRed(p)), png_byte(qGreen(p)), png_byte(qBlue(p)) });
            alpha.push_back(png_byte(qAlpha(p)));
            if (qAlpha(p) < 255) lastTransparent = i;
        }
        png.colorType = PNG_COLOR_TYPE_PALETTE;
        png.palette = palette.data();
        png.paletteSize = int(palette.size());
        png.alpha = alpha.data();
        png.alphaSize = lastTransparent + 1;
        png.bitDepth = palette.size() <= 2 ? 1 : palette.size() <= 4 ? 2 : palette.size() <= 16 ? 4 : 8;
        for (int y = 0; y < png.height; y++)
            rows[size_t(y)] = reinterpret_cast<png_bytep>(indexed.pixels.data()) + qsizetype(y) * png.width;
        result.paletteSize = png.paletteSize;
    } else {
        const bool rgba = o.depth == 32;
        source = rgba ? image.convertToFormat(QImage::Format_RGBA8888)
                      : flatten(image, o.background).convertToFormat(QImage::Format_RGB888);
        png.colorType = rgba ? PNG_COLOR_TYPE_RGB_ALPHA : PNG_COLOR_TYPE_RGB;
        for (int y = 0; y < png.height; y++)
            rows[size_t(y)] = source.scanLine(y);
    }
    png.rows = rows.data();

    char message[200] = "";
    if (!writePng(png, o, &result.data, message)) {
        result.data.clear();
        result.error = tr("PNG encoder: %1").arg(QString::fromLatin1(message));
    }
    return result;
}

// ---- GIF ---------------------------------------------------------------------------------------

int gifWrite(GifFileType* gif, const GifByteType* data, int size)
{
    static_cast<QByteArray*>(gif->UserData)->append(reinterpret_cast<const char*>(data), size);
    return size;
}

Encoded encodeGif(const QImage& image, const ConvertOptions& o)
{
    Encoded result;
    if (image.width() > 65535 || image.height() > 65535) {
        result.error = tr("GIF images cannot be larger than 65535 pixels per side");
        return result;
    }
    Quantized indexed = quantize(image, o.colors, o.dither, AlphaMode::Binary);
    result.paletteSize = int(indexed.palette.size());

    const int bits = GifBitSize(int(indexed.palette.size()));
    std::vector<GifColorType> colors(size_t(1) << bits, GifColorType{ 0, 0, 0 });
    for (int i = 0; i < indexed.palette.size(); i++) {
        const QRgb p = indexed.palette[i];
        colors[size_t(i)] = { GifByteType(qRed(p)), GifByteType(qGreen(p)), GifByteType(qBlue(p)) };
    }

    int code = 0;
    GifFileType* gif = EGifOpen(&result.data, gifWrite, &code);
    ColorMapObject* map = gif ? GifMakeMapObject(int(colors.size()), colors.data()) : nullptr;
    bool ok = gif && map;
    if (ok) {
        EGifSetGifVersion(gif, true);
        ok = EGifPutScreenDesc(gif, image.width(), image.height(), bits, 0, map) != GIF_ERROR;
    }
    if (ok && indexed.transparentIndex >= 0) {
        GraphicsControlBlock control{};
        control.TransparentColor = indexed.transparentIndex;
        GifByteType extension[4];
        EGifGCBToExtension(&control, extension);
        ok = EGifPutExtension(gif, GRAPHICS_EXT_FUNC_CODE, sizeof extension, extension) != GIF_ERROR;
    }
    if (ok)
        ok = EGifPutImageDesc(gif, 0, 0, image.width(), image.height(), false, nullptr) != GIF_ERROR;
    for (int y = 0; ok && y < image.height(); y++)
        ok = EGifPutLine(gif, reinterpret_cast<GifPixelType*>(indexed.pixels.data()) + qsizetype(y) * image.width(),
                         image.width()) != GIF_ERROR;
    if (!ok && gif)
        code = gif->Error;
    GifFreeMapObject(map);
    if (gif && EGifCloseFile(gif, ok ? &code : nullptr) == GIF_ERROR)
        ok = false;
    if (!ok) {
        const char* text = GifErrorString(code);
        result.data.clear();
        result.error = tr("GIF encoder: %1").arg(QString::fromLatin1(text ? text : "unknown error"));
    }
    return result;
}

} // namespace

bool depthAllowed(Format format, int depth)
{
    switch (format) {
    case Format::Jpg: return depth == 8 || depth == 24;
    case Format::Png: return depth == 8 || depth == 24 || depth == 32;
    case Format::Gif: return depth == 8;
    }
    return false;
}

QString formatExtension(Format format)
{
    return format == Format::Jpg ? QStringLiteral("jpg") : format == Format::Png ? QStringLiteral("png") : QStringLiteral("gif");
}

QImage flatten(const QImage& image, const QColor& background)
{
    if (!image.hasAlphaChannel())
        return image.convertToFormat(QImage::Format_RGB32);
    QImage out = image.convertToFormat(QImage::Format_ARGB32);
    const int br = background.red(), bg = background.green(), bb = background.blue();
    for (int y = 0; y < out.height(); y++) {
        auto* line = reinterpret_cast<QRgb*>(out.scanLine(y));
        for (int x = 0; x < out.width(); x++) {
            const QRgb p = line[x];
            const int a = qAlpha(p);
            if (a == 255) continue;
            line[x] = qRgb((qRed(p) * a + br * (255 - a) + 127) / 255,
                           (qGreen(p) * a + bg * (255 - a) + 127) / 255,
                           (qBlue(p) * a + bb * (255 - a) + 127) / 255);
        }
    }
    return out.convertToFormat(QImage::Format_RGB32);
}

LoadedImage loadImage(const QString& path)
{
    LoadedImage result;
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        result.error = file.errorString();
        return result;
    }
    result.fileSize = file.size();
    QImageReader reader(&file);
    reader.setDecideFormatFromContent(true);
    reader.setAutoTransform(true);              // apply the camera's rotation tag
    result.animated = reader.supportsAnimation() && reader.imageCount() > 1;
    const QImage image = reader.read();
    if (image.isNull()) {
        result.error = reader.errorString();
        return result;
    }
    result.sourceDepth = image.format() == QImage::Format_RGB32 ? 24 : image.depth();
    result.image = normalizeFormat(image);
    return result;
}

Encoded encodeImage(const QImage& image, const ConvertOptions& options)
{
    if (image.isNull())
        return { {}, tr("No image") };
    if (!depthAllowed(options.format, options.depth))
        return { {}, tr("%1-bit is not available for this format").arg(options.depth) };
    switch (options.format) {
    case Format::Jpg: return encodeJpeg(image, options);
    case Format::Png: return encodePng(image, options);
    case Format::Gif: return encodeGif(image, options);
    }
    return {};
}

QImage decodeImage(const QByteArray& data)
{
    QBuffer buffer;
    buffer.setData(data);
    buffer.open(QIODevice::ReadOnly);
    QImageReader reader(&buffer);
    return normalizeFormat(reader.read());
}
