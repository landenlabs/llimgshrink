// Copyright (c) 2026 Dennis Lang

#include "Quantizer.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <unordered_map>
#include <vector>

namespace {

using Vec = std::array<double, 4>;      // r g b a

struct Bin {
    Vec color;
    double weight;
};

struct Box {
    int begin, end;
    int axis = 0;
    double split = 0;
    double error = 0;                   // weighted squared error along the worst axis
};

// Fully transparent pixels all become one color, so their hidden RGB costs nothing.
QRgb normalize(QRgb p, AlphaMode mode)
{
    if (mode == AlphaMode::Binary)
        return qAlpha(p) < 128 ? 0u : (p | 0xff000000u);
    return qAlpha(p) == 0 ? 0u : p;
}

int histogramKey(QRgb p)
{
    return (qAlpha(p) >> 4) << 16 | (qRed(p) >> 3) << 11 | (qGreen(p) >> 2) << 5 | (qBlue(p) >> 3);
}

std::vector<Bin> buildHistogram(const std::vector<QRgb>& pixels)
{
    struct Sum { uint64_t n = 0, r = 0, g = 0, b = 0, a = 0; };
    std::vector<Sum> sums(1 << 20);
    for (QRgb p : pixels) {
        Sum& s = sums[histogramKey(p)];
        s.n++;
        s.r += qRed(p); s.g += qGreen(p); s.b += qBlue(p); s.a += qAlpha(p);
    }
    std::vector<Bin> bins;
    for (const Sum& s : sums) {
        if (!s.n) continue;
        const double n = double(s.n);
        bins.push_back({ { s.r / n, s.g / n, s.b / n, s.a / n }, n });
    }
    return bins;
}

void measure(Box& box, const std::vector<Bin>& bins)
{
    Vec sum{}, squares{};
    double weight = 0;
    for (int i = box.begin; i < box.end; i++) {
        weight += bins[i].weight;
        for (int c = 0; c < 4; c++) {
            sum[c] += bins[i].color[c] * bins[i].weight;
            squares[c] += bins[i].color[c] * bins[i].color[c] * bins[i].weight;
        }
    }
    box.error = 0;
    for (int c = 0; c < 4; c++) {
        const double error = squares[c] - sum[c] * sum[c] / weight;
        if (error > box.error) {
            box.error = error;
            box.axis = c;
            box.split = sum[c] / weight;
        }
    }
    if (box.end - box.begin < 2)
        box.error = 0;
}

int nearest(const std::vector<Vec>& palette, const Vec& color)
{
    int best = 0;
    double bestDistance = 1e30;
    for (int i = 0; i < int(palette.size()); i++) {
        double distance = 0;
        for (int c = 0; c < 4; c++) {
            const double d = palette[i][c] - color[c];
            distance += d * d;
        }
        if (distance < bestDistance) {
            bestDistance = distance;
            best = i;
        }
    }
    return best;
}

// Variance-based median cut, refined with a few k-means passes.
std::vector<Vec> buildPalette(std::vector<Bin> bins, int maxColors)
{
    std::vector<Box> boxes;
    Box all{ 0, int(bins.size()) };
    measure(all, bins);
    boxes.push_back(all);

    while (int(boxes.size()) < maxColors) {
        auto worst = std::max_element(boxes.begin(), boxes.end(),
            [](const Box& a, const Box& b) { return a.error < b.error; });
        if (worst->error <= 1e-6)
            break;
        const int axis = worst->axis;
        const double split = worst->split;
        auto middle = std::partition(bins.begin() + worst->begin, bins.begin() + worst->end,
            [=](const Bin& bin) { return bin.color[axis] <= split; });
        int mid = int(middle - bins.begin());
        if (mid == worst->begin || mid == worst->end) {     // rounding left one side empty
            worst->error = 0;
            continue;
        }
        Box upper{ mid, worst->end };
        worst->end = mid;
        measure(*worst, bins);
        measure(upper, bins);
        boxes.push_back(upper);
    }

    std::vector<Vec> palette;
    for (const Box& box : boxes) {
        Vec sum{};
        double weight = 0;
        for (int i = box.begin; i < box.end; i++) {
            weight += bins[i].weight;
            for (int c = 0; c < 4; c++) sum[c] += bins[i].color[c] * bins[i].weight;
        }
        for (double& v : sum) v /= weight;
        palette.push_back(sum);
    }

    for (int pass = 0; pass < 4; pass++) {
        std::vector<Vec> sums(palette.size(), Vec{});
        std::vector<double> weights(palette.size(), 0.0);
        for (const Bin& bin : bins) {
            const int i = nearest(palette, bin.color);
            weights[i] += bin.weight;
            for (int c = 0; c < 4; c++) sums[i][c] += bin.color[c] * bin.weight;
        }
        for (size_t i = 0; i < palette.size(); i++)
            if (weights[i] > 0)
                for (int c = 0; c < 4; c++) palette[i][c] = sums[i][c] / weights[i];
    }
    return palette;
}

// Nearest-color lookup, cached on 6 bits per color channel and 4 bits of alpha.
class ColorMap {
public:
    explicit ColorMap(const QList<QRgb>& palette) : m_cache(1 << 22, -1)
    {
        for (QRgb p : palette)
            m_palette.push_back({ double(qRed(p)), double(qGreen(p)), double(qBlue(p)), double(qAlpha(p)) });
    }
    int find(int r, int g, int b, int a)
    {
        int16_t& slot = m_cache[(a >> 4) << 18 | (r >> 2) << 12 | (g >> 2) << 6 | (b >> 2)];
        if (slot < 0) {
            const Vec center{ double((r & ~3) + 1.5), double((g & ~3) + 1.5), double((b & ~3) + 1.5),
                              a >= 240 ? 255.0 : a < 16 ? 0.0 : double((a & ~15) + 7.5) };
            slot = int16_t(nearest(m_palette, center));
        }
        return slot;
    }
private:
    std::vector<Vec> m_palette;
    std::vector<int16_t> m_cache;
};

void mapPlain(const std::vector<QRgb>& source, Quantized& out, ColorMap& map)
{
    auto* dst = reinterpret_cast<uchar*>(out.pixels.data());
    for (size_t i = 0; i < source.size(); i++) {
        const QRgb p = source[i];
        dst[i] = uchar(qAlpha(p) == 0 && out.transparentIndex >= 0
            ? out.transparentIndex
            : map.find(qRed(p), qGreen(p), qBlue(p), qAlpha(p)));
    }
}

// Floyd-Steinberg, alternating direction on each row.
void mapDithered(const std::vector<QRgb>& source, Quantized& out, ColorMap& map)
{
    const int w = out.width, h = out.height;
    auto* dst = reinterpret_cast<uchar*>(out.pixels.data());
    std::vector<std::array<int, 3>> current(w + 2), next(w + 2);     // error * 16

    for (int y = 0; y < h; y++) {
        std::fill(next.begin(), next.end(), std::array<int, 3>{});
        const int step = (y & 1) ? -1 : 1;
        for (int n = 0, x = step > 0 ? 0 : w - 1; n < w; n++, x += step) {
            const size_t i = size_t(y) * w + x;
            const QRgb p = source[i];
            if (qAlpha(p) == 0) {
                dst[i] = uchar(out.transparentIndex >= 0 ? out.transparentIndex : map.find(0, 0, 0, 0));
                continue;
            }
            const auto& err = current[x + 1];
            const int want[3] = {
                std::clamp(qRed(p) + err[0] / 16, 0, 255),
                std::clamp(qGreen(p) + err[1] / 16, 0, 255),
                std::clamp(qBlue(p) + err[2] / 16, 0, 255) };
            const int index = map.find(want[0], want[1], want[2], qAlpha(p));
            dst[i] = uchar(index);
            const QRgb got = out.palette[index];
            const int diff[3] = { want[0] - qRed(got), want[1] - qGreen(got), want[2] - qBlue(got) };
            for (int c = 0; c < 3; c++) {
                current[x + 1 + step][c] += diff[c] * 7;
                next[x + 1 - step][c] += diff[c] * 3;
                next[x + 1][c] += diff[c] * 5;
                next[x + 1 + step][c] += diff[c];
            }
        }
        std::swap(current, next);
    }
}

} // namespace

Quantized quantize(const QImage& input, int maxColors, bool dither, AlphaMode alphaMode)
{
    const QImage image = input.convertToFormat(QImage::Format_ARGB32);
    maxColors = std::clamp(maxColors, 2, 256);

    Quantized out;
    out.width = image.width();
    out.height = image.height();
    const size_t count = size_t(out.width) * out.height;
    out.pixels.resize(qsizetype(count));

    std::vector<QRgb> source(count);
    std::unordered_map<QRgb, int> exact;
    bool transparent = false;
    size_t i = 0;
    for (int y = 0; y < out.height; y++) {
        const auto* line = reinterpret_cast<const QRgb*>(image.constScanLine(y));
        for (int x = 0; x < out.width; x++, i++) {
            const QRgb p = source[i] = normalize(line[x], alphaMode);
            transparent |= qAlpha(p) == 0;
            if (int(exact.size()) <= maxColors)
                exact.try_emplace(p, int(exact.size()));
        }
    }

    if (int(exact.size()) <= maxColors) {
        out.palette.resize(qsizetype(exact.size()));
        for (const auto& [color, index] : exact)
            out.palette[index] = color;
        for (size_t n = 0; n < count; n++)
            out.pixels[qsizetype(n)] = char(exact[source[n]]);
        if (transparent && alphaMode == AlphaMode::Binary)
            out.transparentIndex = exact[0u];
        return out;
    }

    const bool reserve = transparent && alphaMode == AlphaMode::Binary;
    std::vector<Bin> bins;
    if (reserve) {
        std::vector<QRgb> opaque;
        std::copy_if(source.begin(), source.end(), std::back_inserter(opaque), [](QRgb p) { return qAlpha(p) != 0; });
        bins = buildHistogram(opaque);
    } else {
        bins = buildHistogram(source);
    }
    for (const Vec& c : buildPalette(std::move(bins), maxColors - (reserve ? 1 : 0)))
        out.palette << qRgba(qRound(c[0]), qRound(c[1]), qRound(c[2]), qRound(c[3]));

    ColorMap map(out.palette);          // built before the transparent entry is added
    if (reserve) {
        out.transparentIndex = int(out.palette.size());
        out.palette << 0u;
    }
    if (dither)
        mapDithered(source, out, map);
    else
        mapPlain(source, out, map);
    return out;
}
