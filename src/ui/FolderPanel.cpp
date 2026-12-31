// Copyright (c) 2026 Dennis Lang

#include "FolderPanel.h"

#include <QCollator>
#include <QDir>
#include <QFileSystemModel>
#include <QHeaderView>
#include <QImageReader>
#include <QListWidget>
#include <QLocale>
#include <QScrollBar>
#include <QSignalBlocker>
#include <QSplitter>
#include <QTreeView>
#include <QVBoxLayout>
#include <algorithm>

namespace { constexpr int kThumb = 56; }

FolderPanel::FolderPanel(QWidget* parent) : QWidget(parent)
{
    m_model = new QFileSystemModel(this);
    m_model->setFilter(QDir::AllDirs | QDir::Drives | QDir::NoDotAndDotDot);
    m_model->setRootPath(QString());

    m_tree = new QTreeView;
    m_tree->setModel(m_model);
    m_tree->setHeaderHidden(true);
    for (int c = 1; c < m_model->columnCount(); c++)
        m_tree->hideColumn(c);

    m_list = new QListWidget;
    m_list->setIconSize({ kThumb, kThumb });
    m_list->setUniformItemSizes(true);

    auto* splitter = new QSplitter(Qt::Vertical);
    splitter->addWidget(m_tree);
    splitter->addWidget(m_list);
    splitter->setStretchFactor(0, 2);
    splitter->setStretchFactor(1, 3);
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(splitter);

    m_pool.setMaxThreadCount(4);
    // Folders load in the background, in any order, and push the selected one out of view.
    // Keep bringing it back until things settle or the user moves the tree.
    m_reveal.setSingleShot(true);
    m_reveal.setInterval(50);
    connect(&m_reveal, &QTimer::timeout, this, [this] {
        m_tree->scrollTo(m_tree->currentIndex(), QAbstractItemView::PositionAtCenter);
    });
    const auto reveal = [this] { if (!m_revealUntil.hasExpired()) m_reveal.start(); };
    connect(m_model, &QFileSystemModel::directoryLoaded, this, reveal);
    connect(m_model, &QFileSystemModel::rowsInserted, this, reveal);
    connect(m_model, &QFileSystemModel::layoutChanged, this, reveal);
    const auto stop = [this] { m_reveal.stop(); m_revealUntil.setRemainingTime(0); };
    connect(m_tree, &QTreeView::pressed, this, stop);
    connect(m_tree->verticalScrollBar(), &QScrollBar::actionTriggered, this, stop);

    connect(m_tree->selectionModel(), &QItemSelectionModel::currentChanged, this,
            [this](const QModelIndex& index) { listFolder(m_model->filePath(index)); });
    connect(m_list, &QListWidget::currentItemChanged, this, [this](QListWidgetItem* item) {
        if (item) emit imageSelected(item->data(Qt::UserRole).toString());
    });
}

FolderPanel::~FolderPanel()
{
    m_generation++;
    m_pool.clear();
    m_pool.waitForDone();
}

QStringList FolderPanel::nameFilters()
{
    QStringList filters;
    for (const QByteArray& format : QImageReader::supportedImageFormats())
        filters << QStringLiteral("*.") + QString::fromLatin1(format);
    return filters;
}

void FolderPanel::setFolder(const QString& folder)
{
    const QModelIndex index = m_model->index(folder);
    if (index.isValid()) {
        const QSignalBlocker block(m_tree->selectionModel());
        m_tree->setCurrentIndex(index);
        m_tree->scrollTo(index, QAbstractItemView::PositionAtCenter);
        m_revealUntil.setRemainingTime(5000);
        m_reveal.start();
        m_tree->viewport()->update();
    }
    listFolder(folder);
}

void FolderPanel::selectFile(const QString& path)
{
    const QFileInfo info(path);
    if (QDir(info.absolutePath()) != QDir(m_folder) || m_folder.isEmpty())
        setFolder(info.absolutePath());
    const QSignalBlocker block(m_list);
    for (int i = 0; i < m_list->count(); i++)
        if (QFileInfo(m_list->item(i)->data(Qt::UserRole).toString()) == info)
            m_list->setCurrentRow(i);
}

void FolderPanel::step(int delta)
{
    if (m_list->count())
        m_list->setCurrentRow(std::clamp(m_list->currentRow() + delta, 0, m_list->count() - 1));
}

void FolderPanel::listFolder(const QString& folder)
{
    m_folder = folder;
    const int generation = ++m_generation;
    m_pool.clear();
    {
        const QSignalBlocker block(m_list);
        m_list->clear();
    }

    QFileInfoList files = QDir(folder).entryInfoList(nameFilters(), QDir::Files);
    QCollator collator;
    collator.setNumericMode(true);
    collator.setCaseSensitivity(Qt::CaseInsensitive);
    std::sort(files.begin(), files.end(), [&](const QFileInfo& a, const QFileInfo& b) {
        return collator.compare(a.fileName(), b.fileName()) < 0;
    });

    QPixmap blank(kThumb, kThumb);
    blank.fill(Qt::transparent);
    for (int row = 0; row < files.size(); row++) {
        const QString path = files[row].absoluteFilePath();
        auto* item = new QListWidgetItem(QIcon(blank), files[row].fileName() + QLatin1Char('\n')
                                         + QLocale().formattedDataSize(files[row].size()));
        item->setData(Qt::UserRole, path);
        item->setToolTip(QDir::toNativeSeparators(path));
        m_list->addItem(item);
        m_pool.start([this, generation, row, path] {
            if (generation != m_generation)
                return;
            QImageReader reader(path);
            reader.setAutoTransform(true);
            const QSize size = reader.size();
            if (size.isValid() && (size.width() > kThumb || size.height() > kThumb))
                reader.setScaledSize(size.scaled(kThumb, kThumb, Qt::KeepAspectRatio).expandedTo({ 1, 1 }));
            QImage image = reader.read();
            if (image.isNull())
                return;
            if (image.width() > kThumb || image.height() > kThumb)
                image = image.scaled(kThumb, kThumb, Qt::KeepAspectRatio, Qt::SmoothTransformation);
            QMetaObject::invokeMethod(this, [this, generation, row, image] { setThumbnail(generation, row, image); },
                                      Qt::QueuedConnection);
        });
    }
}

void FolderPanel::setThumbnail(int generation, int row, const QImage& image)
{
    if (generation != m_generation || row >= m_list->count())
        return;
    const QPixmap pixmap = QPixmap::fromImage(image);
    QIcon icon(pixmap);
    icon.addPixmap(pixmap, QIcon::Selected);        // otherwise Qt tints the selected picture
    m_list->item(row)->setIcon(icon);
}
