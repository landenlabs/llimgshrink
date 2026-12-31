// Copyright (c) 2026 Dennis Lang
// Left panel: folder tree on top, images of the selected folder below.
#pragma once
#include <QDeadlineTimer>
#include <QThreadPool>
#include <QTimer>
#include <QWidget>
#include <atomic>

class QFileSystemModel;
class QListWidget;
class QTreeView;

class FolderPanel : public QWidget {
    Q_OBJECT
public:
    explicit FolderPanel(QWidget* parent = nullptr);
    ~FolderPanel() override;
    void setFolder(const QString& folder);
    QString folder() const { return m_folder; }
    void selectFile(const QString& path);       // also switches to its folder; emits nothing
    void step(int delta);                       // next / previous image

    static QStringList nameFilters();           // *.png, *.jpg, ...

signals:
    void imageSelected(const QString& path);

private:
    void listFolder(const QString& folder);
    void setThumbnail(int generation, int row, const QImage& image);

    QFileSystemModel* m_model;
    QTreeView* m_tree;
    QListWidget* m_list;
    QString m_folder;
    QTimer m_reveal;                // scrolls the tree to the selected folder
    QDeadlineTimer m_revealUntil;   // expired: leave the tree alone
    QThreadPool m_pool;
    std::atomic_int m_generation = 0;
};
