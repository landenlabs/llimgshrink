// Copyright (c) 2026 Dennis Lang
// Zoomable image display. Views that share a ViewSync zoom and pan together.
#pragma once
#include <QImage>
#include <QList>
#include <QPointF>
#include <QWidget>

class ImageView;

class ViewSync : public QObject {
    Q_OBJECT
public:
    using QObject::QObject;
    void add(ImageView* view) { m_views << view; }
    void setImageSize(const QSize& size);       // resets to "fit" when the size changes
    QSize imageSize() const { return m_size; }

    bool fit() const { return m_fit; }
    double scale() const;                       // device pixels per image pixel
    QPointF center() const { return m_center; } // image coordinates

    void setFit();
    void setScale(double scale);
    void zoomAt(double factor, const QPointF& imagePoint);
    void moveBy(const QPointF& imageDelta);
    void viewResized();

signals:
    void changed();

private:
    void clampCenter();
    QList<ImageView*> m_views;
    QSize m_size;
    QPointF m_center;
    double m_scale = 1;
    bool m_fit = true;
};

class ImageView : public QWidget {
    Q_OBJECT
public:
    explicit ImageView(ViewSync* sync, QWidget* parent = nullptr);
    void setImage(const QImage& image);
    void setMessage(const QString& message);    // shown when there is no image
    QSizeF deviceSize() const;
    QSize sizeHint() const override { return { 500, 500 }; }

signals:
    void hovered(QPoint pixel);                 // (-1, -1) when outside the image

protected:
    void paintEvent(QPaintEvent*) override;
    void resizeEvent(QResizeEvent*) override;
    void wheelEvent(QWheelEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;
    void mouseReleaseEvent(QMouseEvent*) override;
    void mouseDoubleClickEvent(QMouseEvent*) override;
    void leaveEvent(QEvent*) override;

private:
    double viewScale() const;                   // widget units per image pixel
    QPointF toImage(const QPointF& position) const;
    const QImage& levelFor(double scale);

    ViewSync* m_sync;
    QImage m_image;
    QList<QImage> m_levels;                     // successive half-size copies, made when needed
    QString m_message;
    QPointF m_dragStart;
    bool m_dragging = false;
};
