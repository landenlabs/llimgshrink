// Copyright (c) 2026 Dennis Lang
// Drives the real window. Set LLIMGSHRINK_SHOTS to a folder to keep screenshots.
#include "ui/ConvertPanel.h"
#include "ui/FolderPanel.h"
#include "ui/ImageView.h"
#include "ui/MainWindow.h"

#include <QClipboard>
#include <QDockWidget>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMessageBox>
#include <QMovie>
#include <QPainter>
#include <QSettings>
#include <QSplitter>
#include <QStyleHints>
#include <QTemporaryDir>
#include <QToolButton>
#include <QTreeView>
#include <QtTest>
#include <functional>
#include <memory>

class TestUi : public QObject {
    Q_OBJECT
    QTemporaryDir m_dir;
    std::unique_ptr<MainWindow> m_window;

    void settle() { QTRY_VERIFY_WITH_TIMEOUT(!m_window->busy(), 20000); }
    QList<ImageView*> panels()      // original, converted
    {
        auto* splitter = qobject_cast<QSplitter*>(m_window->centralWidget());
        return { splitter->widget(0)->findChild<ImageView*>(), splitter->widget(1)->findChild<ImageView*>() };
    }
    void shot(const QString& name)
    {
        const QString folder = qEnvironmentVariable("LLIMGSHRINK_SHOTS");
        if (folder.isEmpty()) return;
        QTest::qWait(300);          // thumbnails
        QVERIFY(m_window->grab().save(folder + "/" + name + ".png"));
    }
    void configure(Format format, int depth)
    {
        ConvertOptions o = m_window->convertPanel()->options();
        o.format = format;
        o.depth = depth;
        m_window->convertPanel()->setOptions(o);
        emit m_window->convertPanel()->changed();
        settle();
    }

private slots:
    void initTestCase()
    {
        // Keep the user's own settings out of the test.
        QCoreApplication::setOrganizationName("LanDenLabs-test");
        QCoreApplication::setApplicationName("llimgshrink-test");
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, m_dir.path());

        QImage image(900, 600, QImage::Format_ARGB32);
        image.fill(Qt::transparent);
        QPainter p(&image);
        p.setRenderHint(QPainter::Antialiasing);
        QLinearGradient sky(0, 0, 0, 600);
        sky.setColorAt(0, QColor(30, 80, 170));
        sky.setColorAt(1, QColor(250, 190, 120));
        p.fillRect(0, 0, 900, 480, sky);
        p.setBrush(QColor(255, 220, 90));
        p.drawEllipse(620, 80, 140, 140);
        p.setFont(QFont("Arial", 60, QFont::Bold));
        p.setPen(Qt::white);
        p.drawText(60, 300, "Compress me");
        p.end();
        QVERIFY(image.save(m_dir.filePath("picture 1.png")));
        QVERIFY(image.mirrored().save(m_dir.filePath("picture 2.png")));
        QFile bad(m_dir.filePath("broken.png"));
        QVERIFY(bad.open(QIODevice::WriteOnly));
        bad.write("not an image");
        bad.close();

        m_window = std::make_unique<MainWindow>();
        m_window->show();
        shot("0-empty");
        m_window->openPath(m_dir.filePath("picture 1.png"));
        settle();
    }
    void convertsOnOpen()
    {
        QVERIFY(m_window->result().hasStats);
        QVERIFY(m_window->result().encoded.data.startsWith("\xff\xd8"));
        shot("1-jpg");
    }
    void switchesFormat()
    {
        configure(Format::Png, 8);
        QVERIFY(m_window->result().encoded.data.startsWith("\x89PNG"));
        shot("2-png8");
        configure(Format::Gif, 8);
        QVERIFY(m_window->result().encoded.data.startsWith("GIF89a"));
        configure(Format::Png, 32);
        QCOMPARE(m_window->result().stats.changed, 0);
    }
    void differenceViews()
    {
        configure(Format::Jpg, 24);
        m_window->setViewMode(0, DiffMode::Highlight);
        m_window->setViewMode(1, DiffMode::Heatmap);
        settle();
        QVERIFY(!m_window->result().views[0].isNull());
        QVERIFY(!m_window->result().views[1].isNull());
        shot("3-diff");
        m_window->setViewMode(0, DiffMode::None);
        m_window->setViewMode(1, DiffMode::None);
        settle();
        QVERIFY(m_window->result().views[0].isNull());
    }
    void autoQuality()
    {
        emit m_window->convertPanel()->autoQualityRequested();
        settle();
        const Pipeline& r = m_window->result();
        QVERIFY(!r.autoFailed);
        QCOMPARE(m_window->convertPanel()->options().quality, r.options.quality);
        QVERIFY(*r.stats.smallfry >= kSmallfryThreshold || r.options.quality == 100);
    }
    void rapidChangesEndOnTheLast()
    {
        for (int q = 20; q <= 60; q += 5) {
            m_window->convertPanel()->setQuality(q);
            emit m_window->convertPanel()->changed();
            QTest::qWait(20);
        }
        m_window->openPath(m_dir.filePath("picture 1.png"));
        m_window->openPath(m_dir.filePath("picture 2.png"));
        settle();
        QCOMPARE(m_window->result().options.quality, 60);
        QVERIFY(m_window->result().path.endsWith("picture 2.png"));
    }
    void badFile()
    {
        m_window->openPath(m_dir.filePath("broken.png"));
        settle();
        QVERIFY(!m_window->result().source.error.isEmpty());
        QVERIFY(!m_window->result().hasStats);
        m_window->openPath(m_dir.filePath("picture 1.png"));
        settle();
        QVERIFY(m_window->result().hasStats);
    }
    void treeShowsSelectedFolder()
    {
        FolderPanel panel;
        panel.resize(260, 700);
        panel.show();
        panel.setFolder(QFileInfo(QStringLiteral(__FILE__)).absolutePath());
        auto* tree = panel.findChild<QTreeView*>();
        QTest::qWait(1000);         // folders load in the background
        QCOMPARE(tree->currentIndex().data().toString(), QStringLiteral("tests"));
        QVERIFY(tree->viewport()->rect().contains(tree->visualRect(tree->currentIndex()).center()));
        QVERIFY(tree->visualRect(tree->currentIndex()).isValid());
    }
    void stackedPanels()
    {
        const auto views = panels();
        const auto place = [&](int i) { return QRect(views[i]->mapTo(m_window.get(), QPoint()), views[i]->size()); };
        QVERIFY(place(0).right() < place(1).left());
        const int width = place(0).width();
        m_window->setStacked(true);
        QTest::qWait(100);
        QVERIFY(place(0).bottom() < place(1).top());
        QVERIFY(place(0).width() > width * 3 / 2);
        QVERIFY(std::abs(place(0).height() - place(1).height()) <= 2);
        shot("4-stacked");
    }
    void aboutDialog()
    {
        bool finished = false;
        QTimer::singleShot(200, this, [&] {
            QWidget* dialog = QApplication::activeModalWidget();
            if (!dialog) return;
            QMovie* movie = dialog->findChild<QLabel*>("logo")->movie();
            movie->setSpeed(400);
            // Plays to the last frame once, then stays there
            finished = QTest::qWaitFor([&] { return movie->state() == QMovie::Paused; }, 15000)
                && movie->frameCount() > 1 && movie->currentFrameNumber() == movie->frameCount() - 1;
            const QString folder = qEnvironmentVariable("LLIMGSHRINK_SHOTS");
            if (!folder.isEmpty()) dialog->grab().save(folder + "/5-about.png");
            dialog->close();
        });
        m_window->findChild<QAction*>("about")->trigger();      // returns when the dialog closes
        QVERIFY(finished);
        shot("6-toolbar");
    }
    void theme()
    {
        const auto brightness = [&] { return m_window->palette().color(QPalette::Window).lightness(); };
        QGuiApplication::styleHints()->setColorScheme(Qt::ColorScheme::Light);
        QTRY_VERIFY(brightness() > 128);
        QAction* action = m_window->findChild<QAction*>("theme");
        QVERIFY(action->text().contains("Dark"));
        action->trigger();
        QTRY_VERIFY(brightness() < 128);
        QVERIFY(action->text().contains("Light"));
        shot("7-dark");
        action->trigger();
        QTRY_VERIFY(brightness() > 128);
        action->trigger();                  // leave it dark for remembersSettings()
    }
    void compareMode()
    {
        auto* modeButton = m_window->findChild<QToolButton*>("modeButton");
        auto* modeCompress = m_window->findChild<QAction*>("modeCompress");
        auto* modeCompare = m_window->findChild<QAction*>("modeCompare");
        auto* open = m_window->findChild<QAction*>("open");
        auto* openLeft = m_window->findChild<QAction*>("openLeft");
        auto* openRight = m_window->findChild<QAction*>("openRight");
        auto* convertDock = m_window->findChild<QDockWidget*>("convert");
        QVERIFY(modeButton && modeCompress && modeCompare && open && openLeft && openRight && convertDock);

        QCOMPARE(m_window->mode(), AppMode::Compress);
        QCOMPARE(modeButton->text(), QStringLiteral("Compress"));
        QVERIFY(open->isVisible());
        QVERIFY(!openLeft->isVisible() && !openRight->isVisible());
        QVERIFY(!convertDock->isHidden());

        modeCompare->trigger();
        settle();
        QCOMPARE(m_window->mode(), AppMode::Compare);
        QCOMPARE(modeButton->text(), QStringLiteral("Compare"));
        QVERIFY(!open->isVisible());
        QVERIFY(openLeft->isVisible() && openRight->isVisible());
        QVERIFY(convertDock->isHidden());
        QVERIFY(!convertDock->toggleViewAction()->isVisible());

        m_window->openPath(m_dir.filePath("picture 1.png"));
        m_window->openRight(m_dir.filePath("picture 2.png"));
        settle();
        QVERIFY(m_window->result().hasStats);
        QVERIFY(m_window->result().stats.changed > 0);
        QVERIFY(!m_window->result().sizeMismatch);

        // Right panel still supports showing the difference instead of the 2nd image
        m_window->setViewMode(1, DiffMode::Heatmap);
        settle();
        QVERIFY(!m_window->result().views[1].isNull());
        shot("8-compare");

        // Comparing an image with itself reports zero changes
        m_window->openRight(m_dir.filePath("picture 1.png"));
        settle();
        QVERIFY(m_window->result().hasStats);
        QCOMPARE(m_window->result().stats.changed, 0);

        // Different sizes are handled without stats
        QImage smaller(200, 150, QImage::Format_RGB32);
        smaller.fill(Qt::red);
        const QString smallPath = m_dir.filePath("small.png");
        QVERIFY(smaller.save(smallPath));
        m_window->openRight(smallPath);
        settle();
        QVERIFY(m_window->result().sizeMismatch);
        QVERIFY(!m_window->result().hasStats);

        m_window->setViewMode(1, DiffMode::None);
        modeCompress->trigger();
        settle();
        QCOMPARE(m_window->mode(), AppMode::Compress);
        QCOMPARE(modeButton->text(), QStringLiteral("Compress"));
        QVERIFY(open->isVisible());
        QVERIFY(!openLeft->isVisible() && !openRight->isVisible());
        QVERIFY(!convertDock->isHidden());
        QVERIFY(convertDock->toggleViewAction()->isVisible());
        QVERIFY(m_window->result().encoded.ok());
    }
    void fileContextMenu()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        QImage img(64, 64, QImage::Format_RGB32);
        img.fill(Qt::blue);
        const QString fileA = dir.filePath("alpha.png");
        const QString fileB = dir.filePath("beta.png");
        QVERIFY(img.save(fileA));
        QVERIFY(img.save(fileB));

        m_window->openPath(fileA);
        settle();

        auto* panel = m_window->findChild<FolderPanel*>();
        auto* list = panel->findChild<QListWidget*>();
        QVERIFY(panel && list);
        QCOMPARE(list->count(), 2);

        const auto triggerMenuAction = [&](int row, const QString& actionName,
                                           const std::function<void()>& onDialog = {}) {
            QListWidgetItem* item = list->item(row);
            const QPoint pos = list->visualItemRect(item).center();
            bool sawMenu = false;
            bool sawAll = false;
            QTimer::singleShot(50, this, [&] {
                auto* menu = qobject_cast<QMenu*>(QApplication::activePopupWidget());
                if (!menu) return;
                sawMenu = true;
                sawAll = menu->findChild<QAction*>("openLocation")
                    && menu->findChild<QAction*>("copyPath")
                    && menu->findChild<QAction*>("rename")
                    && menu->findChild<QAction*>("delete");
                QAction* action = menu->findChild<QAction*>(actionName);
                menu->close();
                if (action) {
                    if (onDialog)
                        QTimer::singleShot(50, this, onDialog);
                    action->trigger();
                }
            });
            emit list->customContextMenuRequested(pos);
            QVERIFY(sawMenu);
            QVERIFY(sawAll);
        };

        // Right-clicking empty area opens no menu
        bool popupOpened = false;
        QTimer::singleShot(20, this, [&] { popupOpened = QApplication::activePopupWidget() != nullptr; });
        emit list->customContextMenuRequested(QPoint(5, list->viewport()->height() - 2));
        QTest::qWait(50);
        QVERIFY(!popupOpened);

        // Copy Path
        QGuiApplication::clipboard()->clear();
        triggerMenuAction(0, "copyPath");
        QCOMPARE(QGuiApplication::clipboard()->text(), QDir::toNativeSeparators(QFileInfo(fileA).absoluteFilePath()));

        // Rename (updates file on disk, list item, and MainWindow)
        const QString renamedA = dir.filePath("alpha-renamed.png");
        bool sawRenameDialog = false;
        QString selectedText;
        triggerMenuAction(0, "rename", [&] {
            auto* dialog = qobject_cast<QInputDialog*>(QApplication::activeModalWidget());
            if (!dialog) return;
            sawRenameDialog = true;
            if (auto* edit = dialog->findChild<QLineEdit*>()) {
                selectedText = edit->selectedText();
                dialog->setTextValue("alpha-renamed.png");
            }
            dialog->accept();
        });
        QVERIFY(sawRenameDialog);
        QCOMPARE(selectedText, QStringLiteral("alpha"));
        QVERIFY(!QFileInfo::exists(fileA));
        QVERIFY(QFileInfo::exists(renamedA));
        QCOMPARE(list->item(0)->data(Qt::UserRole).toString(), QFileInfo(renamedA).absoluteFilePath());
        QVERIFY(m_window->result().path.endsWith("alpha-renamed.png"));
        QVERIFY(m_window->windowTitle().contains("alpha-renamed.png"));

        // Delete cancelled keeps the file
        bool sawConfirm = false;
        triggerMenuAction(0, "delete", [&] {
            auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
            if (!box) return;
            sawConfirm = true;
            box->button(QMessageBox::No)->click();
        });
        QVERIFY(sawConfirm);
        QVERIFY(QFileInfo::exists(renamedA));
        QCOMPARE(list->count(), 2);

        // Delete confirmed removes the current file and selects the neighbor
        sawConfirm = false;
        triggerMenuAction(0, "delete", [&] {
            auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
            if (!box) return;
            sawConfirm = true;
            box->button(QMessageBox::Yes)->click();
        });
        QVERIFY(sawConfirm);
        settle();
        QVERIFY(!QFileInfo::exists(renamedA));
        QCOMPARE(list->count(), 1);
        QVERIFY(m_window->result().path.endsWith("beta.png"));

        // Deleting the last file clears the active image in MainWindow
        sawConfirm = false;
        triggerMenuAction(0, "delete", [&] {
            auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
            if (!box) return;
            sawConfirm = true;
            box->button(QMessageBox::Yes)->click();
        });
        QVERIFY(sawConfirm);
        QVERIFY(!QFileInfo::exists(fileB));
        QCOMPARE(list->count(), 0);
        QVERIFY(m_window->result().path.isEmpty());
        QVERIFY(m_window->result().source.image.isNull());

        // Restore a valid image for remembersSettings()
        m_window->openPath(m_dir.filePath("picture 1.png"));
        settle();
    }
    void remembersSettings()
    {
        configure(Format::Png, 8);
        m_window->close();
        QGuiApplication::styleHints()->setColorScheme(Qt::ColorScheme::Light);
        m_window = std::make_unique<MainWindow>();
        QCOMPARE(m_window->convertPanel()->options().format, Format::Png);
        QCOMPARE(m_window->convertPanel()->options().depth, 8);
        QCOMPARE(QGuiApplication::styleHints()->colorScheme(), Qt::ColorScheme::Dark);
        const auto views = panels();
        m_window->show();
        QTest::qWait(100);
        QVERIFY(views[0]->mapTo(m_window.get(), QPoint()).y() < views[1]->mapTo(m_window.get(), QPoint()).y());
        m_window.reset();
    }
};

QTEST_MAIN(TestUi)
#include "test_ui.moc"
