// Copyright (c) 2026 Dennis Lang

#include "Pipeline.h"

#include <QCoreApplication>

void Pipeline::run(bool reload, bool reencode, bool reloadRight)
{
    if (reload)
        source = path.isEmpty() ? LoadedImage{} : loadImage(path);

    hasStats = false;
    sizeMismatch = false;
    views[0] = views[1] = QImage();

    if (mode == AppMode::Compare) {
        if (reloadRight)
            rightSource = rightPath.isEmpty() ? LoadedImage{} : loadImage(rightPath);
        encoded = {};
        autoFailed = false;
        converted = rightSource.image;
        if (source.image.isNull() || rightSource.image.isNull())
            return;
        if (source.image.size() != rightSource.image.size()) {
            sizeMismatch = true;
            return;
        }
        const QImage a = flatten(source.image, options.background);
        const QImage b = flatten(rightSource.image, options.background);
        stats = compareImages(a, b, diff.threshold);
        hasStats = true;
        for (int i = 0; i < 2; i++)
            views[i] = i == 1 && modes[1] == modes[0] ? views[0] : diffImage(a, b, modes[i], diff);
        return;
    }

    if (reload || reencode || autoQuality) {
        encoded = {};
        converted = {};
        autoFailed = false;
        if (source.image.isNull())
            autoQuality = false;
        if (autoQuality) {
            const int quality = smallfryQuality(source.image, options);
            autoFailed = quality < 0;
            if (!autoFailed)
                options.quality = quality;
        }
        if (!source.image.isNull()) {
            encoded = encodeImage(source.image, options);
            if (encoded.ok())
                converted = decodeImage(encoded.data);
            if (encoded.ok() && converted.size() != source.image.size())
                encoded = { {}, QCoreApplication::translate("Pipeline", "The converted image could not be read back") };
        }
    }

    if (!encoded.ok())
        return;
    // Transparency is compared as it looks on the chosen background.
    const QImage a = flatten(source.image, options.background);
    const QImage b = flatten(converted, options.background);
    stats = compareImages(a, b, diff.threshold);
    hasStats = true;
    for (int i = 0; i < 2; i++)
        views[i] = i == 1 && modes[1] == modes[0] ? views[0] : diffImage(a, b, modes[i], diff);
}
