// Copyright (c) 2026 Dennis Lang

#include "ConvertPanel.h"

#include <QCheckBox>
#include <QColorDialog>
#include <QComboBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QPushButton>
#include <QSlider>
#include <QSpinBox>

namespace {

QWidget* sliderRow(QSlider*& slider, QSpinBox*& box, int low, int high)
{
    slider = new QSlider(Qt::Horizontal);
    slider->setRange(low, high);
    box = new QSpinBox;
    box->setRange(low, high);
    QObject::connect(slider, &QSlider::valueChanged, box, &QSpinBox::setValue);
    QObject::connect(box, &QSpinBox::valueChanged, slider, &QSlider::setValue);
    auto* row = new QWidget;
    auto* layout = new QHBoxLayout(row);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(slider, 1);
    layout->addWidget(box);
    return row;
}

template <typename T> T current(const QComboBox* box) { return T(box->currentData().toInt()); }

template <typename T> void select(QComboBox* box, T value)
{
    const int index = box->findData(int(value));
    if (index >= 0) box->setCurrentIndex(index);
}

} // namespace

ConvertPanel::ConvertPanel(QWidget* parent) : QWidget(parent)
{
    m_format = new QComboBox;
    m_format->addItem(tr("JPG"), int(Format::Jpg));
    m_format->addItem(tr("PNG"), int(Format::Png));
    m_format->addItem(tr("GIF"), int(Format::Gif));
    m_depth = new QComboBox;

    m_qualityRow = sliderRow(m_quality, m_qualityBox, 1, 100);
    m_auto = new QPushButton(tr("Auto quality (smallfry)"));
    m_auto->setToolTip(tr("Find the lowest quality that smallfry scores as having no obvious visible loss"));
    m_jpegType = new QComboBox;
    m_jpegType->addItem(tr("MozJPEG (smallest)"), int(JpegType::MozJpeg));
    m_jpegType->addItem(tr("Progressive"), int(JpegType::Progressive));
    m_jpegType->addItem(tr("Baseline"), int(JpegType::Baseline));
    m_subsampling = new QComboBox;
    m_subsampling->addItem(tr("4:4:4 (full color)"), int(Subsampling::S444));
    m_subsampling->addItem(tr("4:2:2"), int(Subsampling::S422));
    m_subsampling->addItem(tr("4:2:0 (smallest)"), int(Subsampling::S420));

    m_levelRow = sliderRow(m_level, m_levelBox, 0, 9);
    m_levelRow->setToolTip(tr("PNG is lossless: the level changes file size and speed, not the picture"));
    m_pngFilter = new QComboBox;
    m_pngFilter->addItem(tr("Automatic"), int(PngFilter::Auto));
    m_pngFilter->addItem(tr("None"), int(PngFilter::None));
    m_pngFilter->addItem(tr("Sub"), int(PngFilter::Sub));
    m_pngFilter->addItem(tr("Up"), int(PngFilter::Up));
    m_pngFilter->addItem(tr("Average"), int(PngFilter::Average));
    m_pngFilter->addItem(tr("Paeth"), int(PngFilter::Paeth));

    m_colors = new QSpinBox;
    m_colors->setRange(2, 256);
    m_dither = new QCheckBox(tr("Dither"));
    m_background = new QPushButton;
    m_background->setToolTip(tr("Color that replaces transparency when the output cannot store it"));

    m_form = new QFormLayout(this);
    m_form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    m_form->addRow(tr("Format"), m_format);
    m_form->addRow(tr("Bit depth"), m_depth);
    m_form->addRow(tr("Quality"), m_qualityRow);
    m_form->addRow(QString(), m_auto);
    m_form->addRow(tr("Type"), m_jpegType);
    m_form->addRow(tr("Chroma"), m_subsampling);
    m_form->addRow(tr("Level"), m_levelRow);
    m_form->addRow(tr("Filter"), m_pngFilter);
    m_form->addRow(tr("Colors"), m_colors);
    m_form->addRow(QString(), m_dither);
    m_form->addRow(tr("Background"), m_background);

    setOptions({});

    connect(m_format, &QComboBox::currentIndexChanged, this, &ConvertPanel::formatChanged);
    for (QComboBox* box : { m_depth, m_jpegType, m_subsampling, m_pngFilter })
        connect(box, &QComboBox::currentIndexChanged, this, &ConvertPanel::edited);
    for (QSpinBox* box : { m_qualityBox, m_levelBox, m_colors })
        connect(box, &QSpinBox::valueChanged, this, &ConvertPanel::edited);
    connect(m_dither, &QCheckBox::toggled, this, &ConvertPanel::edited);
    connect(m_auto, &QPushButton::clicked, this, &ConvertPanel::autoQualityRequested);
    connect(m_background, &QPushButton::clicked, this, [this] {
        const QColor color = QColorDialog::getColor(m_backgroundColor, this);
        if (!color.isValid()) return;
        m_backgroundColor = color;
        showBackground();
        edited();
    });
}

ConvertOptions ConvertPanel::options() const
{
    ConvertOptions o;
    o.format = current<Format>(m_format);
    o.depth = m_depth->currentData().toInt();
    o.quality = m_qualityBox->value();
    o.jpegType = current<JpegType>(m_jpegType);
    o.subsampling = current<Subsampling>(m_subsampling);
    o.pngLevel = m_levelBox->value();
    o.pngFilter = current<PngFilter>(m_pngFilter);
    o.colors = m_colors->value();
    o.dither = m_dither->isChecked();
    o.background = m_backgroundColor;
    return o;
}

void ConvertPanel::setOptions(const ConvertOptions& o)
{
    m_updating = true;
    select(m_format, o.format);
    formatChanged();
    select(m_depth, o.depth);
    m_qualityBox->setValue(o.quality);
    select(m_jpegType, o.jpegType);
    select(m_subsampling, o.subsampling);
    m_levelBox->setValue(o.pngLevel);
    select(m_pngFilter, o.pngFilter);
    m_colors->setValue(o.colors);
    m_dither->setChecked(o.dither);
    m_backgroundColor = o.background;
    showBackground();
    updateRows();
    m_updating = false;
}

void ConvertPanel::setQuality(int quality)
{
    m_updating = true;
    m_qualityBox->setValue(quality);
    m_updating = false;
}

void ConvertPanel::setAutoBusy(bool busy)
{
    m_auto->setEnabled(!busy);
    m_auto->setText(busy ? tr("Searching...") : tr("Auto quality (smallfry)"));
}

void ConvertPanel::formatChanged()
{
    const bool outer = m_updating;
    m_updating = true;
    const Format format = current<Format>(m_format);
    const int previous = m_depth->currentData().toInt();
    m_depth->clear();
    if (depthAllowed(format, 8))
        m_depth->addItem(format == Format::Jpg ? tr("8-bit grayscale") : tr("8-bit palette"), 8);
    if (depthAllowed(format, 24))
        m_depth->addItem(tr("24-bit color"), 24);
    if (depthAllowed(format, 32))
        m_depth->addItem(tr("32-bit color + alpha"), 32);
    // Keep the depth when possible, but don't turn a palette image into a grayscale JPG.
    select(m_depth, 24);
    if (previous != 8 || format == Format::Gif)
        select(m_depth, previous);
    m_updating = outer;
    edited();
}

void ConvertPanel::updateRows()
{
    const ConvertOptions o = options();
    const bool jpg = o.format == Format::Jpg, png = o.format == Format::Png;
    const bool palette = !jpg && o.depth == 8;
    m_form->setRowVisible(m_qualityRow, jpg);
    m_form->setRowVisible(m_auto, jpg);
    m_form->setRowVisible(m_jpegType, jpg);
    m_form->setRowVisible(m_subsampling, jpg && o.depth != 8);
    m_form->setRowVisible(m_levelRow, png);
    m_form->setRowVisible(m_pngFilter, png);
    m_form->setRowVisible(m_colors, palette);
    m_form->setRowVisible(m_dither, palette);
    m_form->setRowVisible(m_background, o.depth == 24 || jpg);
}

void ConvertPanel::edited()
{
    if (m_updating)
        return;
    updateRows();
    emit changed();
}

void ConvertPanel::showBackground()
{
    QPixmap swatch(16, 16);
    swatch.fill(m_backgroundColor);
    m_background->setIcon(swatch);
    m_background->setText(m_backgroundColor.name());
}
