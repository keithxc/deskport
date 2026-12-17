// SPDX-License-Identifier: GPL-3.0-or-later
#include "hostwindowmaximizer.h"

HostWindowMaximizer::HostWindowMaximizer(bool isolated, QObject* parent)
    : QObject(parent), m_Isolated(isolated) {
    m_MacScreenSettleTimer.setSingleShot(true);
    m_MacScreenSettleTimer.setInterval(250);
#ifdef Q_OS_MACOS
    connect(&m_MacScreenSettleTimer, &QTimer::timeout, this, [this] {
        if (!m_Active || m_Isolated || !m_PendingMacDisplayId || !m_Backend) return;
        Target target;
        bool matchedScreen = false;
        if (resolveMacDisplayTarget(m_PendingMacDisplayId, target, matchedScreen)) {
            m_Backend->configure(target, true);
        }
    });
#endif
    if (!m_Isolated && platformSupported()) {
        m_Backend = createBackend();
    }
}

HostWindowMaximizer::~HostWindowMaximizer() {
    m_MacScreenSettleTimer.stop();
    if (m_Backend) {
        m_Backend->stop(false);
        m_Backend.reset();
    }
}

bool HostWindowMaximizer::platformSupported() {
#if defined(Q_OS_MACOS) || defined(Q_OS_WIN)
    return true;
#else
    return false;
#endif
}

void HostWindowMaximizer::configureMac(quint32 displayId, bool enabled) {
    m_MacScreenSettleTimer.stop();
    m_PendingMacDisplayId = 0;
    ++m_MacResolveGeneration;
    m_Active = enabled && displayId != 0 && platformSupported();
    if (m_Isolated || !m_Backend) return;
#ifdef Q_OS_MACOS
    if (!enabled || displayId == 0) {
        m_Backend->configure(Target{}, false);
        return;
    }
    Target target;
    bool matchedScreen = false;
    if (!resolveMacDisplayTarget(displayId, target, matchedScreen)) {
        m_PendingMacDisplayId = displayId;
        m_MacScreenSettleTimer.start();
        return;
    }
    m_Backend->configure(target, true);
    if (!matchedScreen) {
        // NSScreen may lag behind CGVirtualDisplay mode activation by a run-loop turn.
        m_PendingMacDisplayId = displayId;
        m_MacScreenSettleTimer.start();
    }
#else
    Q_UNUSED(displayId);
#endif
}

void HostWindowMaximizer::configureWindows(const QString& outputName, bool enabled) {
    m_MacScreenSettleTimer.stop();
    m_Active = enabled && platformSupported();
    if (m_Isolated || !m_Backend) return;
    Target target;
    target.windowsOutputName = outputName.trimmed();
    m_Backend->configure(target, enabled);
}

void HostWindowMaximizer::pause() {
    m_MacScreenSettleTimer.stop();
    m_PendingMacDisplayId = 0;
    m_Active = false;
    if (m_Isolated || !m_Backend) return;
    m_Backend->pause();
}

void HostWindowMaximizer::stop(bool restoreFrames) {
    m_MacScreenSettleTimer.stop();
    m_PendingMacDisplayId = 0;
    m_Active = false;
    if (m_Isolated || !m_Backend) return;
    m_Backend->stop(restoreFrames);
}

#if !defined(Q_OS_MACOS) && !defined(Q_OS_WIN)
std::unique_ptr<HostWindowMaximizer::Backend> HostWindowMaximizer::createBackend() {
    return nullptr;
}
#endif
