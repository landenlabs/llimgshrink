// Copyright (c) 2026 Dennis Lang
// Difference statistics, difference pictures and the smallfry JPEG score.
#pragma once
#include "Codec.h"
#include <QImage>
#include <optional>

enum class DiffMode {
    None,           // the image itself
    Highlight,      // changed pixels in red over a faded original
    Mask,           // changed pixels white, the rest black
    Absolute,       // |original - converted| per channel, amplified
    Heatmap,        // largest channel difference as a color scale, amplified
    Ssim            // structural similarity: dark = same, bright = different
};

struct DiffSettings {
    int threshold = 0;      // a pixel has changed when any channel differs by more than this
    int amplify = 8;        // for Absolute and Heatmap
    bool operator==(const DiffSettings&) const = default;
};

struct CompareStats {
    qint64 pixels = 0;
    qint64 changed = 0;
    double mae = 0;                     // 0..255
    double rmse = 0;                    // 0..255
    double channelRmse[3] = {};         // R G B
    double psnr = 0;                    // dB, infinity when identical
    int peak = 0;                       // largest channel difference
    double ssim = 1;                    // luma, 11x11 Gaussian window
    std::optional<double> smallfry;     // empty when the image is too small to score
};

// Both images must be RGB32 and the same size; use flatten() first.
CompareStats compareImages(const QImage& original, const QImage& converted, int threshold);
QImage diffImage(const QImage& original, const QImage& converted, DiffMode mode, const DiffSettings& settings);

// smallfry's own cut-off for "no obvious visible loss". The scale tops out near 115.7.
inline constexpr double kSmallfryThreshold = 99.91 + 4.13 / 2;
std::optional<double> smallfryScore(const QImage& original, const QImage& converted);

// Lowest JPG quality whose smallfry score reaches the target (binary search, as smallfry does).
int smallfryQuality(const QImage& image, ConvertOptions options, double target = kSmallfryThreshold);
