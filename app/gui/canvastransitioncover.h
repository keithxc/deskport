#pragma once

#include <QBackingStore>
#include <QImage>
#include <QRect>
#include <QRectF>
#include <QString>
#include <QWindow>
#include <functional>

class QExposeEvent;
class QMouseEvent;

// The video uses a native child surface above Qt Quick. Keep an opaque
// sibling above it while the new surface receives its first frame; a QML
// item cannot cover that native surface on Wayland.
class CanvasTransitionCover final : public QWindow {
public:
    explicit CanvasTransitionCover(QWindow* parent, std::function<void()> exposed, std::function<void()> cancel);
    bool prepare(const QRect& geometry, const QImage& image, const QString& label, const QString& cancelLabel);
    void dismiss();

protected:
    void mousePressEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void exposeEvent(QExposeEvent* event) override;

private:
    QRectF cancelRect() const;
    void paint();

    QBackingStore m_Store;
    QImage m_Image;
    std::function<void()> m_Exposed;
    std::function<void()> m_Cancel;
    QString m_Label, m_CancelLabel;
    bool m_Painted = false;
    bool m_Pressed = false;
};
