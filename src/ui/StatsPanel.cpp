// Copyright (c) 2026 Dennis Lang

#include "StatsPanel.h"

#include <QFormLayout>
#include <QLabel>
#include <QLocale>
#include <QSpinBox>
#include <cmath>

StatsPanel::StatsPanel(QWidget* parent) : QWidget(parent)
{
    auto* form = new QFormLayout(this);
    m_threshold = new QSpinBox;
    m_threshold->setRange(0, 254);
    m_threshold->setToolTip(tr("A pixel counts as changed when any channel differs by more than this"));
    m_amplify = new QSpinBox;
    m_amplify->setRange(1, 64);
    m_amplify->setPrefix(QStringLiteral("x"));
    m_amplify->setToolTip(tr("Brightens the Difference and Heatmap views"));
    form->addRow(tr("Ignore up to"), m_threshold);
    form->addRow(tr("Amplify"), m_amplify);

    m_original = addRow(form, tr("Original file"));
    m_converted = addRow(form, tr("Converted file"));
    m_saved = addRow(form, tr("Saved"));
    m_originalTitle = qobject_cast<QLabel*>(form->labelForField(m_original));
    m_convertedTitle = qobject_cast<QLabel*>(form->labelForField(m_converted));
    m_savedTitle = qobject_cast<QLabel*>(form->labelForField(m_saved));
    m_bpp = addRow(form, tr("Bits per pixel"), tr("Size of the right file divided by the number of pixels"));
    m_changed = addRow(form, tr("Changed pixels"));
    m_peak = addRow(form, tr("Largest change"), tr("Largest difference in any color channel (0-255)"));
    m_mae = addRow(form, tr("Mean error"), tr("MAE: average absolute difference (0-255)"));
    m_rmse = addRow(form, tr("RMSE"), tr("Root mean square error (0-255)"));
    m_channels = addRow(form, tr("RMSE R / G / B"));
    m_psnr = addRow(form, tr("PSNR"), tr("Higher is better. Above about 40 dB differences are hard to see"));
    m_ssim = addRow(form, tr("SSIM"), tr("Structural similarity of brightness. 1 = identical"));
    m_smallfry = addRow(form, tr("Smallfry"),
        tr("JPG quality score. At %1 or more, smallfry expects no obvious visible loss")
            .arg(kSmallfryThreshold, 0, 'f', 1));
    setSettings({});
    show(Pipeline());

    connect(m_threshold, &QSpinBox::valueChanged, this, &StatsPanel::changed);
    connect(m_amplify, &QSpinBox::valueChanged, this, &StatsPanel::changed);
}

QLabel* StatsPanel::addRow(QFormLayout* form, const QString& name, const QString& tip)
{
    auto* label = new QLabel;
    label->setTextInteractionFlags(Qt::TextSelectableByMouse);
    label->setToolTip(tip);
    form->addRow(name, label);
    form->labelForField(label)->setToolTip(tip);
    return label;
}

DiffSettings StatsPanel::settings() const { return { m_threshold->value(), m_amplify->value() }; }

void StatsPanel::setSettings(const DiffSettings& s)
{
    m_threshold->setValue(s.threshold);
    m_amplify->setValue(s.amplify);
}

void StatsPanel::show(const Pipeline& r)
{
    const bool compare = r.mode == AppMode::Compare;
    m_originalTitle->setText(compare ? tr("Left file") : tr("Original file"));
    m_convertedTitle->setText(compare ? tr("Right file") : tr("Converted file"));
    m_savedTitle->setText(compare ? tr("Size diff") : tr("Saved"));

    const QLocale locale;
    const QString none = QStringLiteral("-");
    m_original->setText(r.source.image.isNull() ? none : locale.formattedDataSize(r.source.fileSize));
    const bool hasRight = compare ? !r.rightSource.image.isNull() : r.hasStats;
    const qint64 rightSize = compare ? r.rightSource.fileSize : r.encoded.data.size();
    m_converted->setText(hasRight ? locale.formattedDataSize(rightSize) : none);
    if (!r.source.image.isNull() && hasRight && r.source.fileSize) {
        const double saved = 100.0 * (1 - double(rightSize) / double(r.source.fileSize));
        m_saved->setText(saved >= 0 ? tr("%1%").arg(saved, 0, 'f', 1) : tr("%1% larger").arg(-saved, 0, 'f', 1));
    } else {
        m_saved->setText(none);
    }
    if (!r.hasStats) {
        for (QLabel* label : { m_bpp, m_changed, m_peak, m_mae, m_rmse, m_channels, m_psnr, m_ssim, m_smallfry })
            label->setText(none);
        return;
    }
    const CompareStats& s = r.stats;
    m_bpp->setText(QString::number(double(rightSize) * 8 / double(s.pixels), 'f', 2));
    m_changed->setText(tr("%1 (%2%)").arg(locale.toString(s.changed)).arg(100.0 * s.changed / s.pixels, 0, 'f', 2));
    m_peak->setText(QString::number(s.peak));
    m_mae->setText(QString::number(s.mae, 'f', 3));
    m_rmse->setText(QString::number(s.rmse, 'f', 3));
    m_channels->setText(QStringLiteral("%1 / %2 / %3").arg(s.channelRmse[0], 0, 'f', 2)
                            .arg(s.channelRmse[1], 0, 'f', 2).arg(s.channelRmse[2], 0, 'f', 2));
    m_psnr->setText(std::isinf(s.psnr) ? tr("identical") : tr("%1 dB").arg(s.psnr, 0, 'f', 2));
    m_ssim->setText(QString::number(s.ssim, 'f', 5));
    m_smallfry->setText(!s.smallfry ? tr("image too small")
        : tr("%1 (%2)").arg(*s.smallfry, 0, 'f', 1)
              .arg(*s.smallfry >= kSmallfryThreshold ? tr("good") : tr("visible loss likely")));
}
