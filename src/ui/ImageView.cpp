// Copyright (c) 2026 Dennis Lang

#include "ImageView.h"

#include <QMouseEvent>
#include <QPainter>
#include <QWheelEvent>
#include <algorithm>
#include <cmath>

// ---- ViewSync ----------------------------------------------------------------------------------

void ViewSync::setImageSize(const QSize& size)
{
    if (size == m_size)
        return;
    m_size = size;
    m_fit = true;
    m_center = QPointF(size.width() / 2.0, size.height() / 2.0);
    emit changed();
}

double ViewSync::scale() const
{
    if (!m_fit || m_size.isEmpty())
        return m_scale;
    double scale = 1;                           // never enlarge small images to fit
    for (const ImageView* view : m_views) {
        const QSizeF area = view->deviceSize();
        scale = std::min({ scale, area.width() / m_size.width(), area.height() / m_size.height() });
    }
    return std::max(scale, 0.001);
}

void ViewSync::setFit()
{
    m_fit = true;
    m_center = QPointF(m_size.width() / 2.0, m_size.height() / 2.0);
    emit changed();
}

void ViewSync::setScale(double scale)
{
    m_fit = false;
    m_scale = std::clamp(scale, 0.01, 64.0);
    clampCenter();
    emit changed();
}

void ViewSync::zoomAt(double factor, const QPointF& point)
{
    const double before = scale();
    const double after = std::clamp(before * factor, 0.01, 64.0);
    m_fit = false;
    m_scale = after;
    m_center = point + (m_center - point) * (before / after);
    clampCenter();
    emit changed();
}

void ViewSync::moveBy(const QPointF& delta)
{
    m_center += delta;
    clampCenter();
    emit changed();
}

void ViewSync::viewResized()
{
    if (m_fit)
        emit changed();
}

void ViewSync::clampCenter()
{
    m_center.setX(std::clamp(m_center.x(), 0.0, double(m_size.width())));
    m_center.setY(std::clamp(m_center.y(), 0.0, double(m_size.height())));
}

// ---- ImageView ---------------------------------------------------------------------------------

ImageView::ImageView(ViewSync* sync, QWidget* parent) : QWidget(parent), m_sync(sync)
{
    setMouseTracking(true);
    setMinimumSize(120, 120);
    setCursor(Qt::OpenHandCursor);
    sync->add(this);
    connect(sync, &ViewSync::changed, this, qOverload<>(&QWidget::update));
}

void ImageView::setImage(const QImage& image)
{
    m_image = image;
    m_levels.clear();
    update();
}

void ImageView::setMessage(const QString& message)
{
    m_message = message;
    update();
}

QSizeF ImageView::deviceSize() const { return QSizeF(size()) * devicePixelRatioF(); }
double ImageView::viewScale() const { return m_sync->scale() / devicePixelRatioF(); }

QPointF ImageView::toImage(const QPointF& position) const
{
    return m_sync->center() + (position - QPointF(width() / 2.0, height() / 2.0)) / viewScale();
}

// Bilinear scaling below 50% skips pixels, so start from a suitably reduced copy.
const QImage& ImageView::levelFor(double scale)
{
    const QImage* level = &m_image;
    for (int i = 0; scale <= 0.5 && std::min(level->width(), level->height()) > 1; i++, scale *= 2) {
        if (i == m_levels.size())
            m_levels << level->scaled((level->width() + 1) / 2, (level->height() + 1) / 2,
                                      Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
        level = &m_levels[i];
    }
    return *level;
}

void ImageView::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    painter.fillRect(rect(), QColor(48, 48, 48));
    if (m_image.isNull()) {
        painter.setPen(QColor(190, 190, 190));
        painter.drawText(rect().adjusted(12, 12, -12, -12), Qt::AlignCenter | Qt::TextWordWrap, m_message);
        return;
    }

    const double ratio = devicePixelRatioF(), scale = viewScale();
    QPointF origin = QPointF(width() / 2.0, height() / 2.0) - m_sync->center() * scale;
    // Align to device pixels so that 100% is pixel exact.
    origin = QPointF(std::round(origin.x() * ratio) / ratio, std::round(origin.y() * ratio) / ratio);
    const QRectF target(origin, QSizeF(m_image.size()) * scale);
    const QRectF visible = target.intersected(QRectF(rect()));
    if (visible.isEmpty())
        return;

    if (m_image.hasAlphaChannel()) {
        static const QPixmap checker = [] {
            QPixmap pixmap(16, 16);
            pixmap.fill(QColor(255, 255, 255));
            QPainter p(&pixmap);
            p.fillRect(0, 0, 8, 8, QColor(204, 204, 204));
            p.fillRect(8, 8, 8, 8, QColor(204, 204, 204));
            return pixmap;
        }();
        painter.drawTiledPixmap(visible, checker);
    }
    const QImage& source = levelFor(m_sync->scale());
    painter.setRenderHint(QPainter::SmoothPixmapTransform, m_sync->scale() < 1);
    painter.setClipRect(visible);
    painter.drawImage(target, source, QRectF(source.rect()));
}

void ImageView::resizeEvent(QResizeEvent*) { m_sync->viewResized(); }

void ImageView::wheelEvent(QWheelEvent* event)
{
    if (!m_image.isNull() && event->angleDelta().y())
        m_sync->zoomAt(std::pow(1.25, event->angleDelta().y() / 120.0), toImage(event->position()));
    event->accept();
}

void ImageView::mousePressEvent(QMouseEvent* event)
{
    if (event->button() != Qt::LeftButton && event->button() != Qt::MiddleButton)
        return;
    m_dragging = true;
    m_dragStart = event->position();
    setCursor(Qt::ClosedHandCursor);
}

void ImageView::mouseMoveEvent(QMouseEvent* event)
{
    if (m_dragging) {
        m_sync->moveBy((m_dragStart - event->position()) / viewScale());
        m_dragStart = event->position();
    }
    const QPointF p = toImage(event->position());
    const QPoint pixel(int(std::floor(p.x())), int(std::floor(p.y())));
    emit hovered(m_image.rect().contains(pixel) ? pixel : QPoint(-1, -1));
}

void ImageView::mouseReleaseEvent(QMouseEvent*)
{
    m_dragging = false;
    setCursor(Qt::OpenHandCursor);
}

void ImageView::mouseDoubleClickEvent(QMouseEvent* event)
{
    if (m_image.isNull())
        return;
    if (m_sync->fit()) {
        const QPointF point = toImage(event->position());
        m_sync->zoomAt(1.0 / m_sync->scale(), point);
    } else {
        m_sync->setFit();
    }
}

void ImageView::leaveEvent(QEvent*) { emit hovered(QPoint(-1, -1)); }
