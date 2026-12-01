#pragma once

#include "backend/inputtestprofile.h"

#include <QCryptographicHash>
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalSocket>
#include <QStandardPaths>
#include <QStringList>

#ifdef Q_OS_UNIX
#include <cerrno>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace DeskPortCli {

inline constexpr int kControlMaxRequest = 8192;
inline constexpr int kControlMaxResponse = 1024 * 1024;
inline constexpr int kControlClientTimeoutMs = 70000;

inline bool privateControlEndpoint(const QString& name, bool create) {
#ifdef Q_OS_UNIX
    const auto directory = QFile::encodeName(QFileInfo(name).absolutePath());
    if (create && ::mkdir(directory.constData(), 0700) != 0 && errno != EEXIST) return false;
    struct stat state {};
    return ::lstat(directory.constData(), &state) == 0 && S_ISDIR(state.st_mode) &&
           state.st_uid == ::getuid() && (state.st_mode & 0777) == 0700;
#else
    Q_UNUSED(name); Q_UNUSED(create);
    return true;
#endif
}

inline QString controlSocketName(const QString& directory = QString()) {
    const auto path = directory.isEmpty()
        ? (InputTestProfile::root().isEmpty()
               ? QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation)
               : InputTestProfile::root())
        : directory;
    const auto hash = QString::fromLatin1(
        QCryptographicHash::hash(QDir(path).absolutePath().toUtf8(), QCryptographicHash::Sha256).toHex().left(32));
#ifdef Q_OS_UNIX
    return QStringLiteral("/tmp/deskport-control-%1-%2/control.sock").arg(qulonglong(::getuid())).arg(hash);
#else
    return QStringLiteral("deskport-control-") + hash;
#endif
}

inline bool sendControlRequest(const QStringList& args, QJsonObject* response,
                               const QString& directory = QString()) {
    auto makeErr = [&](const QString& code, const QString& err) {
        if (response) *response = QJsonObject{{"version", 1}, {"ok", false}, {"code", code}, {"error", err}};
        return false;
    };
    QJsonArray values;
    for (const auto& value : args) values.append(value);
    const auto frame = QJsonDocument(QJsonObject{{"version", 1}, {"args", values}}).toJson(QJsonDocument::Compact) + '\n';
    if (frame.size() > kControlMaxRequest)
        return makeErr(QStringLiteral("usage"), QStringLiteral("Command exceeds the local control limit."));

    QLocalSocket socket;
    socket.setReadBufferSize(kControlMaxResponse + 1);
    const auto name = controlSocketName(directory);
    if (!privateControlEndpoint(name, false))
        return makeErr(QStringLiteral("unavailable"), QStringLiteral("DeskPort has no secure local endpoint for this user and configuration. Start the GUI or configured daemon first."));
    socket.connectToServer(name);
    if (!socket.waitForConnected(2000))
        return makeErr(QStringLiteral("unavailable"), QStringLiteral("DeskPort is not running for this user and configuration. Start the GUI or configured daemon first."));
    if (socket.write(frame) != frame.size() || (socket.bytesToWrite() && !socket.waitForBytesWritten(2000)))
        return makeErr(QStringLiteral("transport"), QStringLiteral("Could not send the command to DeskPort."));

    QElapsedTimer deadline;
    deadline.start();
    while (!socket.canReadLine() && socket.bytesAvailable() <= kControlMaxResponse &&
           deadline.elapsed() < kControlClientTimeoutMs) {
        if (socket.state() == QLocalSocket::UnconnectedState) break;
        socket.waitForReadyRead(qMin(1000, kControlClientTimeoutMs - int(deadline.elapsed())));
    }
    if (socket.bytesAvailable() > kControlMaxResponse)
        return makeErr(QStringLiteral("protocol"), QStringLiteral("DeskPort returned an oversized response."));
    if (!socket.canReadLine())
        return makeErr(QStringLiteral("timeout"), QStringLiteral("DeskPort did not complete the command; inspect status before retrying."));
    QJsonParseError parseError;
    const auto result = QJsonDocument::fromJson(socket.readLine(kControlMaxResponse + 1), &parseError).object();
    if (parseError.error != QJsonParseError::NoError || result["version"].toInt() != 1 || !result["ok"].isBool())
        return makeErr(QStringLiteral("protocol"), QStringLiteral("DeskPort returned an invalid control response."));
    if (response) *response = result;
    return result["ok"].toBool();
}

} // namespace DeskPortCli
