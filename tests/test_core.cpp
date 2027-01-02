// Copyright (c) 2026 Dennis Lang

#include "core/Compare.h"
#include "core/Pipeline.h"
#include "core/Quantizer.h"

#include <QBuffer>
#include <QColorSpace>
#include <QImageReader>
#include <QSet>
#include <QElapsedTimer>
#include <QProcess>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QtTest>
#include <cmath>

namespace {

// Smooth gradients, texture and hard edges, with optional transparency.
QImage sample(int w = 320, int h = 240, bool alpha = false)
{
    QImage image(w, h, alpha ? QImage::Format_ARGB32 : QImage::Format_RGB32);
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            int r = x * 255 / w, g = y * 255 / h, b = int(127 + 120 * std::sin(x * 0.15) * std::cos(y * 0.11));
            if ((x / 40 + y / 40) % 5 == 0) { r = 255 - r; g = (x * 37 + y * 91) % 256; }
            image.setPixel(x, y, qRgba(r, g, b, alpha ? x * 255 / (w - 1) : 255));
        }
    return image;
}

ConvertOptions make(Format format, int depth)
{
    ConvertOptions o;
    o.format = format;
    o.depth = depth;
    return o;
}

QImage qtRead(const QByteArray& data, QByteArray* format = nullptr)
{
    QBuffer buffer;
    buffer.setData(data);
    buffer.open(QIODevice::ReadOnly);
    QImageReader reader(&buffer);
    if (format) *format = reader.format();
    return reader.read();
}

int pngField(const QByteArray& data, int offset) { return uchar(data[offset]); }

} // namespace

class TestCore : public QObject {
    Q_OBJECT
private slots:
    void formats_data()
    {
        QTest::addColumn<int>("format");
        QTest::addColumn<int>("depth");
        QTest::addColumn<QByteArray>("expected");
        QTest::newRow("jpg8") << int(Format::Jpg) << 8 << QByteArray("jpeg");
        QTest::newRow("jpg24") << int(Format::Jpg) << 24 << QByteArray("jpeg");
        QTest::newRow("png8") << int(Format::Png) << 8 << QByteArray("png");
        QTest::newRow("png24") << int(Format::Png) << 24 << QByteArray("png");
        QTest::newRow("png32") << int(Format::Png) << 32 << QByteArray("png");
        QTest::newRow("gif8") << int(Format::Gif) << 8 << QByteArray("gif");
    }
    void formats()
    {
        QFETCH(int, format);
        QFETCH(int, depth);
        QFETCH(QByteArray, expected);
        for (const QImage& image : { sample(), sample(320, 240, true), sample(1, 1), sample(17, 9), sample(3, 50) }) {
            const Encoded e = encodeImage(image, make(Format(format), depth));
            QVERIFY2(e.ok(), qPrintable(e.error));
            QByteArray actual;
            const QImage read = qtRead(e.data, &actual);
            QCOMPARE(actual, expected);
            QCOMPARE(read.size(), image.size());
        }
    }
    void opensListedFormats()       // the plugins are linked differently in the single-file build
    {
        const auto formats = QImageReader::supportedImageFormats();
        for (const char* format : { "jpg", "png", "gif", "webp", "tiff", "bmp", "svg", "ico", "tga" })
            QVERIFY2(formats.contains(format), format);
    }
    void unavailableDepths()
    {
        QVERIFY(!encodeImage(sample(), make(Format::Jpg, 32)).ok());
        QVERIFY(!encodeImage(sample(), make(Format::Gif, 24)).ok());
    }
    void pngHeaders()
    {
        const QImage image = sample(64, 64, true);
        // Byte 24 = bit depth, byte 25 = color type
        const QByteArray p8 = encodeImage(image, make(Format::Png, 8)).data;
        const QByteArray p24 = encodeImage(image, make(Format::Png, 24)).data;
        const QByteArray p32 = encodeImage(image, make(Format::Png, 32)).data;
        QCOMPARE(pngField(p8, 24), 8);  QCOMPARE(pngField(p8, 25), 3);
        QCOMPARE(pngField(p24, 24), 8); QCOMPARE(pngField(p24, 25), 2);
        QCOMPARE(pngField(p32, 24), 8); QCOMPARE(pngField(p32, 25), 6);
    }
    void pngLossless()
    {
        const QImage opaque = sample(), alpha = sample(320, 240, true);
        for (int f = 0; f <= int(PngFilter::Paeth); f++) {
            ConvertOptions o = make(Format::Png, 24);
            o.pngFilter = PngFilter(f);
            QCOMPARE(decodeImage(encodeImage(opaque, o).data), opaque);
            o.depth = 32;
            QCOMPARE(decodeImage(encodeImage(alpha, o).data), alpha);
        }
    }
    void fewColorsStayExact()
    {
        QImage image(50, 40, QImage::Format_RGB32);
        for (int y = 0; y < 40; y++)
            for (int x = 0; x < 50; x++)
                image.setPixel(x, y, qRgb((x % 4) * 80, (y % 3) * 100, 7));
        for (Format f : { Format::Png, Format::Gif }) {
            const Encoded e = encodeImage(image, make(f, 8));
            QCOMPARE(e.paletteSize, 12);
            QCOMPARE(decodeImage(e.data).convertToFormat(QImage::Format_RGB32), image);
        }
    }
    void colorLimit()
    {
        for (int colors : { 2, 3, 16, 100, 256 })
            for (bool dither : { false, true }) {
                ConvertOptions o = make(Format::Gif, 8);
                o.colors = colors;
                o.dither = dither;
                const Encoded e = encodeImage(sample(320, 240, true), o);
                QVERIFY(e.ok());
                QVERIFY(e.paletteSize <= colors);
                const QImage read = decodeImage(e.data);
                QSet<QRgb> used;
                for (int y = 0; y < read.height(); y++)
                    for (int x = 0; x < read.width(); x++) used << read.pixel(x, y);
                QVERIFY(used.size() <= colors);
            }
    }
    void paletteQuality()
    {
        ConvertOptions o = make(Format::Png, 8);
        o.dither = false;
        const QImage image = sample();
        const CompareStats s = compareImages(image, flatten(decodeImage(encodeImage(image, o).data), Qt::white), 0);
        QVERIFY2(s.psnr > 27, qPrintable(QString::number(s.psnr)));     // ImageMagick: see againstImageMagick()
    }
    // Checks the statistics and the palette quality against an independent implementation.
    void againstImageMagick()
    {
        const QString magick = QStandardPaths::findExecutable("magick");
        if (magick.isEmpty()) QSKIP("ImageMagick is not installed");
        QTemporaryDir dir;
        const QString a = dir.filePath("a.png"), b = dir.filePath("b.png"), c = dir.filePath("c.png");
        const auto run = [&](const QStringList& arguments) {
            QProcess p;
            p.start(magick, arguments);
            p.waitForFinished();
            return QString::fromLatin1(p.readAllStandardError() + p.readAllStandardOutput());
        };
        const auto metric = [&](const QString& name, bool normalized) {
            const QString text = run({ "compare", "-precision", "12", "-metric", name, a, b, "null:" });
            qInfo().noquote() << name << text.trimmed();
            const auto m = QRegularExpression(normalized ? "\\(([-+.e0-9]+)" : "^\\s*([-+.e0-9]+)").match(text);
            return m.hasMatch() ? m.captured(1).toDouble() : -1.0;
        };
        const QImage image = sample(640, 480);
        ConvertOptions o;
        o.quality = 60;
        const QImage converted = decodeImage(encodeImage(image, o).data);
        QVERIFY(image.save(a) && converted.save(b));
        const CompareStats s = compareImages(image, converted, 0);
        qInfo() << "ours: changed" << s.changed << "mae" << s.mae / 255 << "rmse" << s.rmse / 255 << "psnr" << s.psnr
                << "peak" << s.peak / 255.0;
        const double count = metric("PDC", false);
        if (count >= 0)                 // older ImageMagick versions do not have it
            QCOMPARE(double(s.changed), count);
        QVERIFY(std::abs(metric("MAE", true) - s.mae / 255) < 1e-5);
        QVERIFY(std::abs(metric("RMSE", true) - s.rmse / 255) < 1e-5);
        QVERIFY(std::abs(metric("PSNR", false) - s.psnr) < 0.01);

        run({ a, "+dither", "-colors", "256", c });
        const double theirs = compareImages(image, QImage(c).convertToFormat(QImage::Format_RGB32), 0).psnr;
        ConvertOptions p = make(Format::Png, 8);
        p.dither = false;
        const double ours = compareImages(image, decodeImage(encodeImage(image, p).data), 0).psnr;
        qInfo() << "256 colors, PSNR: ours" << ours << "ImageMagick" << theirs;
        QVERIFY(ours > theirs - 0.5);
    }
    void largeImageTiming()
    {
        if (!qEnvironmentVariableIsSet("LLIMGSHRINK_BENCH")) QSKIP("Set LLIMGSHRINK_BENCH to run");
        const QImage image = sample(6000, 4000);
        QElapsedTimer t;
        for (Format f : { Format::Jpg, Format::Png, Format::Gif }) {
            for (int depth : { 8, 24 }) {
                if (!depthAllowed(f, depth)) continue;
                t.start();
                const Encoded e = encodeImage(image, make(f, depth));
                const qint64 encode = t.restart();
                const QImage d = flatten(decodeImage(e.data), Qt::white);
                const qint64 decode = t.restart();
                compareImages(image, d, 0);
                qInfo() << formatExtension(f) << depth << "encode" << encode << "decode" << decode << "compare" << t.elapsed() << "ms";
            }
        }
        ConvertOptions o;
        for (JpegType j : { JpegType::Baseline, JpegType::Progressive }) {
            o.jpegType = j;
            t.start();
            encodeImage(image, o);
            qInfo() << "jpeg type" << int(j) << t.elapsed() << "ms";
        }
        o.jpegType = JpegType::MozJpeg;
        t.start();
        const int q = smallfryQuality(image, o);
        qInfo() << "auto quality" << q << t.elapsed() << "ms";
    }
    void gifTransparency()
    {
        const QImage image = sample(320, 240, true);
        const QImage read = decodeImage(encodeImage(image, make(Format::Gif, 8)).data);
        for (int x = 0; x < image.width(); x += 7)
            QCOMPARE(qAlpha(read.pixel(x, 100)), qAlpha(image.pixel(x, 100)) < 128 ? 0 : 255);
    }
    void pngPaletteAlpha()
    {
        const QImage image = sample(320, 240, true);
        const QImage read = decodeImage(encodeImage(image, make(Format::Png, 8)).data);
        double error = 0;
        for (int x = 0; x < image.width(); x++)
            error += std::abs(qAlpha(read.pixel(x, 100)) - qAlpha(image.pixel(x, 100)));
        QVERIFY(error / image.width() < 16);
    }
    void flattenUsesBackground()
    {
        QImage image(1, 1, QImage::Format_ARGB32);
        image.setPixel(0, 0, qRgba(200, 100, 0, 0));
        QCOMPARE(flatten(image, Qt::blue).pixel(0, 0), qRgb(0, 0, 255));
        image.setPixel(0, 0, qRgba(255, 0, 0, 128));
        QCOMPARE(flatten(image, Qt::white).pixel(0, 0), qRgb(255, 127, 127));
    }
    void jpegOptions()
    {
        const QImage image = sample(640, 480);
        const auto size = [&](JpegType t, Subsampling s, int q) {
            ConvertOptions o;
            o.jpegType = t; o.subsampling = s; o.quality = q;
            return encodeImage(image, o).data.size();
        };
        QVERIFY(size(JpegType::MozJpeg, Subsampling::S420, 30) < size(JpegType::MozJpeg, Subsampling::S420, 80));
        QVERIFY(size(JpegType::Baseline, Subsampling::S420, 80) < size(JpegType::Baseline, Subsampling::S444, 80));
        ConvertOptions o;
        o.jpegType = JpegType::Baseline;
        QVERIFY(encodeImage(image, o).data.contains("\xff\xc0"));
        o.jpegType = JpegType::Progressive;
        QVERIFY(encodeImage(image, o).data.contains("\xff\xc2"));
    }
    void statistics()
    {
        QImage a(100, 10, QImage::Format_RGB32), b;
        a.fill(qRgb(100, 100, 100));
        b = a;
        CompareStats s = compareImages(a, b, 0);
        QCOMPARE(s.changed, 0);
        QVERIFY(std::isinf(s.psnr));
        QVERIFY(std::abs(s.ssim - 1) < 1e-6);
        for (int x = 0; x < 100; x++) b.setPixel(x, 0, qRgb(103, 100, 94));     // 10% of the pixels
        s = compareImages(a, b, 0);
        QCOMPARE(s.changed, 100);
        QCOMPARE(s.peak, 6);
        QCOMPARE(s.mae, 0.3);
        QCOMPARE(s.rmse, std::sqrt(1.5));
        QCOMPARE(s.psnr, 10 * std::log10(65025 / 1.5));
        QCOMPARE(compareImages(a, b, 5).changed, 100);
        QCOMPARE(compareImages(a, b, 6).changed, 0);
    }
    void differencePictures()
    {
        QImage a(20, 20, QImage::Format_RGB32);
        a.fill(qRgb(50, 60, 70));
        QImage b = a;
        b.setPixel(3, 4, qRgb(55, 60, 60));
        DiffSettings s;
        s.amplify = 10;
        QCOMPARE(diffImage(a, b, DiffMode::Mask, s).pixel(3, 4), qRgb(255, 255, 255));
        QCOMPARE(diffImage(a, b, DiffMode::Mask, s).pixel(4, 4), qRgb(0, 0, 0));
        QCOMPARE(diffImage(a, b, DiffMode::Absolute, s).pixel(3, 4), qRgb(50, 0, 100));
        b.setPixel(3, 4, qRgb(150, 160, 170));      // large enough to register in the SSIM picture
        for (DiffMode m : { DiffMode::Highlight, DiffMode::Heatmap, DiffMode::Ssim }) {
            const QImage d = diffImage(a, b, m, s);
            QCOMPARE(d.size(), a.size());
            QVERIFY(d.pixel(3, 4) != d.pixel(19, 19));
        }
        QVERIFY(diffImage(a, b, DiffMode::None, s).isNull());
    }
    void smallfryScores()
    {
        const QImage image = sample(640, 480);
        ConvertOptions o;
        o.quality = 95;
        const double high = *smallfryScore(image, decodeImage(encodeImage(image, o).data));
        o.quality = 10;
        const double low = *smallfryScore(image, decodeImage(encodeImage(image, o).data));
        QVERIFY(high > low);
        QVERIFY(!smallfryScore(sample(8, 8), sample(8, 8)));
        QVERIFY(smallfryScore(sample(17, 17), sample(17, 17)));     // reads past the last row without padding
    }
    void smallfryLargeImage()
    {
        // The squared error sum is above 2^31 here; the original int counter overflowed.
        QImage a(3000, 2000, QImage::Format_RGB32), b(3000, 2000, QImage::Format_RGB32);
        a.fill(qRgb(200, 200, 200));
        b.fill(qRgb(170, 170, 170));
        const double psnr = 10 * std::log10(65025.0 / 900);
        QVERIFY(std::abs(*smallfryScore(a, b) - (psnr / 50 * 37.1891885161239 + 78.5328607296973)) < 1e-6);
    }
    void smallfryAuto()
    {
        const QImage image = sample(640, 480);
        ConvertOptions o;
        const int q = smallfryQuality(image, o);
        QVERIFY(q >= 1 && q <= 100);
        o.quality = q;
        const double score = *smallfryScore(image, decodeImage(encodeImage(image, o).data));
        QVERIFY2(score >= kSmallfryThreshold || q == 100, qPrintable(QString("q %1 score %2").arg(q).arg(score)));
        QCOMPARE(smallfryQuality(sample(4, 4), o), -1);
        // Same answer as smallfry's own one-at-a-time search
        for (double target : { 60.0, 90.0, 100.0, 105.0, 200.0 }) {
            int low = 1, high = 100;
            while (low <= high) {
                o.quality = (low + high) / 2;
                if (*smallfryScore(image, decodeImage(encodeImage(image, o).data)) < target) low = o.quality + 1;
                else high = o.quality - 1;
            }
            QCOMPARE(smallfryQuality(image, o, target), std::min(high + 1, 100));
        }
    }
    void colorProfile()
    {
        QImage image(8, 8, QImage::Format_RGB32);
        image.fill(qRgb(200, 50, 50));
        image.setColorSpace(QColorSpace(QColorSpace::DisplayP3));
        QTemporaryDir dir;
        const QString path = dir.filePath("p3.png");
        QVERIFY(image.save(path));
        const LoadedImage loaded = loadImage(path);
        QVERIFY(qRed(loaded.image.pixel(0, 0)) > 205);       // P3 red is stronger than sRGB red
        QVERIFY(!loaded.image.colorSpace().isValid());
    }
    void pipelineErrors()
    {
        Pipeline p;
        p.path = "does-not-exist.png";
        p.run(true, true);
        QVERIFY(!p.source.error.isEmpty());
        QVERIFY(!p.hasStats);
    }
    void pipelineCompare()
    {
        QTemporaryDir dir;
        const QString left = dir.filePath("left.png");
        const QString right = dir.filePath("right.png");
        const QString small = dir.filePath("small.png");
        QImage a = sample(64, 48);
        QImage b = a.mirrored();
        QVERIFY(a.save(left) && b.save(right) && sample(32, 24).save(small));

        Pipeline p;
        p.mode = AppMode::Compare;
        p.path = left;
        p.rightPath = right;
        p.modes[1] = DiffMode::Mask;
        p.run(true, false, true);
        QVERIFY(p.encoded.data.isEmpty());
        QVERIFY(!p.sizeMismatch);
        QVERIFY(p.hasStats);
        QVERIFY(p.stats.changed > 0);
        QVERIFY(p.views[0].isNull());
        QVERIFY(!p.views[1].isNull());

        p.rightPath = left;
        p.run(false, false, true);
        QVERIFY(p.hasStats);
        QCOMPARE(p.stats.changed, 0);

        p.rightPath = small;
        p.run(false, false, true);
        QVERIFY(p.sizeMismatch);
        QVERIFY(!p.hasStats);
        QVERIFY(p.views[1].isNull());
        QCOMPARE(p.converted.size(), QSize(32, 24));

        p.rightPath.clear();
        p.run(false, false, true);
        QVERIFY(!p.sizeMismatch);
        QVERIFY(!p.hasStats);
        QVERIFY(p.converted.isNull());
    }
};

QTEST_MAIN(TestCore)
#include "test_core.moc"
