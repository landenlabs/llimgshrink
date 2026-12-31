// Copyright (c) 2026 Dennis Lang
// Load -> convert -> compare, as one step that can run on a worker thread.
#pragma once
#include "Compare.h"

struct Pipeline {
    // Input
    QString path;
    ConvertOptions options;                 // quality is updated when autoQuality is set
    bool autoQuality = false;
    DiffMode modes[2] = { DiffMode::None, DiffMode::None };     // left, right
    DiffSettings diff;

    // Output. Results of an earlier run are reused when they still apply.
    LoadedImage source;
    Encoded encoded;
    QImage converted;                       // the encoded file, decoded again
    CompareStats stats;
    bool hasStats = false;
    bool autoFailed = false;
    QImage views[2];                        // difference pictures; null for DiffMode::None

    void run(bool reload, bool reencode);
};
