// Copyright (c) 2026 Dennis Lang
// Right panel, bottom: difference settings and statistics.
#pragma once
#include "core/Pipeline.h"
#include <QWidget>

class QFormLayout;
class QLabel;
class QSpinBox;

class StatsPanel : public QWidget {
    Q_OBJECT
public:
    explicit StatsPanel(QWidget* parent = nullptr);
    DiffSettings settings() const;
    void setSettings(const DiffSettings& settings);
    void show(const Pipeline& result);

signals:
    void changed();

private:
    QLabel* addRow(QFormLayout* form, const QString& name, const QString& tip = {});
    QSpinBox *m_threshold, *m_amplify;
    QLabel *m_originalTitle, *m_convertedTitle, *m_savedTitle;
    QLabel *m_original, *m_converted, *m_saved, *m_bpp, *m_changed, *m_peak, *m_mae, *m_rmse, *m_channels,
           *m_psnr, *m_ssim, *m_smallfry;
};
