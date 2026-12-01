#pragma once

#include "cli/inviteclient.h"
#include "terminput.h"
#include "termrenderer.h"
#include "ttyplatform.h"

#include <QByteArray>
#include <QString>
#include <functional>

namespace DeskPortTerm {

struct TerminalSessionOptions {
    RenderBackend renderer = RenderBackend::Auto;
    int maxFps = 30;
    bool fpsExplicit = false;
    bool enableAudio = true;
    bool dataSaver = false;
    bool enableAdaptiveResize = true;
    bool allowTakeover = false;
    bool showStatusBar = true;
    QString appName = QStringLiteral("Desktop");
};

// Run an interactive, pure-headless remote desktop session inside the current
// terminal emulator (zero QApplication / SDL_Window dependency).
// Returns 0 on clean disconnect, non-zero on failure (with error populated).
int runTerminalSession(const DeskPortCli::ResolvedHost& host,
                       const QByteArray& clientCertPem,
                       const QByteArray& clientKeyPem,
                       const TerminalSessionOptions& options,
                       QString* error = nullptr);

} // namespace DeskPortTerm
