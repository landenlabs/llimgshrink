// Copyright (c) 2026 Dennis Lang

#include "Compare.h"

#include <algorithm>
#include <cmath>
#include <future>
#include <limits>
#include <mutex>
#include <vector>

#include <opencv2/core.hpp>
#include <opencv2/imgproc.hpp>

extern "C" {
#include "metric.h"
}

namespace {

cv::Mat wrap(const QImage& image)
{
    return cv::Mat(image.height(), image.width(), CV_8UC4, const_cast<uchar*>(image.constBits()),
                   size_t(image.bytesPerLine()));
}

cv::Mat luma(const QImage& image)
{
    cv::Mat gray;
    cv::cvtColor(wrap(image), gray, cv::COLOR_BGRA2GRAY);
    return gray;
}

const QRgb* row(const QImage& image, int y) { return reinterpret_cast<const QRgb*>(image.constScanLine(y)); }

int largestDifference(QRgb a, QRgb b)
{
    return std::max({ std::abs(qRed(a) - qRed(b)), std::abs(qGreen(a) - qGreen(b)), std::abs(qBlue(a) - qBlue(b)) });
}

// Mean SSIM; fills map (CV_32F) when given. Works in strips to limit memory on large images.
double ssim(const cv::Mat& a, const cv::Mat& b, cv::Mat* map)
{
    constexpr int kStrip = 256, kMargin = 5;
    constexpr double c1 = 0.01 * 255 * 0.01 * 255, c2 = 0.03 * 255 * 0.03 * 255;
    if (map)
        map->create(a.size(), CV_32F);
    const int strips = (a.rows + kStrip - 1) / kStrip;
    std::vector<double> sums(size_t(strips), 0.0);

    cv::parallel_for_(cv::Range(0, strips), [&](const cv::Range& range) {
        for (int s = range.start; s < range.end; s++) {
            const int top = s * kStrip, bottom = std::min(top + kStrip, a.rows);
            const int from = std::max(0, top - kMargin), to = std::min(a.rows, bottom + kMargin);
            cv::Mat x, y;
            a.rowRange(from, to).convertTo(x, CV_32F);
            b.rowRange(from, to).convertTo(y, CV_32F);
            const auto blur = [](const cv::Mat& in) {
                cv::Mat out;
                cv::GaussianBlur(in, out, cv::Size(11, 11), 1.5, 1.5, cv::BORDER_REPLICATE);
                return out;
            };
            const cv::Mat mx = blur(x), my = blur(y);
            const cv::Mat xx = blur(x.mul(x)), yy = blur(y.mul(y)), xy = blur(x.mul(y));
            double sum = 0;
            for (int r = top; r < bottom; r++) {
                const int i = r - from;
                const float *pmx = mx.ptr<float>(i), *pmy = my.ptr<float>(i);
                const float *pxx = xx.ptr<float>(i), *pyy = yy.ptr<float>(i), *pxy = xy.ptr<float>(i);
                float* out = map ? map->ptr<float>(r) : nullptr;
                for (int c = 0; c < a.cols; c++) {
                    const double ux = pmx[c], uy = pmy[c];
                    const double vx = pxx[c] - ux * ux, vy = pyy[c] - uy * uy, cov = pxy[c] - ux * uy;
                    const double value = ((2 * ux * uy + c1) * (2 * cov + c2))
                                       / ((ux * ux + uy * uy + c1) * (vx + vy + c2));
                    sum += value;
                    if (out) out[c] = float(value);
                }
            }
            sums[size_t(s)] = sum;
        }
    });
    double total = 0;
    for (double s : sums) total += s;
    return total / double(a.total());
}

QImage applyColorMap(const cv::Mat& gray)
{
    cv::Mat bgr;
    cv::applyColorMap(gray, bgr, cv::COLORMAP_INFERNO);
    QImage out(gray.cols, gray.rows, QImage::Format_RGB32);
    cv::Mat target = wrap(out);
    cv::cvtColor(bgr, target, cv::COLOR_BGR2BGRA);
    return out;
}

} // namespace

std::optional<double> smallfryScore(const QImage& original, const QImage& converted)
{
    const int w = original.width(), h = original.height();
    if (w < 9 && h < 9)
        return std::nullopt;            // no 8x8 block edges to measure
    // The metric can read one row past the end, so the last row is repeated.
    const auto plane = [&](const QImage& image) {
        std::vector<uint8_t> out(size_t(w) * (h + 1));
        const cv::Mat gray = luma(image);
        for (int y = 0; y <= h; y++)
            std::copy_n(gray.ptr<uint8_t>(std::min(y, h - 1)), w, out.data() + size_t(y) * w);
        return out;
    };
    std::vector<uint8_t> a = plane(original), b = plane(converted);
    return getmetric(a.data(), b.data(), w, h);
}

int smallfryQuality(const QImage& image, ConvertOptions options, double target)
{
    const QImage reference = flatten(image, options.background);
    options.format = Format::Jpg;
    if (!depthAllowed(Format::Jpg, options.depth))
        options.depth = 24;
    const auto score = [&](int quality) -> std::optional<double> {
        ConvertOptions o = options;
        o.quality = quality;
        const Encoded encoded = encodeImage(reference, o);
        const QImage decoded = encoded.ok() ? decodeImage(encoded.data) : QImage();
        return decoded.isNull() ? std::nullopt : smallfryScore(reference, decoded);
    };
    // Each round also scores both qualities the search could need next, so it takes half as many
    // rounds and still gives the same answer as a plain binary search.
    int low = 1, high = 100;
    while (low <= high) {
        const int middle = (low + high) / 2;
        const int below = (low + middle - 1) / 2, above = (middle + 1 + high) / 2;
        std::future<std::optional<double>> lower, upper;
        if (low < middle) lower = std::async(std::launch::async, score, below);
        if (middle < high) upper = std::async(std::launch::async, score, above);
        const auto step = [&](int quality, const std::optional<double>& value) {
            if (*value < target) low = quality + 1;
            else high = quality - 1;
        };
        const auto center = score(middle);
        if (!center)
            return -1;
        step(middle, center);
        auto& next = *center < target ? upper : lower;
        if (next.valid()) {
            const auto value = next.get();
            if (!value)
                return -1;
            step(*center < target ? above : below, value);
        }
    }
    return std::min(high + 1, 100);
}

CompareStats compareImages(const QImage& a, const QImage& b, int threshold)
{
    CompareStats stats;
    stats.pixels = qint64(a.width()) * a.height();
    qint64 absolute = 0, squares[3] = {};
    std::mutex mutex;

    cv::parallel_for_(cv::Range(0, a.height()), [&](const cv::Range& range) {
        qint64 abs = 0, sq[3] = {}, changed = 0;
        int peak = 0;
        for (int y = range.start; y < range.end; y++) {
            const QRgb *pa = row(a, y), *pb = row(b, y);
            for (int x = 0; x < a.width(); x++) {
                const int d[3] = { std::abs(qRed(pa[x]) - qRed(pb[x])), std::abs(qGreen(pa[x]) - qGreen(pb[x])),
                                   std::abs(qBlue(pa[x]) - qBlue(pb[x])) };
                for (int c = 0; c < 3; c++) {
                    abs += d[c];
                    sq[c] += qint64(d[c]) * d[c];
                }
                const int largest = std::max({ d[0], d[1], d[2] });
                peak = std::max(peak, largest);
                changed += largest > threshold;
            }
        }
        const std::lock_guard lock(mutex);
        absolute += abs;
        stats.changed += changed;
        stats.peak = std::max(stats.peak, peak);
        for (int c = 0; c < 3; c++) squares[c] += sq[c];
    });

    const double n = double(stats.pixels);
    double mse = 0;
    for (int c = 0; c < 3; c++) {
        stats.channelRmse[c] = std::sqrt(squares[c] / n);
        mse += squares[c] / n / 3;
    }
    stats.mae = absolute / n / 3;
    stats.rmse = std::sqrt(mse);
    stats.psnr = mse > 0 ? 10 * std::log10(255.0 * 255.0 / mse) : std::numeric_limits<double>::infinity();
    stats.ssim = ssim(luma(a), luma(b), nullptr);
    stats.smallfry = smallfryScore(a, b);
    return stats;
}

QImage diffImage(const QImage& a, const QImage& b, DiffMode mode, const DiffSettings& settings)
{
    if (mode == DiffMode::None)
        return {};
    if (mode == DiffMode::Ssim) {
        cv::Mat map, gray;
        ssim(luma(a), luma(b), &map);
        map.convertTo(gray, CV_8U, -255, 255);      // 1 -> 0, 0 or less -> 255
        return applyColorMap(gray);
    }
    if (mode == DiffMode::Heatmap) {
        cv::Mat gray(a.height(), a.width(), CV_8U);
        for (int y = 0; y < a.height(); y++) {
            const QRgb *pa = row(a, y), *pb = row(b, y);
            uchar* out = gray.ptr(y);
            for (int x = 0; x < a.width(); x++)
                out[x] = uchar(std::min(255, largestDifference(pa[x], pb[x]) * settings.amplify));
        }
        return applyColorMap(gray);
    }

    QImage out(a.size(), QImage::Format_RGB32);
    for (int y = 0; y < a.height(); y++) {
        const QRgb *pa = row(a, y), *pb = row(b, y);
        auto* dst = reinterpret_cast<QRgb*>(out.scanLine(y));
        for (int x = 0; x < a.width(); x++) {
            const bool changed = largestDifference(pa[x], pb[x]) > settings.threshold;
            if (mode == DiffMode::Mask) {
                dst[x] = changed ? qRgb(255, 255, 255) : qRgb(0, 0, 0);
            } else if (mode == DiffMode::Highlight) {
                const int faded = 190 + qGray(pa[x]) / 4;
                dst[x] = changed ? qRgb(220, 20, 40) : qRgb(faded, faded, faded);
            } else {
                const auto scale = [&](int p, int q) { return std::min(255, std::abs(p - q) * settings.amplify); };
                dst[x] = qRgb(scale(qRed(pa[x]), qRed(pb[x])), scale(qGreen(pa[x]), qGreen(pb[x])),
                              scale(qBlue(pa[x]), qBlue(pb[x])));
            }
        }
    }
    return out;
}
