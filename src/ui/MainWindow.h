// Copyright (c) 2026 Dennis Lang

#pragma once
#include "core/Pipeline.h"
#include <QFutureWatcher>
#include <QMainWindow>
#include <QTimer>

class ConvertPanel;
class FolderPanel;
class ImageView;
class QComboBox;
class QLabel;
class QSplitter;
class QToolButton;
class StatsPanel;
class ViewSync;

class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    explicit MainWindow(QWidget* parent = nullptr);
    void openPath(const QString& path);         // a file or a folder
    void openRight(const QString& path);        // second image in Compare mode
    bool busy() const { return m_running || m_timer.isActive(); }
    const Pipeline& result() const { return m_result; }
    AppMode mode() const { return m_appMode; }
    void setMode(AppMode mode);
    void setStacked(bool stacked);              // image panels above each other
    void setViewMode(int side, DiffMode mode);  // 0 = left, 1 = right
    ConvertPanel* convertPanel() const { return m_convert; }

signals:
    void updated();                             // everything shown matches the current settings

protected:
    void closeEvent(QCloseEvent*) override;
    void dragEnterEvent(QDragEnterEvent*) override;
    void dropEvent(QDropEvent*) override;

private:
    void buildToolBar();
    QWidget* buildPane(int side, const QString& title);
    void applyModeUi();
    void loadFile(const QString& path);
    void onFileRenamed(const QString& oldPath, const QString& newPath);
    void onFileDeleted(const QString& path);
    void schedule(int delay);
    void start();
    void finished();
    void showResult();
    void showPixel(QPoint pixel);
    void updateZoom();
    void updateThemeButton();
    void save();

    ViewSync* m_sync;
    QSplitter* m_splitter;
    ImageView* m_views[2];
    QComboBox* m_modes[2];
    QLabel* m_titles[2];
    FolderPanel* m_folders;
    ConvertPanel* m_convert;
    StatsPanel* m_stats;
    QDockWidget *m_leftDock, *m_convertDock, *m_statsDock;
    QLabel *m_pixelLabel, *m_infoLabel, *m_zoomLabel;
    QToolButton* m_modeButton;
    QAction *m_compressModeAction, *m_compareModeAction;
    QAction *m_openAction, *m_openLeftAction, *m_openRightAction;
    QAction* m_saveAction;
    QAction* m_stackAction;
    QAction* m_themeAction;

    AppMode m_appMode = AppMode::Compress;
    bool m_convertWasVisible = true;
    QString m_path;                 // the selected left file; m_result may still be for an earlier one
    QString m_rightPath;            // the selected right file in Compare mode
    Pipeline m_result;
    QFutureWatcher<Pipeline> m_watcher;
    QTimer m_timer;
    bool m_running = false;
    bool m_reload = false;
    bool m_reloadRight = false;
    bool m_autoQuality = false;
    QString m_saveFolder;
};
