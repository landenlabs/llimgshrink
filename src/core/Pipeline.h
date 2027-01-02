// Copyright (c) 2026 Dennis Lang
// Load -> convert -> compare, as one step that can run on a worker thread.
#pragma once
#include "Compare.h"

enum class AppMode { Compress, Compare };

struct Pipeline {
    // Input
    AppMode mode = AppMode::Compress;
    QString path;
    QString rightPath;                      // Compare mode: second image
    ConvertOptions options;                 // quality is updated when autoQuality is set
    bool autoQuality = false;
    DiffMode modes[2] = { DiffMode::None, DiffMode::None };     // left, right
    DiffSettings diff;

    // Output. Results of an earlier run are reused when they still apply.
    LoadedImage source;
    LoadedImage rightSource;                // Compare mode: loaded second image
    Encoded encoded;
    QImage converted;                       // the encoded file (or rightSource in Compare mode), decoded
    CompareStats stats;
    bool hasStats = false;
    bool autoFailed = false;
    bool sizeMismatch = false;              // Compare mode: left and right have different sizes
    QImage views[2];                        // difference pictures; null for DiffMode::None

    void run(bool reload, bool reencode, bool reloadRight = false);
};
