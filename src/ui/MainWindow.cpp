// Copyright (c) 2026 Dennis Lang

#include "MainWindow.h"
#include "AboutDialog.h"
#include "ConvertPanel.h"
#include "FolderPanel.h"
#include "ImageView.h"
#include "StatsPanel.h"

#include <QActionGroup>
#include <QCloseEvent>
#include <QComboBox>
#include <QDir>
#include <QDockWidget>
#include <QFileDialog>
#include <QGuiApplication>
#include <QLabel>
#include <QMenu>
#include <QMessageBox>
#include <QMimeData>
#include <QSaveFile>
#include <QScrollArea>
#include <QSettings>
#include <QSignalBlocker>
#include <QSplitter>
#include <QStatusBar>
#include <QStyle>
#include <QStyleHints>
#include <QToolBar>
#include <QToolButton>
#include <QVBoxLayout>
#include <QtConcurrentRun>

namespace {

bool samePath(const QString& a, const QString& b)
{
    if (a.isEmpty() || b.isEmpty())
        return false;
    return QString::compare(QDir::cleanPath(QFileInfo(a).absoluteFilePath()),
                            QDir::cleanPath(QFileInfo(b).absoluteFilePath()),
#ifdef Q_OS_WIN
                            Qt::CaseInsensitive
#else
                            Qt::CaseSensitive
#endif
                            ) == 0;
}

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
    connect(m_folders, &FolderPanel::fileRenamed, this, &MainWindow::onFileRenamed);
    connect(m_folders, &FolderPanel::fileDeleted, this, &MainWindow::onFileDeleted);
    connect(m_convert, &ConvertPanel::changed, this, [this] {
        if (m_appMode == AppMode::Compress)
            schedule(150);
    });
    connect(m_convert, &ConvertPanel::autoQualityRequested, this, [this] {
        if (m_appMode != AppMode::Compress || m_path.isEmpty()) return;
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
    const int savedMode = settings.value("mode", int(AppMode::Compress)).toInt();
    m_appMode = savedMode == int(AppMode::Compare) ? AppMode::Compare : AppMode::Compress;
    m_convertWasVisible = m_appMode == AppMode::Compress
        ? !m_convertDock->isHidden()
        : settings.value("convertVisible", true).toBool();
    m_result.mode = m_appMode;
    applyModeUi();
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

    m_modeButton = new QToolButton;
    m_modeButton->setObjectName(QStringLiteral("modeButton"));
    m_modeButton->setPopupMode(QToolButton::InstantPopup);
    m_modeButton->setToolButtonStyle(Qt::ToolButtonTextOnly);
    m_modeButton->setAutoRaise(true);
    m_modeButton->setToolTip(tr("Switch between compressing one image and comparing two images"));
    auto* modeMenu = new QMenu(m_modeButton);
    auto* modeGroup = new QActionGroup(modeMenu);
    m_compressModeAction = modeMenu->addAction(tr("Compress"));
    m_compressModeAction->setObjectName(QStringLiteral("modeCompress"));
    m_compressModeAction->setCheckable(true);
    modeGroup->addAction(m_compressModeAction);
    m_compareModeAction = modeMenu->addAction(tr("Compare"));
    m_compareModeAction->setObjectName(QStringLiteral("modeCompare"));
    m_compareModeAction->setCheckable(true);
    modeGroup->addAction(m_compareModeAction);
    m_modeButton->setMenu(modeMenu);
    connect(m_compressModeAction, &QAction::triggered, this, [this] { setMode(AppMode::Compress); });
    connect(m_compareModeAction, &QAction::triggered, this, [this] { setMode(AppMode::Compare); });
    bar->addWidget(m_modeButton);
    bar->addSeparator();

    const auto chooseImage = [this](const QString& title, const QString& startDir) {
        return QFileDialog::getOpenFileName(this, title, startDir,
            tr("Images (%1)").arg(FolderPanel::nameFilters().join(QLatin1Char(' '))));
    };
    m_openAction = add(tr("Open"), QKeySequence::Open, [=] {
        const QString path = chooseImage(tr("Open image"), m_folders->folder());
        if (!path.isEmpty()) openPath(path);
    });
    m_openAction->setObjectName(QStringLiteral("open"));
    m_openAction->setIcon(style()->standardIcon(QStyle::SP_DialogOpenButton));
    m_openLeftAction = add(tr("Open Left"), {}, [=] {
        const QString path = chooseImage(tr("Open left image"), m_folders->folder());
        if (!path.isEmpty()) openPath(path);
    });
    m_openLeftAction->setObjectName(QStringLiteral("openLeft"));
    m_openLeftAction->setIcon(style()->standardIcon(QStyle::SP_DialogOpenButton));
    m_openRightAction = add(tr("Open Right"), {}, [=] {
        const QString startDir = m_rightPath.isEmpty() ? m_folders->folder() : QFileInfo(m_rightPath).absolutePath();
        const QString path = chooseImage(tr("Open right image"), startDir);
        if (!path.isEmpty()) openRight(path);
    });
    m_openRightAction->setObjectName(QStringLiteral("openRight"));
    m_openRightAction->setIcon(style()->standardIcon(QStyle::SP_DialogOpenButton));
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

void MainWindow::openRight(const QString& path)
{
    const QFileInfo info(path);
    if (!info.isFile())
        return;
    m_rightPath = info.absoluteFilePath();
    m_reloadRight = true;
    schedule(0);
}

void MainWindow::applyModeUi()
{
    const bool compare = m_appMode == AppMode::Compare;
    const QSignalBlocker blockCompress(m_compressModeAction);
    const QSignalBlocker blockCompare(m_compareModeAction);
    m_compressModeAction->setChecked(!compare);
    m_compareModeAction->setChecked(compare);
    m_modeButton->setText(compare ? tr("Compare") : tr("Compress"));

    const auto setShortcut = [](QAction* action, const QKeySequence& key) {
        action->setShortcut(key);
        action->setToolTip(key.isEmpty() ? action->text()
            : QStringLiteral("%1 (%2)").arg(action->text(), key.toString(QKeySequence::NativeText)));
    };
    m_openAction->setVisible(!compare);
    m_openAction->setEnabled(!compare);
    setShortcut(m_openAction, compare ? QKeySequence() : QKeySequence(QKeySequence::Open));

    m_openLeftAction->setVisible(compare);
    m_openLeftAction->setEnabled(compare);
    setShortcut(m_openLeftAction, compare ? QKeySequence(QKeySequence::Open) : QKeySequence());

    m_openRightAction->setVisible(compare);
    m_openRightAction->setEnabled(compare);
    setShortcut(m_openRightAction, compare ? QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_O) : QKeySequence());

    m_saveAction->setVisible(!compare);
    m_saveAction->setEnabled(!compare && m_result.mode == AppMode::Compress && m_result.encoded.ok());

    QAction* toggleConvert = m_convertDock->toggleViewAction();
    toggleConvert->setVisible(!compare);
    toggleConvert->setEnabled(!compare);
    if (compare)
        m_convertDock->hide();
    else
        m_convertDock->setVisible(m_convertWasVisible);

    m_modes[0]->setItemText(0, compare ? tr("Left image") : tr("Original image"));
    m_modes[1]->setItemText(0, compare ? tr("Right image") : tr("Converted image"));
}

void MainWindow::setMode(AppMode mode)
{
    if (m_appMode == mode)
        return;
    const bool compare = mode == AppMode::Compare;
    if (compare)
        m_convertWasVisible = !m_convertDock->isHidden();
    m_appMode = mode;
    applyModeUi();

    if (compare)
        m_reloadRight = true;
    else
        m_autoQuality = false;

    if (m_path.isEmpty() && (!compare || m_rightPath.isEmpty())) {
        m_result.mode = m_appMode;
        m_result.hasStats = false;
        m_result.sizeMismatch = false;
        m_result.encoded = {};
        m_result.converted = {};
        m_result.views[0] = m_result.views[1] = QImage();
        showResult();
    } else {
        schedule(0);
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

void MainWindow::onFileRenamed(const QString& oldPath, const QString& newPath)
{
    bool changed = false;
    if (samePath(m_path, oldPath)) {
        m_path = newPath;
        if (!m_running && samePath(m_result.path, oldPath)) {
            m_result.path = newPath;
            changed = true;
        } else {
            m_reload = true;
            schedule(0);
        }
    }
    if (samePath(m_rightPath, oldPath)) {
        m_rightPath = newPath;
        if (!m_running && samePath(m_result.rightPath, oldPath)) {
            m_result.rightPath = newPath;
            changed = true;
        } else if (m_appMode == AppMode::Compare) {
            m_reloadRight = true;
            schedule(0);
        }
    }
    if (changed)
        showResult();
}

void MainWindow::onFileDeleted(const QString& path)
{
    const bool leftHit = samePath(m_path, path);
    const bool rightHit = samePath(m_rightPath, path);
    if (!leftHit && !rightHit)
        return;

    if (leftHit) {
        m_path.clear();
        m_reload = false;
        m_autoQuality = false;
        m_result.path.clear();
        m_result.source = {};
        if (m_appMode == AppMode::Compress) {
            m_result.encoded = {};
            m_result.converted = {};
            m_result.hasStats = false;
            m_result.sizeMismatch = false;
            m_result.autoFailed = false;
            m_result.views[0] = m_result.views[1] = QImage();
        }
    }
    if (rightHit) {
        m_rightPath.clear();
        m_reloadRight = false;
        m_result.rightPath.clear();
        m_result.rightSource = {};
        if (m_appMode == AppMode::Compare) {
            m_result.converted = {};
            m_result.hasStats = false;
            m_result.sizeMismatch = false;
            m_result.views[0] = m_result.views[1] = QImage();
        }
    }
    if (m_appMode == AppMode::Compare && leftHit) {
        m_result.hasStats = false;
        m_result.sizeMismatch = false;
        m_result.views[0] = m_result.views[1] = QImage();
    }
    if (m_path.isEmpty() && (m_appMode == AppMode::Compress || m_rightPath.isEmpty()))
        m_timer.stop();
    showResult();
}

// ---- Background work: one job at a time; changes made meanwhile start another afterwards --------

void MainWindow::schedule(int delay)
{
    m_saveAction->setEnabled(false);        // until the shown result matches the settings again
    if (!m_path.isEmpty() || (m_appMode == AppMode::Compare && !m_rightPath.isEmpty()))
        m_timer.start(delay);
}

void MainWindow::start()
{
    if (m_running)
        return;                             // finished() notices that something changed
    if (m_path.isEmpty() && (m_appMode == AppMode::Compress || m_rightPath.isEmpty()))
        return;
    Pipeline job = m_result;
    const bool modeChanged = job.mode != m_appMode;
    const bool reload = m_reload || job.path != m_path;
    const bool reloadRight = m_appMode == AppMode::Compare && (m_reloadRight || job.rightPath != m_rightPath || modeChanged);
    const ConvertOptions options = m_convert->options();
    const bool reencode = m_appMode == AppMode::Compress && (modeChanged || !(options == job.options));
    job.mode = m_appMode;
    job.path = m_path;
    job.rightPath = m_rightPath;
    job.options = options;
    job.autoQuality = m_appMode == AppMode::Compress && m_autoQuality;
    job.diff = m_stats->settings();
    for (int i = 0; i < 2; i++)
        job.modes[i] = DiffMode(m_modes[i]->currentData().toInt());
    m_reload = false;
    m_reloadRight = false;
    m_autoQuality = false;
    m_running = true;
    m_convert->setAutoBusy(job.autoQuality);
    m_infoLabel->setText(job.autoQuality ? tr("Searching for the best quality...") : tr("Working..."));
    m_watcher.setFuture(QtConcurrent::run([job, reload, reencode, reloadRight]() mutable {
        job.run(reload, reencode, reloadRight);
        return job;
    }));
}

void MainWindow::finished()
{
    m_running = false;
    m_convert->setAutoBusy(false);
    Pipeline result = m_watcher.result();
    if (result.mode != m_appMode || result.path != m_path || m_reload
        || (m_appMode == AppMode::Compare && (result.rightPath != m_rightPath || m_reloadRight))) {
        if (!m_path.isEmpty() || (m_appMode == AppMode::Compare && !m_rightPath.isEmpty()))
            start();                        // settings or images changed meanwhile
        else
            showResult();
        return;
    }
    if (result.autoQuality && !result.autoFailed) {
        ConvertOptions now = m_convert->options();
        now.quality = result.options.quality;
        if (now == result.options)                  // otherwise the user changed something else
            m_convert->setQuality(result.options.quality);
    }
    m_result = std::move(result);

    bool current = m_result.mode == m_appMode && m_result.diff == m_stats->settings();
    if (m_appMode == AppMode::Compress)
        current &= m_result.options == m_convert->options() && !m_autoQuality;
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
    const bool compare = r.mode == AppMode::Compare;
    const QImage& original = r.source.image;
    const QString name = QFileInfo(r.path).fileName();
    const QString rightName = QFileInfo(r.rightPath).fileName();
    const QSize syncSize = compare ? original.size().expandedTo(r.rightSource.image.size()) : original.size();
    m_sync->setImageSize(syncSize);

    m_views[0]->setMessage(r.path.isEmpty()
        ? (compare ? tr("Click Open Left, select an image on the left, or drop one here")
                   : tr("Select an image on the left, or drop one here"))
        : r.source.error);
    m_views[1]->setMessage(compare
        ? (r.rightPath.isEmpty() ? tr("Click Open Right to choose a second image") : r.rightSource.error)
        : r.encoded.error);
    m_views[0]->setImage(r.views[0].isNull() ? original : r.views[0]);
    m_views[1]->setImage(r.views[1].isNull() ? r.converted : r.views[1]);

    if (compare) {
        if (name.isEmpty() && rightName.isEmpty())
            setWindowTitle(QStringLiteral("llimgshrink"));
        else if (!name.isEmpty() && !rightName.isEmpty())
            setWindowTitle(tr("%1 vs %2 - llimgshrink").arg(name, rightName));
        else
            setWindowTitle(tr("%1 - llimgshrink").arg(name.isEmpty() ? rightName : name));
        m_titles[0]->setText(name.isEmpty() ? tr("Left") : tr("Left: %1").arg(name));
        m_titles[1]->setText(rightName.isEmpty() ? tr("Right") : tr("Right: %1").arg(rightName));
    } else {
        setWindowTitle(name.isEmpty() ? QStringLiteral("llimgshrink") : tr("%1 - llimgshrink").arg(name));
        m_titles[0]->setText(name.isEmpty() ? tr("Original") : tr("Original: %1").arg(name));
        QString converted = tr("Converted");
        if (r.encoded.ok()) {
            converted = tr("Converted: %1 %2-bit").arg(formatExtension(r.options.format).toUpper()).arg(r.options.depth);
            if (r.encoded.paletteSize) converted += tr(", %1 colors").arg(r.encoded.paletteSize);
            else if (r.options.format == Format::Jpg) converted += tr(", quality %1").arg(r.options.quality);
        }
        m_titles[1]->setText(converted);
    }

    QString info;
    if (compare) {
        if (!original.isNull() && !r.rightSource.image.isNull()) {
            if (r.sizeMismatch) {
                info = tr("Different sizes: %1 x %2 vs %3 x %4")
                           .arg(original.width()).arg(original.height())
                           .arg(r.rightSource.image.width()).arg(r.rightSource.image.height());
            } else {
                info = tr("%1 x %2  |  %3 vs %4")
                           .arg(original.width()).arg(original.height())
                           .arg(locale().formattedDataSize(r.source.fileSize),
                                locale().formattedDataSize(r.rightSource.fileSize));
            }
        } else if (!original.isNull()) {
            info = tr("%1 x %2, %3-bit").arg(original.width()).arg(original.height()).arg(r.source.sourceDepth);
            if (r.source.animated) info += tr("  |  animated: only the first frame is used");
            info += r.rightPath.isEmpty() ? tr("  |  open a right image to compare")
                                          : tr("  |  cannot open %1").arg(rightName);
        } else if (!r.rightSource.image.isNull()) {
            info = tr("%1 x %2, %3-bit")
                       .arg(r.rightSource.image.width()).arg(r.rightSource.image.height())
                       .arg(r.rightSource.sourceDepth);
            if (r.rightSource.animated) info += tr("  |  animated: only the first frame is used");
            info += r.path.isEmpty() ? tr("  |  open a left image to compare")
                                     : tr("  |  cannot open %1").arg(name);
        } else if (!r.path.isEmpty() || !r.rightPath.isEmpty()) {
            info = tr("Cannot open %1").arg(!r.path.isEmpty() ? name : rightName);
        }
    } else if (!original.isNull()) {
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
    m_saveAction->setEnabled(!compare && r.encoded.ok());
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
    const bool compare = m_result.mode == AppMode::Compare;
    m_pixelLabel->setText(p.x() < 0 ? QString()
        : (compare ? tr("(%1, %2)  left %3  right %4") : tr("(%1, %2)  original %3  converted %4"))
              .arg(p.x()).arg(p.y())
              .arg(text(m_result.source.image), text(m_result.converted)));
}

void MainWindow::updateZoom()
{
    const bool hasImage = !m_result.source.image.isNull()
        || (m_result.mode == AppMode::Compare && !m_result.rightSource.image.isNull());
    m_zoomLabel->setText(!hasImage ? QString()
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
    settings.setValue("mode", int(m_appMode));
    settings.setValue("convertVisible", m_appMode == AppMode::Compress ? !m_convertDock->isHidden() : m_convertWasVisible);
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

void MainWindow::dropEvent(QDropEvent* event)
{
    const QList<QUrl> urls = event->mimeData()->urls();
    openPath(urls.first().toLocalFile());
    if (m_appMode == AppMode::Compare && urls.size() > 1 && urls.at(1).isLocalFile())
        openRight(urls.at(1).toLocalFile());
}
