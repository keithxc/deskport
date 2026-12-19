// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QObject>
#include <QString>
#include <QTimer>
#include <QtGlobal>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <memory>

namespace HostWindowMaximizeRules {

struct Rect {
    double x = 0.0;
    double y = 0.0;
    double width = 0.0;
    double height = 0.0;

    bool valid() const {
        return std::isfinite(x) && std::isfinite(y) &&
               std::isfinite(width) && std::isfinite(height) &&
               width > 0.0 && height > 0.0;
    }
};

// Convert AppKit bottom-left visibleFrame into AX/CoreGraphics global top-left coordinates.
inline Rect cocoaVisibleFrameToAxRect(double primaryHeight, const Rect& cocoaVisibleFrame) {
    Rect result;
    result.x = cocoaVisibleFrame.x;
    result.y = primaryHeight - (cocoaVisibleFrame.y + cocoaVisibleFrame.height);
    result.width = cocoaVisibleFrame.width;
    result.height = cocoaVisibleFrame.height;
    return result;
}

inline bool windowBelongsToDisplay(const Rect& windowFrame, const Rect& displayBounds) {
    if (!windowFrame.valid() || !displayBounds.valid()) return false;
    if (windowFrame.width < 100.0 || windowFrame.height < 80.0) return false;
    const double cx = windowFrame.x + windowFrame.width * 0.5;
    const double cy = windowFrame.y + windowFrame.height * 0.5;
    if (cx >= displayBounds.x && cx <= displayBounds.x + displayBounds.width &&
        cy >= displayBounds.y && cy <= displayBounds.y + displayBounds.height) {
        return true;
    }
    const double left = std::max(windowFrame.x, displayBounds.x);
    const double top = std::max(windowFrame.y, displayBounds.y);
    const double right = std::min(windowFrame.x + windowFrame.width, displayBounds.x + displayBounds.width);
    const double bottom = std::min(windowFrame.y + windowFrame.height, displayBounds.y + displayBounds.height);
    if (right <= left || bottom <= top) return false;
    const double intersection = (right - left) * (bottom - top);
    const double area = windowFrame.width * windowFrame.height;
    return area > 0.0 && intersection > area * 0.5;
}

inline bool alreadyFitsTarget(const Rect& windowFrame, const Rect& targetVisibleFrame) {
    if (!windowFrame.valid() || !targetVisibleFrame.valid()) return false;
    return std::fabs(windowFrame.x - targetVisibleFrame.x) <= 4.0 &&
           std::fabs(windowFrame.y - targetVisibleFrame.y) <= 4.0 &&
           std::fabs(windowFrame.width - targetVisibleFrame.width) <= 8.0 &&
           std::fabs(windowFrame.height - targetVisibleFrame.height) <= 8.0;
}

struct MacWindowCandidate {
    bool regularApp = false;
    bool ownProcess = false;
    bool isWindowRole = false;
    bool isStandardSubrole = false;
    bool minimized = false;
    bool fullScreen = false;
    bool positionSettable = false;
    bool sizeSettable = false;
    bool hasZoomButton = false;
    bool zoomButtonEnabled = true;
    bool hasFullScreenButton = false;
    bool fullScreenButtonEnabled = true;
    Rect frame;
};

inline bool macCandidateEligible(const MacWindowCandidate& c, const Rect& displayBounds) {
    if (!c.regularApp || c.ownProcess || !c.isWindowRole || !c.isStandardSubrole) return false;
    if (c.minimized || c.fullScreen || !c.positionSettable || !c.sizeSettable) return false;
    if (c.hasZoomButton && !c.zoomButtonEnabled) return false;
    if (!c.hasZoomButton && c.hasFullScreenButton && !c.fullScreenButtonEnabled) return false;
    return windowBelongsToDisplay(c.frame, displayBounds);
}

struct WinWindowCandidate {
    bool visible = false;
    bool iconic = false;
    bool zoomed = false;
    bool rootOwnerless = false;
    bool ownProcess = false;
    bool hasMaximizeBox = false;
    bool hasThickFrame = false;
    bool isChild = false;
    bool isToolWindow = false;
    bool isNoActivate = false;
    bool cloaked = false;
    bool onTargetMonitor = false;
};

inline bool winCandidateEligible(const WinWindowCandidate& c) {
    return c.visible && !c.iconic && !c.zoomed && c.rootOwnerless && !c.ownProcess &&
           c.hasMaximizeBox && c.hasThickFrame && !c.isChild && !c.isToolWindow &&
           !c.isNoActivate && !c.cloaked && c.onTargetMonitor;
}

} // namespace HostWindowMaximizeRules

// Best-effort remote-session window maximizer running off the UI and display-helper
// threads so slow or hung third-party applications can never stall virtual display
// transitions or topology recovery.
class HostWindowMaximizer : public QObject {
    Q_OBJECT
public:
    struct Target {
        quint32 macDisplayId = 0;
        HostWindowMaximizeRules::Rect displayBounds;
        HostWindowMaximizeRules::Rect visibleFrame;
        QString windowsOutputName;
    };

    class Backend {
    public:
        virtual ~Backend() = default;
        virtual void configure(const Target& target, bool enabled) = 0;
        virtual void pause() = 0;
        virtual void stop(bool restoreFrames) = 0;
    };

    explicit HostWindowMaximizer(bool isolated, QObject* parent = nullptr);
    ~HostWindowMaximizer() override;

    static bool platformSupported();
    bool active() const { return m_Active; }

    void configureMac(quint32 displayId, bool enabled);
    void configureWindows(const QString& outputName, bool enabled);
    void pause();
    void stop(bool restoreFrames);

private:
    friend struct HostWindowMaximizerTestAccess;
    static std::unique_ptr<Backend> createBackend();
#ifdef Q_OS_MACOS
    static bool resolveMacDisplayTarget(quint32 displayId, Target& out, bool& matchedScreen);
#endif

    bool m_Isolated = false;
    bool m_Active = false;
    quint32 m_PendingMacDisplayId = 0;
    quint64 m_MacResolveGeneration = 0;
    QTimer m_MacScreenSettleTimer;
    std::unique_ptr<Backend> m_Backend;
};
