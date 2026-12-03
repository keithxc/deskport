#include "canvastransitioncover.h"

#include <QColor>
#include <QExposeEvent>
#include <QFontMetricsF>
#include <QGuiApplication>
#include <QMouseEvent>
#include <QPainter>
#include <QRegion>
#include <QTimer>
#include <utility>

CanvasTransitionCover::CanvasTransitionCover(QWindow* parent, std::function<void()> exposed, std::function<void()> cancel)
    : QWindow(parent), m_Store(this), m_Exposed(std::move(exposed)), m_Cancel(std::move(cancel)) {
    setObjectName("canvasTransitionCover");
    setFlags(Qt::FramelessWindowHint | Qt::WindowDoesNotAcceptFocus);
    setSurfaceType(QSurface::RasterSurface);
}

bool CanvasTransitionCover::prepare(const QRect& geometry, const QImage& image, const QString& label, const QString& cancelLabel) {
    if (geometry != this->geometry()) { setGeometry(geometry); m_Painted = false; }
    if (image.cacheKey() != m_Image.cacheKey()) { m_Image = image; m_Painted = false; }
    if (m_Label != label || m_CancelLabel != cancelLabel) {
        m_Label = label; m_CancelLabel = cancelLabel; m_Painted = false;
    }
    if (!isVisible()) { m_Painted = false; show(); }
    if (isExposed() && !m_Painted) paint();
    return m_Painted;
}

void CanvasTransitionCover::dismiss() {
    if (isVisible()) hide();
    m_Painted = false;
    m_Pressed = false;
}

void CanvasTransitionCover::mousePressEvent(QMouseEvent* event) {
    m_Pressed = event->button() == Qt::LeftButton && cancelRect().contains(event->position());
    event->accept();
}

void CanvasTransitionCover::mouseReleaseEvent(QMouseEvent* event) {
    const bool cancel = m_Pressed && event->button() == Qt::LeftButton && cancelRect().contains(event->position());
    m_Pressed = false;
    event->accept();
    if (cancel && m_Cancel) m_Cancel();
}

void CanvasTransitionCover::exposeEvent(QExposeEvent*) {
    if (!isExposed()) return;
    paint();
    // Avoid recursively changing native child visibility inside exposure.
    if (m_Painted && m_Exposed) QTimer::singleShot(0, this, m_Exposed);
}

QRectF CanvasTransitionCover::cancelRect() const {
    const qreal buttonWidth = qMin(qreal(width()), qMax(qreal(80), QFontMetricsF(QGuiApplication::font()).horizontalAdvance(m_CancelLabel) + 28));
    const qreal buttonHeight = qMin(40, height());
    return QRectF((width() - buttonWidth) / 2, qMin(qreal(height()) - buttonHeight, height() / 2.0 + 20), buttonWidth, buttonHeight);
}

void CanvasTransitionCover::paint() {
    if (width() < 1 || height() < 1) return;
    const QRegion region(QRect(QPoint(0, 0), size()));
    m_Store.resize(size()); m_Store.beginPaint(region);
    QPainter painter(m_Store.paintDevice());
    painter.fillRect(QRect(QPoint(0, 0), size()), QColor("#101216"));
    if (!m_Image.isNull()) {
        const QSizeF scaled = QSizeF(m_Image.size()).scaled(size(), Qt::KeepAspectRatioByExpanding);
        const QRectF target((width() - scaled.width()) / 2, (height() - scaled.height()) / 2,
                            scaled.width(), scaled.height());
        painter.setRenderHint(QPainter::SmoothPixmapTransform);
        painter.drawImage(target, m_Image);
        painter.fillRect(QRect(QPoint(0, 0), size()), QColor(16, 18, 22, 0x5a));
    }
    painter.setPen(QColor("#e6e9ee"));
    painter.drawText(QRectF(8, height() / 2 - 36, qMax(0, width() - 16), 40), Qt::AlignCenter | Qt::TextSingleLine, m_Label);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setBrush(QColor("#262a30")); painter.setPen(QColor("#626871"));
    painter.drawRoundedRect(cancelRect(), 10, 10);
    painter.setPen(QColor("#e6e9ee"));
    painter.drawText(cancelRect(), Qt::AlignCenter | Qt::TextSingleLine, m_CancelLabel);
    painter.end(); m_Store.endPaint(); m_Store.flush(region);
    m_Painted = true;
}
