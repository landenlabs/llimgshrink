// Copyright (c) 2026 Dennis Lang
// Right panel, top: output format, bit depth and compression settings.
#pragma once
#include "core/Codec.h"
#include <QWidget>

class QCheckBox;
class QComboBox;
class QFormLayout;
class QLabel;
class QPushButton;
class QSlider;
class QSpinBox;

class ConvertPanel : public QWidget {
    Q_OBJECT
public:
    explicit ConvertPanel(QWidget* parent = nullptr);
    ConvertOptions options() const;
    void setOptions(const ConvertOptions& options);     // does not emit changed()
    void setQuality(int quality);                       // does not emit changed()
    void setAutoBusy(bool busy);

signals:
    void changed();
    void autoQualityRequested();

private:
    void formatChanged();
    void updateRows();
    void edited();
    void showBackground();

    QFormLayout* m_form;
    QComboBox *m_format, *m_depth, *m_jpegType, *m_subsampling, *m_pngFilter;
    QSlider *m_quality, *m_level;
    QSpinBox *m_qualityBox, *m_levelBox, *m_colors;
    QWidget *m_qualityRow, *m_levelRow;
    QCheckBox* m_dither;
    QPushButton *m_auto, *m_background;
    QColor m_backgroundColor = Qt::white;
    bool m_updating = false;
};
