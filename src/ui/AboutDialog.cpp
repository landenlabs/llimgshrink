// Copyright (c) 2026 Dennis Lang

#include "AboutDialog.h"

#include <QDialogButtonBox>
#include <QFormLayout>
#include <QLabel>
#include <QMovie>
#include <QVBoxLayout>

namespace {

QLabel* bold(const QString& text)
{
    auto* label = new QLabel(text);
    QFont font = label->font();
    font.setBold(true);
    label->setFont(font);
    return label;
}

QLabel* link(const QString& url)
{
    auto* label = new QLabel(QStringLiteral("<a href=\"%1\">%1</a>").arg(url));
    label->setOpenExternalLinks(true);
    return label;
}

} // namespace

AboutDialog::AboutDialog(QWidget* parent) : QDialog(parent)
{
    setWindowTitle(tr("About llimgshrink"));
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(16, 16, 16, 16);
    layout->setSpacing(10);
    layout->setSizeConstraint(QLayout::SetFixedSize);

    auto* logo = new QLabel;
    logo->setObjectName(QStringLiteral("logo"));
    logo->setFixedSize(400, 225);
    m_movie = new QMovie(QStringLiteral(":/screens/landenlabs.webp"), {}, this);
    logo->setMovie(m_movie);
    // Play once and stay on the last frame, although the file is set to repeat
    connect(m_movie, &QMovie::frameChanged, this, [this](int frame) {
        if (frame == m_movie->frameCount() - 1)
            m_movie->setPaused(true);
    });
    layout->addWidget(logo);

    auto* name = bold(QStringLiteral("llimgshrink"));
    QFont font = name->font();
    font.setPointSize(15);
    name->setFont(font);
    layout->addWidget(name);

    auto* description = new QLabel(tr("%1 - Side by side image viewer for converting images and tuning their "
                                      "compression.").arg(QStringLiteral(APP_VERSION)));
    description->setWordWrap(true);
    layout->addWidget(description);

    auto* form = new QFormLayout;
    form->setLabelAlignment(Qt::AlignRight | Qt::AlignTop);
    form->addRow(bold(tr("Author:")), new QLabel(QStringLiteral("Dennis Lang")));
    form->addRow(bold(tr("Built:")), new QLabel(QStringLiteral(BUILD_DATE)));
    form->addRow(new QLabel, new QLabel(tr("Created by LanDen Labs (%1)").arg(QStringLiteral(BUILD_DATE).left(4))));
    form->addRow(new QLabel, new QLabel(QStringLiteral("Copyright (c) 2026 Dennis Lang")));
    form->addRow(bold(tr("Website:")), link(QStringLiteral("https://landenlabs.com")));
    form->addRow(bold(tr("GitHub:")), link(QStringLiteral("https://github.com/landenlabs/llimgshrink")));
    auto* uses = new QLabel(tr("Qt %1 (LGPL), MozJPEG, libpng, zlib, giflib, OpenCV, smallfry")
                                .arg(QString::fromLatin1(qVersion())));
    uses->setWordWrap(true);
    form->addRow(bold(tr("Uses:")), uses);
    layout->addLayout(form);

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    layout->addWidget(buttons);
}

void AboutDialog::showEvent(QShowEvent* event)
{
    QDialog::showEvent(event);
    m_movie->start();
}
