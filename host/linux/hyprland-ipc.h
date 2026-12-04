// SPDX-License-Identifier: GPL-3.0-or-later
// Hyprland hyprctl IPC wrapper and monitor/workspace identity helpers.
#pragma once
#include <QByteArray>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QString>
#include <QStringList>
#include <csignal>
#include <cstdio>
#include <sys/prctl.h>
#include <unistd.h>

namespace HyprlandIpc {
void send(const QJsonObject& object) {
    const auto bytes = QJsonDocument(object).toJson(QJsonDocument::Compact) + '\n';
    fwrite(bytes.constData(), 1, size_t(bytes.size()), stdout); fflush(stdout);
}

bool validName(const QString& name) {
    return QRegularExpression(QStringLiteral("^DeskPort-[a-f0-9-]{36}$")).match(name).hasMatch();
}

class Control {
public:
    QString executable = QStandardPaths::findExecutable(QStringLiteral("hyprctl"));
    QString error;
    bool command(const QStringList& args, QByteArray* output = nullptr) {
        if (executable.isEmpty()) { error = "hyprctl is missing; install Hyprland before sharing"; return false; }
        QProcess process;
        const auto owner = getpid();
        process.setChildProcessModifier([owner] {
            // A killed guardian must not leave a delayed hyprctl child that
            // mutates outputs after a replacement guardian has recovered them.
            if (prctl(PR_SET_PDEATHSIG, SIGKILL) != 0 || getppid() != owner) _exit(1);
        });
        process.start(executable, args);
        if (!process.waitForStarted(1000) || !process.waitForFinished(1500)) {
            process.kill(); process.waitForFinished(500);
            error = "Hyprland control timed out; check the selected graphical session";
            return false;
        }
        const auto bytes = process.readAllStandardOutput().trimmed();
        if (process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0) {
            error = "Hyprland control failed: " + QString::fromUtf8(process.readAllStandardError().left(512));
            return false;
        }
        if (output) { *output = bytes; return true; }
        if (bytes != "ok") { error = "Hyprland rejected the request: " + QString::fromUtf8(bytes.left(512)); return false; }
        return true;
    }
    bool monitors(QJsonArray& result) {
        QByteArray bytes;
        if (!command({"-j", "monitors", "all"}, &bytes)) return false;
        QJsonParseError parse;
        const auto document = QJsonDocument::fromJson(bytes, &parse);
        if (parse.error != QJsonParseError::NoError || !document.isArray()) {
            error = "Hyprland returned invalid monitor information"; return false;
        }
        result = document.array(); return true;
    }
    bool workspaces(QJsonArray& result) {
        QByteArray bytes;
        if (!command({"-j", "workspaces"}, &bytes)) return false;
        const auto document = QJsonDocument::fromJson(bytes);
        if (!document.isArray()) { error = "Hyprland returned invalid workspace information"; return false; }
        result = document.array(); return true;
    }
    bool moveWorkspace(int id, const QString& destination) {
        // Lua's dispatch command accepts a closure, not legacy dispatcher text.
        const auto lua = QString("hl.dispatch(hl.dsp.workspace.move({ workspace = \"%1\", monitor = \"%2\" }))").arg(id).arg(destination);
        if (command({"eval", lua})) return true;
        const bool legacy = error.contains("unknown", Qt::CaseInsensitive) ||
            error.contains("eval is only supported with the lua config manager");
        return legacy && command({"dispatch", "moveworkspacetomonitor", QString("%1 %2").arg(id).arg(destination)});
    }
    bool monitor(const QString& name, QJsonObject& result) {
        QJsonArray values;
        if (!monitors(values)) return false;
        result = {};
        for (const auto& value : values) {
            const auto candidate = value.toObject();
            if (candidate["name"].toString() == name) { result = candidate; break; }
        }
        return true;
    }
};

// JSON monitor IDs are ephemeral; resolve mirrorOf IDs to output names before
// journaling. Serial/description also prevent restoring onto a replaced device.
QString mirror(const QJsonObject& monitor, const QJsonArray& monitors) {
    const auto source = monitor["mirrorOf"].toString();
    if (source.isEmpty() || source == "none") return {};
    for (const auto& value : monitors) {
        const auto candidate = value.toObject();
        if (QString::number(candidate["id"].toInt(-1)) == source || candidate["name"].toString() == source)
            return candidate["name"].toString();
    }
    return QStringLiteral("?");
}
bool safeOutput(const QString& name) {
    return QRegularExpression(QStringLiteral("^[A-Za-z0-9_.:-]{1,128}$")).match(name).hasMatch();
}
bool safeDescription(const QString& value) {
    if (value.isEmpty() || value.size() > 512) return false;
    for (const auto ch : value)
        if (ch.unicode() < 32 || ch == '"' || ch == '\\' || ch == ',' || ch == '%') return false;
    return true;
}
QString selector(const QJsonObject& monitor, const QJsonArray& monitors) {
    const auto name = monitor["name"].toString();
    // Software backend names cannot collide with kernel DRM connector names.
    if (QRegularExpression(QStringLiteral("^(HEADLESS|WAYLAND)-[0-9]+$")).match(name).hasMatch() || validName(name)) return name;
    const auto description = monitor["description"].toString(), serial = monitor["serial"].toString();
    const auto expected = QString("%1 %2 %3").arg(monitor["make"].toString(), monitor["model"].toString(), serial).remove(',').trimmed();
    if (!safeDescription(description) || monitor["make"].toString().isEmpty() || monitor["model"].toString().isEmpty() ||
        description != expected || !QRegularExpression(QStringLiteral("^[A-Za-z0-9_.:-]{1,128}$")).match(serial).hasMatch() ||
        QRegularExpression(QStringLiteral("^(0x)?0+$|^(unknown|none|n/a)$"), QRegularExpression::CaseInsensitiveOption).match(serial).hasMatch()) return {};
    for (const auto& value : monitors) {
        const auto other = value.toObject();
        if (other["name"] != monitor["name"] && other["description"].toString() == description) return {};
    }
    // Hyprland matches desc: by prefix. The full DRM description appends
    // " (connector)"; include that boundary so serial 123 cannot match 1234.
    return "desc:" + description + " (";
}
bool sameDevice(const QJsonObject& a, const QJsonObject& b) {
    return (a["selector"].toString().startsWith("desc:") || a["name"] == b["name"]) &&
        a["serial"] == b["serial"] && a["description"] == b["description"];
}
bool retainedWorkspace(const QJsonObject& workspace) {
    // Empty transient workspaces can be destroyed and their IDs reused by
    // Hyprland during monitor migration. They are not a stable recovery target.
    return workspace["windows"].toInt() > 0 || workspace["ispersistent"].toBool();
}
QString number(double value) { return QString::number(value, 'f', 5); }
}
