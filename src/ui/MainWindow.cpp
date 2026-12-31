// Copyright (c) 2026 Dennis Lang

#include "MainWindow.h"
#include "AboutDialog.h"
#include "ConvertPanel.h"
#include "FolderPanel.h"
#include "ImageView.h"
#include "StatsPanel.h"

#include <QCloseEvent>
#include <QComboBox>
#include <QDir>
#include <QDockWidget>
#include <QFileDialog>
#include <QGuiApplication>
#include <QLabel>
#include <QMessageBox>
#include <QMimeData>
#include <QSaveFile>
#include <QScrollArea>
#include <QSettings>
#include <QSplitter>
#include <QStatusBar>
#include <QStyle>
#include <QStyleHints>
#include <QToolBar>
#include <QVBoxLayout>
#include <QtConcurrentRun>

namespace {

QDockWidget* addDock(QMainWindow* window, Qt::DockWidgetArea area, const QString& name, const QString& title,
                     QWidget* content, bool scroll)
{
    auto* dock = new QDockWidget(title, window);
    dock->setObjectName(name);
    if (scroll) {
        auto* area2 = new QScrollArea;
        area2->setWidgetResizable(true);
        area2->setFrameShape(QFrame::NoFrame);
        area2->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        area2->setWidget(content);
        area2->setMinimumWidth(content->minimumSizeHint().width() + 20);
        content = area2;
    }
    dock->setWidget(content);
    window->addDockWidget(area, dock);
    return dock;
}

} // namespace

MainWindow::MainWindow(QWidget* parent) : QMainWindow(parent)
{
    setWindowTitle(QStringLiteral("llimgshrink"));
    setAcceptDrops(true);
    resize(1500, 900);

    m_sync = new ViewSync(this);
    m_splitter = new QSplitter(Qt::Horizontal);
    m_splitter->addWidget(buildPane(0, tr("Original")));
    m_splitter->addWidget(buildPane(1, tr("Converted")));
    m_splitter->setSizes({ 1000, 1000 });
    m_splitter->setChildrenCollapsible(false);
    setCentralWidget(m_splitter);

    m_folders = new FolderPanel;
    m_convert = new ConvertPanel;
    m_stats = new StatsPanel;
    m_leftDock = addDock(this, Qt::LeftDockWidgetArea, QStringLiteral("folders"), tr("Folders"), m_folders, false);
    m_convertDock = addDock(this, Qt::RightDockWidgetArea, QStringLiteral("convert"), tr("Convert"), m_convert, true);
    m_statsDock = addDock(this, Qt::RightDockWidgetArea, QStringLiteral("stats"), tr("Differences"), m_stats, true);
    resizeDocks({ m_leftDock, m_convertDock }, { 260, 300 }, Qt::Horizontal);

    m_pixelLabel = new QLabel;
    m_infoLabel = new QLabel;
    m_zoomLabel = new QLabel;
    statusBar()->addWidget(m_infoLabel, 1);
    statusBar()->addPermanentWidget(m_pixelLabel);
    statusBar()->addPermanentWidget(m_zoomLabel);

    buildToolBar();

    m_timer.setSingleShot(true);
    connect(&m_timer, &QTimer::timeout, this, &MainWindow::start);
    connect(&m_watcher, &QFutureWatcher<Pipeline>::finished, this, &MainWindow::finished);
    connect(m_sync, &ViewSync::changed, this, &MainWindow::updateZoom);
    connect(m_folders, &FolderPanel::imageSelected, this, &MainWindow::loadFile);
    connect(m_convert, &ConvertPanel::changed, this, [this] { schedule(150); });
    connect(m_convert, &ConvertPanel::autoQualityRequested, this, [this] {
        if (m_path.isEmpty()) return;
        m_autoQuality = true;
        schedule(0);
    });
    connect(m_stats, &StatsPanel::changed, this, [this] { schedule(150); });

    QSettings settings;
    const QString theme = settings.value("theme").toString();       // empty: follow the system
    if (!theme.isEmpty())
        QGuiApplication::styleHints()->setColorScheme(theme == QLatin1String("dark") ? Qt::ColorScheme::Dark
                                                                                    : Qt::ColorScheme::Light);
    restoreGeometry(settings.value("geometry").toByteArray());
    restoreState(settings.value("state").toByteArray());
    m_saveFolder = settings.value("saveFolder").toString();
    setStacked(settings.value("stacked").toBool());
    ConvertOptions o;
    settings.beginGroup("convert");
    o.format = Format(settings.value("format", int(o.format)).toInt());
    o.depth = settings.value("depth", o.depth).toInt();
    o.quality = settings.value("quality", o.quality).toInt();
    o.jpegType = JpegType(settings.value("jpegType", int(o.jpegType)).toInt());
    o.subsampling = Subsampling(settings.value("subsampling", int(o.subsampling)).toInt());
    o.pngLevel = settings.value("pngLevel", o.pngLevel).toInt();
    o.pngFilter = PngFilter(settings.value("pngFilter", int(o.pngFilter)).toInt());
    o.colors = settings.value("colors", o.colors).toInt();
    o.dither = settings.value("dither", o.dither).toBool();
    const QColor background(settings.value("background").toString());
    if (background.isValid()) o.background = background;
    settings.endGroup();
    m_convert->setOptions(o);
    const QString folder = settings.value("folder").toString();
    m_folders->setFolder(QDir(folder).exists() && !folder.isEmpty() ? folder : QDir::homePath());

    showResult();
}

QWidget* MainWindow::buildPane(int side, const QString& title)
{
    auto* pane = new QWidget;
    m_titles[side] = new QLabel(title);
    m_titles[side]->setMinimumWidth(40);
    auto* modes = m_modes[side] = new QComboBox;
    modes->addItem(side == 0 ? tr("Original image") : tr("Converted image"), int(DiffMode::None));
    modes->addItem(tr("Changed pixels (red)"), int(DiffMode::Highlight));
    modes->addItem(tr("Changed pixels (mask)"), int(DiffMode::Mask));
    modes->addItem(tr("Difference"), int(DiffMode::Absolute));
    modes->addItem(tr("Heatmap"), int(DiffMode::Heatmap));
    modes->addItem(tr("Structure (SSIM)"), int(DiffMode::Ssim));
    connect(modes, &QComboBox::currentIndexChanged, this, [this] { schedule(0); });

    auto* header = new QHBoxLayout;
    header->addWidget(m_titles[side], 1);
    header->addWidget(new QLabel(tr("Show:")));
    header->addWidget(modes);
    auto* layout = new QVBoxLayout(pane);
    layout->setContentsMargins(2, 2, 2, 2);
    layout->addLayout(header);
    m_views[side] = new ImageView(m_sync);
    layout->addWidget(m_views[side], 1);
    connect(m_views[side], &ImageView::hovered, this, &MainWindow::showPixel);
    return pane;
}

void MainWindow::buildToolBar()
{
    QToolBar* bar = addToolBar(tr("Main"));
    bar->setObjectName(QStringLiteral("toolbar"));
    bar->setMovable(false);
    bar->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    const auto add = [&](const QString& text, const QKeySequence& key, auto slot) {
        QAction* action = bar->addAction(text);
        action->setShortcut(key);
        if (!key.isEmpty())
            action->setToolTip(QStringLiteral("%1 (%2)").arg(text, key.toString(QKeySequence::NativeText)));
        connect(action, &QAction::triggered, this, slot);
        return action;
    };

    add(tr("Open"), QKeySequence::Open, [this] {
        const QString path = QFileDialog::getOpenFileName(this, tr("Open image"), m_folders->folder(),
            tr("Images (%1)").arg(FolderPanel::nameFilters().join(QLatin1Char(' '))));
        if (!path.isEmpty()) openPath(path);
    })->setIcon(style()->standardIcon(QStyle::SP_DialogOpenButton));
    m_saveAction = add(tr("Save as"), QKeySequence::Save, [this] { save(); });
    m_saveAction->setIcon(style()->standardIcon(QStyle::SP_DialogSaveButton));
    bar->addSeparator();
    add(tr("Previous"), Qt::Key_PageUp, [this] { m_folders->step(-1); })
        ->setIcon(style()->standardIcon(QStyle::SP_ArrowBack));
    add(tr("Next"), Qt::Key_PageDown, [this] { m_folders->step(1); })
        ->setIcon(style()->standardIcon(QStyle::SP_ArrowForward));
    bar->addSeparator();
    const auto zoom = [this](double factor) { m_sync->zoomAt(factor, m_sync->center()); };
    add(tr("Fit"), QKeySequence(Qt::CTRL | Qt::Key_0), [this] { m_sync->setFit(); });
    add(tr("100%"), QKeySequence(Qt::CTRL | Qt::Key_1), [this] { m_sync->setScale(1); });
    add(tr("Zoom in"), QKeySequence::ZoomIn, [=] { zoom(1.25); });
    add(tr("Zoom out"), QKeySequence::ZoomOut, [=] { zoom(0.8); });
    bar->addSeparator();
    m_stackAction = bar->addAction(tr("Stack"));
    m_stackAction->setCheckable(true);
    m_stackAction->setShortcut(Qt::Key_F6);
    m_stackAction->setToolTip(tr("Show the images above each other, for wide pictures (F6)"));
    connect(m_stackAction, &QAction::toggled, this, [this](bool stacked) {
        m_splitter->setOrientation(stacked ? Qt::Vertical : Qt::Horizontal);
        m_splitter->setSizes({ 1000, 1000 });       // equal halves
    });
    bar->addSeparator();
    m_leftDock->toggleViewAction()->setShortcut(Qt::Key_F7);
    m_convertDock->toggleViewAction()->setShortcut(Qt::Key_F8);
    m_statsDock->toggleViewAction()->setShortcut(Qt::Key_F9);
    bar->addAction(m_leftDock->toggleViewAction());
    bar->addAction(m_convertDock->toggleViewAction());
    bar->addAction(m_statsDock->toggleViewAction());

    auto* spacer = new QWidget;                     // pushes About to the right edge
    spacer->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    bar->addWidget(spacer);
    m_themeAction = add(QString(), {}, [] {
        QStyleHints* hints = QGuiApplication::styleHints();
        const bool dark = hints->colorScheme() == Qt::ColorScheme::Dark;
        hints->setColorScheme(dark ? Qt::ColorScheme::Light : Qt::ColorScheme::Dark);
        QSettings().setValue("theme", dark ? "light" : "dark");
    });
    m_themeAction->setObjectName(QStringLiteral("theme"));
    connect(QGuiApplication::styleHints(), &QStyleHints::colorSchemeChanged, this, &MainWindow::updateThemeButton);
    updateThemeButton();
    QAction* about = add(tr("About"), QKeySequence(Qt::Key_F1), [this] { AboutDialog(this).exec(); });
    about->setObjectName(QStringLiteral("about"));
    about->setIcon(style()->standardIcon(QStyle::SP_MessageBoxInformation));
}

void MainWindow::updateThemeButton()        // names the theme that a click switches to
{
    const bool dark = QGuiApplication::styleHints()->colorScheme() == Qt::ColorScheme::Dark;
    m_themeAction->setText(dark ? QStringLiteral("\u2600 ") + tr("Light") : QStringLiteral("\u263E ") + tr("Dark"));
    m_themeAction->setToolTip(dark ? tr("Switch to the light theme") : tr("Switch to the dark theme"));
}

void MainWindow::openPath(const QString& path)
{
    const QFileInfo info(path);
    if (info.isDir()) {
        m_folders->setFolder(info.absoluteFilePath());
    } else {
        m_folders->selectFile(info.absoluteFilePath());
        loadFile(info.absoluteFilePath());
    }
}

void MainWindow::setStacked(bool stacked) { m_stackAction->setChecked(stacked); }

void MainWindow::setViewMode(int side, DiffMode mode)
{
    m_modes[side]->setCurrentIndex(m_modes[side]->findData(int(mode)));
}

void MainWindow::loadFile(const QString& path)
{
    m_path = path;
    m_reload = true;
    m_autoQuality = false;
    schedule(0);
}

// ---- Background work: one job at a time; changes made meanwhile start another afterwards --------

void MainWindow::schedule(int delay)
{
    m_saveAction->setEnabled(false);        // until the shown result matches the settings again
    if (!m_path.isEmpty())
        m_timer.start(delay);
}

void MainWindow::start()
{
    if (m_running)
        return;                             // finished() notices that something changed
    Pipeline job = m_result;
    const bool reload = m_reload || job.path != m_path;
    const ConvertOptions options = m_convert->options();
    const bool reencode = !(options == job.options);
    job.path = m_path;
    job.options = options;
    job.autoQuality = m_autoQuality;
    job.diff = m_stats->settings();
    for (int i = 0; i < 2; i++)
        job.modes[i] = DiffMode(m_modes[i]->currentData().toInt());
    m_reload = false;
    m_autoQuality = false;
    m_running = true;
    m_convert->setAutoBusy(job.autoQuality);
    m_infoLabel->setText(job.autoQuality ? tr("Searching for the best quality...") : tr("Working..."));
    m_watcher.setFuture(QtConcurrent::run([job, reload, reencode]() mutable {
        job.run(reload, reencode);
        return job;
    }));
}

void MainWindow::finished()
{
    m_running = false;
    m_convert->setAutoBusy(false);
    Pipeline result = m_watcher.result();
    if (result.path != m_path || m_reload) {        // another image was selected meanwhile
        start();
        return;
    }
    if (result.autoQuality && !result.autoFailed) {
        ConvertOptions now = m_convert->options();
        now.quality = result.options.quality;
        if (now == result.options)                  // otherwise the user changed something else
            m_convert->setQuality(result.options.quality);
    }
    m_result = std::move(result);

    bool current = m_result.options == m_convert->options() && m_result.diff == m_stats->settings() && !m_autoQuality;
    for (int i = 0; i < 2; i++)
        current &= int(m_result.modes[i]) == m_modes[i]->currentData().toInt();
    showResult();
    if (!current) {
        m_saveAction->setEnabled(false);
        if (!m_timer.isActive())
            m_timer.start(0);
    } else if (!m_timer.isActive()) {
        emit updated();
    } else {
        m_saveAction->setEnabled(false);
    }
}

void MainWindow::showResult()
{
    const Pipeline& r = m_result;
    const QImage& original = r.source.image;
    const QString name = QFileInfo(r.path).fileName();
    m_sync->setImageSize(original.size());

    m_views[0]->setMessage(r.path.isEmpty() ? tr("Select an image on the left, or drop one here") : r.source.error);
    m_views[1]->setMessage(r.encoded.error);
    m_views[0]->setImage(r.views[0].isNull() ? original : r.views[0]);
    m_views[1]->setImage(r.views[1].isNull() ? r.converted : r.views[1]);

    setWindowTitle(name.isEmpty() ? QStringLiteral("llimgshrink") : tr("%1 - llimgshrink").arg(name));
    m_titles[0]->setText(name.isEmpty() ? tr("Original") : tr("Original: %1").arg(name));
    QString converted = tr("Converted");
    if (r.encoded.ok()) {
        converted = tr("Converted: %1 %2-bit").arg(formatExtension(r.options.format).toUpper()).arg(r.options.depth);
        if (r.encoded.paletteSize) converted += tr(", %1 colors").arg(r.encoded.paletteSize);
        else if (r.options.format == Format::Jpg) converted += tr(", quality %1").arg(r.options.quality);
    }
    m_titles[1]->setText(converted);

    QString info;
    if (!original.isNull()) {
        info = tr("%1 x %2, %3-bit").arg(original.width()).arg(original.height()).arg(r.source.sourceDepth);
        if (r.source.animated) info += tr("  |  animated: only the first frame is used");
        if (r.encoded.ok())
            info += tr("  |  %1 -> %2").arg(locale().formattedDataSize(r.source.fileSize),
                                            locale().formattedDataSize(r.encoded.data.size()));
        if (r.autoFailed) info += tr("  |  smallfry could not score this image");
    } else if (!r.path.isEmpty()) {
        info = tr("Cannot open %1").arg(name);
    }
    m_infoLabel->setText(info);
    m_saveAction->setEnabled(r.encoded.ok());
    m_stats->show(r);
    updateZoom();
}

void MainWindow::showPixel(QPoint p)
{
    const auto text = [&](const QImage& image) {
        if (!image.rect().contains(p)) return QStringLiteral("-");
        const QRgb c = image.pixel(p);
        QString s = QStringLiteral("%1,%2,%3").arg(qRed(c)).arg(qGreen(c)).arg(qBlue(c));
        if (image.hasAlphaChannel()) s += QStringLiteral(",%1").arg(qAlpha(c));
        return s;
    };
    m_pixelLabel->setText(p.x() < 0 ? QString()
        : tr("(%1, %2)  original %3  converted %4").arg(p.x()).arg(p.y())
              .arg(text(m_result.source.image), text(m_result.converted)));
}

void MainWindow::updateZoom()
{
    m_zoomLabel->setText(m_result.source.image.isNull() ? QString()
        : tr("Zoom %1%").arg(m_sync->scale() * 100, 0, 'f', m_sync->scale() < 0.1 ? 1 : 0));
}

void MainWindow::save()
{
    if (!m_saveAction->isEnabled())
        return;
    // Keep these bytes: the result can change while the dialog is open.
    const QByteArray bytes = m_result.encoded.data;
    const QString extension = formatExtension(m_result.options.format);
    const QFileInfo source(m_result.path);
    const QDir folder(m_saveFolder.isEmpty() || !QDir(m_saveFolder).exists() ? source.absolutePath() : m_saveFolder);
    QString name = source.completeBaseName() + QLatin1Char('.') + extension;
    if (QFileInfo::exists(folder.filePath(name)))
        name = source.completeBaseName() + QStringLiteral("-shrunk.") + extension;

    QFileDialog dialog(this, tr("Save converted image"), folder.path(),
                       tr("%1 image (*.%2)").arg(extension.toUpper(), extension));
    dialog.setAcceptMode(QFileDialog::AcceptSave);
    dialog.setDefaultSuffix(extension);         // also asks before replacing a file
    dialog.selectFile(name);
    if (dialog.exec() != QDialog::Accepted)
        return;
    const QString path = dialog.selectedFiles().value(0);
    QSaveFile file(path);                       // the old file survives a failed write
    if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit()) {
        QMessageBox::warning(this, tr("Save"), tr("Could not save %1:\n%2")
            .arg(QDir::toNativeSeparators(path), file.errorString()));
        return;
    }
    m_saveFolder = QFileInfo(path).absolutePath();
    m_infoLabel->setText(tr("Saved %1").arg(QDir::toNativeSeparators(path)));
}

// ---- Window events -----------------------------------------------------------------------------

void MainWindow::closeEvent(QCloseEvent* event)
{
    QSettings settings;
    settings.setValue("geometry", saveGeometry());
    settings.setValue("state", saveState());
    settings.setValue("folder", m_folders->folder());
    settings.setValue("saveFolder", m_saveFolder);
    settings.setValue("stacked", m_stackAction->isChecked());
    const ConvertOptions o = m_convert->options();
    settings.beginGroup("convert");
    settings.setValue("format", int(o.format));
    settings.setValue("depth", o.depth);
    settings.setValue("quality", o.quality);
    settings.setValue("jpegType", int(o.jpegType));
    settings.setValue("subsampling", int(o.subsampling));
    settings.setValue("pngLevel", o.pngLevel);
    settings.setValue("pngFilter", int(o.pngFilter));
    settings.setValue("colors", o.colors);
    settings.setValue("dither", o.dither);
    settings.setValue("background", o.background.name());
    event->accept();
}

void MainWindow::dragEnterEvent(QDragEnterEvent* event)
{
    const QList<QUrl> urls = event->mimeData()->urls();
    if (!urls.isEmpty() && urls.first().isLocalFile())
        event->acceptProposedAction();
}

void MainWindow::dropEvent(QDropEvent* event) { openPath(event->mimeData()->urls().first().toLocalFile()); }
