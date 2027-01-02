// Copyright (c) 2026 Dennis Lang

#include "FolderPanel.h"

#include <QClipboard>
#include <QCollator>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileSystemModel>
#include <QGuiApplication>
#include <QHeaderView>
#include <QImageReader>
#include <QInputDialog>
#include <QLineEdit>
#include <QListWidget>
#include <QLocale>
#include <QMenu>
#include <QMessageBox>
#include <QProcess>
#include <QScrollBar>
#include <QSignalBlocker>
#include <QSplitter>
#include <QStyle>
#include <QTreeView>
#include <QUrl>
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
    m_list->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_list, &QListWidget::customContextMenuRequested, this, &FolderPanel::showFileMenu);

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
            QMetaObject::invokeMethod(this, [this, generation, path, row, image] {
                setThumbnail(generation, path, row, image);
            }, Qt::QueuedConnection);
        });
    }
}

void FolderPanel::setThumbnail(int generation, const QString& path, int rowHint, const QImage& image)
{
    if (generation != m_generation)
        return;
    int row = rowHint;
    if (row < 0 || row >= m_list->count() || m_list->item(row)->data(Qt::UserRole).toString() != path)
        row = findRow(path);
    if (row < 0)
        return;
    const QPixmap pixmap = QPixmap::fromImage(image);
    QIcon icon(pixmap);
    icon.addPixmap(pixmap, QIcon::Selected);        // otherwise Qt tints the selected picture
    m_list->item(row)->setIcon(icon);
}

int FolderPanel::findRow(const QString& path) const
{
    for (int i = 0; i < m_list->count(); i++)
        if (m_list->item(i)->data(Qt::UserRole).toString() == path)
            return i;
    return -1;
}

void FolderPanel::showFileMenu(const QPoint& pos)
{
    QListWidgetItem* item = m_list->itemAt(pos);
    if (!item)
        return;
    const QString path = item->data(Qt::UserRole).toString();
    QMenu menu(m_list);

    QAction* openLoc = menu.addAction(style()->standardIcon(QStyle::SP_DirOpenIcon), tr("Open Location"));
    openLoc->setObjectName(QStringLiteral("openLocation"));
    connect(openLoc, &QAction::triggered, this, [this, path] { openLocation(path); });

    QAction* copy = menu.addAction(tr("Copy Path"));
    copy->setObjectName(QStringLiteral("copyPath"));
    connect(copy, &QAction::triggered, this, [this, path] { copyPath(path); });

    menu.addSeparator();

    QAction* rename = menu.addAction(tr("Rename..."));
    rename->setObjectName(QStringLiteral("rename"));
    connect(rename, &QAction::triggered, this, [this, path] { renameFile(path); });

    QAction* remove = menu.addAction(style()->standardIcon(QStyle::SP_TrashIcon), tr("Delete"));
    remove->setObjectName(QStringLiteral("delete"));
    connect(remove, &QAction::triggered, this, [this, path] { deleteFile(path); });

    menu.exec(m_list->viewport()->mapToGlobal(pos));
}

void FolderPanel::openLocation(const QString& path)
{
    const QString native = QDir::toNativeSeparators(path);
#ifdef Q_OS_WIN
    QProcess process;
    process.setProgram(QStringLiteral("explorer.exe"));
    process.setNativeArguments(QStringLiteral("/select,\"%1\"").arg(native));
    if (process.startDetached())
        return;
#elif defined(Q_OS_MACOS)
    if (QProcess::startDetached(QStringLiteral("open"), { QStringLiteral("-R"), path }))
        return;
#endif
    QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(path).absolutePath()));
}

void FolderPanel::copyPath(const QString& path)
{
    QGuiApplication::clipboard()->setText(QDir::toNativeSeparators(path));
}

void FolderPanel::renameFile(const QString& path)
{
    const QFileInfo info(path);
    const QString oldName = info.fileName();
    QInputDialog dialog(this);
    dialog.setWindowTitle(tr("Rename"));
    dialog.setLabelText(tr("New name:"));
    dialog.setTextValue(oldName);
    dialog.resize(400, dialog.sizeHint().height());
    QTimer::singleShot(0, &dialog, [&dialog, &oldName] {
        if (auto* edit = dialog.findChild<QLineEdit*>()) {
            const int dot = oldName.lastIndexOf(QLatin1Char('.'));
            if (dot > 0)
                edit->setSelection(0, dot);
            else
                edit->selectAll();
        }
    });
    if (dialog.exec() != QDialog::Accepted)
        return;

    const QString newName = dialog.textValue().trimmed();
    if (newName.isEmpty() || newName == oldName)
        return;
    if (newName.contains(QLatin1Char('/')) || newName.contains(QLatin1Char('\\'))) {
        QMessageBox::warning(this, tr("Rename"), tr("The file name cannot contain slashes."));
        return;
    }

    const QString newPath = info.absoluteDir().filePath(newName);
#if defined(Q_OS_WIN) || defined(Q_OS_MACOS)
    const bool sameFile = QString::compare(oldName, newName, Qt::CaseInsensitive) == 0;
#else
    const bool sameFile = false;
#endif
    if (!sameFile && QFileInfo::exists(newPath)) {
        QMessageBox::warning(this, tr("Rename"), tr("\"%1\" already exists.").arg(newName));
        return;
    }

    QFile file(path);
    if (!file.rename(newPath)) {
        QMessageBox::warning(this, tr("Rename"), tr("Could not rename \"%1\":\n%2").arg(oldName, file.errorString()));
        return;
    }

    const QFileInfo newInfo(newPath);
    const QString absNewPath = newInfo.absoluteFilePath();
    const int row = findRow(path);
    if (row >= 0) {
        QListWidgetItem* item = m_list->item(row);
        item->setText(newInfo.fileName() + QLatin1Char('\n') + QLocale().formattedDataSize(newInfo.size()));
        item->setData(Qt::UserRole, absNewPath);
        item->setToolTip(QDir::toNativeSeparators(absNewPath));
    }
    emit fileRenamed(path, absNewPath);
}

void FolderPanel::deleteFile(const QString& path)
{
    const QFileInfo info(path);
#ifdef Q_OS_WIN
    const QString question = tr("Move \"%1\" to the Recycle Bin?").arg(info.fileName());
#else
    const QString question = tr("Move \"%1\" to the Trash?").arg(info.fileName());
#endif
    if (QMessageBox::question(this, tr("Delete"), question,
                              QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
        return;

    QFile file(path);
    if (!file.moveToTrash()) {
        QMessageBox::warning(this, tr("Delete"),
                             tr("Could not delete \"%1\":\n%2").arg(info.fileName(), file.errorString()));
        return;
    }

    const int row = findRow(path);
    bool wasCurrent = false;
    if (row >= 0) {
        wasCurrent = m_list->currentRow() == row;
        const QSignalBlocker block(m_list);
        delete m_list->takeItem(row);
    }
    emit fileDeleted(path);
    if (wasCurrent && m_list->count() > 0) {
        const int next = std::min(row, m_list->count() - 1);
        const QSignalBlocker block(m_list);
        m_list->setCurrentRow(next);
        emit imageSelected(m_list->item(next)->data(Qt::UserRole).toString());
    }
}
