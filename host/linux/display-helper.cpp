// SPDX-License-Identifier: GPL-3.0-or-later
// Linux virtual display helper entrypoint dispatching KWin, Mutter, Hyprland and X11.
#include "gnome-display.h"
#include "hyprland-display.h"
#include "kwin-display.h"
#include "text-caret.h"
#include "x11-display.h"
#include <QByteArray>
#include <QCoreApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <cerrno>
#include <cstdio>
#include <poll.h>
#include <unistd.h>

static void reply(const QJsonObject& object) {
    const auto bytes = QJsonDocument(object).toJson(QJsonDocument::Compact) + '\n';
    fwrite(bytes.constData(), 1, size_t(bytes.size()), stdout); fflush(stdout);
}

static int restoreKwin(const QString& outputName) {
    KwinDisplaySession restore;
    if (!restore.connectSession()) return 1;
    QJsonArray state;
    QByteArray buffer;
    char byte;
    while (true) {
        const auto count = read(STDIN_FILENO, &byte, 1);
        if (count < 0 && errno == EINTR) continue;
        if (count <= 0) break;
        if (byte != '\n') { buffer.append(byte); if (buffer.size() > 65536) return 2; continue; }
        QJsonParseError parse;
        const auto document = QJsonDocument::fromJson(buffer, &parse); buffer.clear();
        if (parse.error != QJsonParseError::NoError) return 2;
        if (document.isObject() && document.object()["restore"].toBool()) {
            const bool ok = state.isEmpty() || restore.prepareRemoval(outputName, state);
            fputs(ok ? "restored\n" : "failed\n", stdout); fflush(stdout);
            continue;
        }
        if (!document.isArray()) return 2;
        state = document.array();
        fputs("ready\n", stdout); fflush(stdout);
    }
    if (state.isEmpty()) return 0;
    const bool ok = restore.waitForRemoval(outputName) && restore.restore(state);
    if (!ok) { restore.baselineForDiagnostics(state); restore.recordLayoutEvent(restore.lastError()); }
    return ok ? 0 : 1;
}

static int runKwin(int width, int height) {
    KwinDisplaySession display;
    if (!display.start(width, height)) { reply({{"error", display.lastError()}}); return 1; }
    if (qEnvironmentVariableIntValue("DESKPORT_DISPLAY_ON_DEMAND") == 1)
        reply({{"ready", true}, {"active", false}, {"outputName", display.name()}});
    else reply({{"displayId", 1}, {"outputName", display.outputName()}, {"width", width}, {"height", height}, {"scale", 1}});
    QByteArray buffer;
    while (display.healthy()) {
        pollfd fds[] = {{STDIN_FILENO, POLLIN, 0}, {display.fd(), POLLIN, 0}};
        const int result = poll(fds, 2, -1);
        if (result < 0 && errno == EINTR) continue;
        if (result < 0) return 1;
        if (fds[1].revents && (!(fds[1].revents & POLLIN) || !display.dispatch())) return 1;
        if (fds[0].revents) {
            char input[4096]; const auto count = read(STDIN_FILENO, input, sizeof(input));
            if (count <= 0) return 0;
            buffer.append(input, int(count));
            if (buffer.size() > 8192) return 2;
            while (buffer.contains('\n')) {
                const int end = buffer.indexOf('\n');
                const auto request = QJsonDocument::fromJson(buffer.left(end)).object(); buffer.remove(0, end + 1);
                const int seq = request["seq"].toInt(), reqW = request["width"].toInt(), reqH = request["height"].toInt(), scale = request["scale"].toInt();
                const int policy = request.contains("displayPolicy") ? request["displayPolicy"].toInt(-1) : 0;
                QJsonObject response{{"seq", seq}};
                if (policy < 0 || policy > 2 || !seq || !KwinDisplaySession::valid(reqW, reqH, scale)) response["error"] = "Invalid virtual output request";
                else if (!(request["session"].toBool(true)
                         ? display.configureWorkspace(reqW, reqH, scale, policy)
                         : display.restoreIdle())) response["error"] = display.lastError();
                else {
                    response["outputName"] = display.outputName();
                    response["displayId"] = request["session"].toBool(true) ? 1 : 0;
                    response["width"] = reqW; response["height"] = reqH; response["scale"] = scale;
                    response["active"] = request["session"].toBool(true);
                    if (!display.localLayoutWarning().isEmpty()) response["layoutWarning"] = display.localLayoutWarning();
                }
                reply(response);
                if (!display.healthy()) return 1; // Never accept a late acknowledgment after a timeout.
            }
        }
    }
    return 1;
}

int main(int argc, char** argv) {
    QCoreApplication app(argc, argv);
    const auto args = app.arguments();
    if (args.size() == 3 && args[1] == "--restore-mutter") return restoreGnomeDisplay(args[2]);
    if (args.size() == 2 && args[1] == "--guard-x11") return guardX11Display();
    if (args.size() == 3 && args[1] == "--restore-hyprland") return restoreHyprlandDisplay(args[2]);
    if (args.value(1) == "--text-caret") return runTextCaretProbe(args);
    if (args.size() == 3 && args[1] == "--restore-kwin") return restoreKwin(args[2]);
    if (args.size() != 3 || !KwinDisplaySession::valid(args[1].toInt(), args[2].toInt(), 1)) {
        reply({{"error", "Expected width and height (640x360 through 7680x4320, aligned to four)"}}); return 2;
    }
    if (qEnvironmentVariableIsEmpty("WAYLAND_DISPLAY") || !qEnvironmentVariableIsEmpty("DESKPORT_X11_OUTPUT"))
        return runX11Display(args[1].toInt(), args[2].toInt());
    if (qgetenv("XDG_CURRENT_DESKTOP").split(':').contains("GNOME"))
        return runGnomeDisplay(args[1].toInt(), args[2].toInt());
    if (qgetenv("XDG_CURRENT_DESKTOP").toLower().split(':').contains("hyprland") ||
        !qEnvironmentVariableIsEmpty("HYPRLAND_INSTANCE_SIGNATURE"))
        return runHyprlandDisplay(args[1].toInt(), args[2].toInt());
    return runKwin(args[1].toInt(), args[2].toInt());
}
