// HostManager members for local management RPC, pairing, identity and permissions.
#include "hostmanager.h"
#include "diagnostics.h"
#include <algorithm>
#include <QCoreApplication>
#include <QDesktopServices>
#include <QDir>
#include <QFileInfo>
#include <QHostInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPointer>
#include <QProcess>
#include <QSettings>
#include <QSslCertificate>
#include <QSslConfiguration>
#include <QSslError>
#include <QUrl>
#include <QVariant>
#include <QVariantMap>
#ifdef Q_OS_MACOS
#include <CoreGraphics/CoreGraphics.h>
#include <ApplicationServices/ApplicationServices.h>
#include "macpermissions.h"
#endif

void HostManager::sessionControl(const QJsonObject& body, QObject* context,
                                 std::function<void(QJsonObject)> completion) {
    managementRequest(QStringLiteral("sessions"), body, context, std::move(completion));
}

void HostManager::browserControl(const QJsonObject& body, QObject* context,
                                std::function<void(QJsonObject)> completion) {
    managementRequest(QStringLiteral("browser"), body, context, std::move(completion));
}

void HostManager::managementRequest(const QString& path, const QJsonObject& body, QObject* context,
                                    std::function<void(QJsonObject)> completion) {
    const auto certificates = QSslCertificate::fromPath(m_Directory + "/credentials/cert.pem");
    if (!running() || certificates.isEmpty()) {
        completion({{"status", false}, {"code", "unavailable"}}); return;
    }
    const auto generation = m_Generation;
    const auto expected = certificates.first();
    QNetworkRequest request(QUrl(QString("https://127.0.0.1:%1/api/deskport/%2").arg(m_BasePort + 1).arg(path)));
    request.setTransferTimeout(10000);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    request.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
    request.setRawHeader("Authorization", "Basic " + ("deskport:" + m_Password).toUtf8().toBase64());
    auto reply = body.isEmpty() ? m_Network.get(request) :
        m_Network.post(request, QJsonDocument(body).toJson(QJsonDocument::Compact));
    connect(reply, qOverload<const QList<QSslError>&>(&QNetworkReply::sslErrors), reply,
            [reply, expected](const QList<QSslError>&) {
        if (reply->sslConfiguration().peerCertificate() == expected) reply->ignoreSslErrors();
    });
    const QPointer<QObject> alive(context);
    connect(reply, &QNetworkReply::finished, this, [this, reply, alive, generation, expected, completion] {
        const auto object = QJsonDocument::fromJson(reply->readAll()).object();
        const bool valid = generation == m_Generation && running() &&
            reply->error() == QNetworkReply::NoError &&
            reply->sslConfiguration().peerCertificate() == expected && object["version"].toInt() == 1 &&
            object["status"].isBool();
        reply->deleteLater();
        if (alive) completion(valid ? object : QJsonObject{{"status", false}, {"code", "unavailable"}});
    });
}

void HostManager::pair(const QString &pin, const QString &name) {
    if (!canPair()) return;
    const auto generation = m_Generation;
    if (pin.size() != 4 || !std::all_of(pin.begin(), pin.end(), [](QChar c) { return c >= '0' && c <= '9'; })) {
        setStatus(tr("Enter the four-digit PIN shown on the connecting device")); return;
    }
    const auto certificates = QSslCertificate::fromPath(m_Directory + "/credentials/cert.pem");
    if (certificates.isEmpty()) { setStatus(tr("Host certificate is not ready")); return; }
    const auto expectedCertificate = certificates.first();
    const auto pinCertificate = [expectedCertificate](QNetworkReply *reply) {
        connect(reply, qOverload<const QList<QSslError>&>(&QNetworkReply::sslErrors), reply,
                [reply, expectedCertificate](const QList<QSslError>&) {
            if (reply->sslConfiguration().peerCertificate() == expectedCertificate) reply->ignoreSslErrors();
        });
    };
    QNetworkRequest request(QUrl(QString("https://127.0.0.1:%1/api/pin").arg(m_BasePort + 1)));
    request.setTransferTimeout(10000);
    request.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
    request.setRawHeader("Authorization", "Basic " + ("deskport:" + m_Password).toUtf8().toBase64());
    // Current Sunshine requires an explicit pending-request ID, not just a PIN.
    auto pending = m_Network.get(request);
    pinCertificate(pending);
    connect(pending, &QNetworkReply::finished, this, [this, pending, request, pinCertificate, pin, name, generation] {
        if (generation != m_Generation || !canPair()) { pending->deleteLater(); return; }
        const auto pairings = QJsonDocument::fromJson(pending->readAll()).object()["pairings"].toArray();
        const bool ok = pending->error() == QNetworkReply::NoError;
        pending->deleteLater();
        if (!ok || pairings.size() != 1) {
            setStatus(tr("Keep exactly one connecting device's PIN dialog open, then retry pairing.")); return;
        }
        const auto id = pairings.first().toObject()["id"].toString();
        const auto clientName = name.trimmed().isEmpty() ? QStringLiteral("DeskPort client") : name.trimmed().left(32);
        auto reply = m_Network.post(request, QJsonDocument(QJsonObject{{"pairing_id", id}, {"pin", pin}, {"name", clientName}}).toJson());
        pinCertificate(reply);
        connect(reply, &QNetworkReply::finished, this, [this, reply, generation] {
            if (generation != m_Generation || !canPair()) { reply->deleteLater(); return; }
            const auto object = QJsonDocument::fromJson(reply->readAll()).object();
            setStatus(reply->error() == QNetworkReply::NoError && object["status"].toBool()
                      ? tr("Pairing accepted") : tr("Pairing failed. Keep the PIN dialog open on the connecting device and retry."));
            reply->deleteLater();
        });
    });
}

int HostManager::sharingWidth() const { return QSettings().value("host/width", 2560).toInt(); }
int HostManager::sharingHeight() const { return QSettings().value("host/height", 1440).toInt(); }
QString HostManager::deviceName() const { return QSettings().value("host/name", QHostInfo::localHostName()).toString(); }

bool HostManager::setDeviceName(const QString& name) {
    if (running()) { setStatus(tr("Stop sharing before changing the device name.")); return false; }
    if (name.trimmed().isEmpty() || name.size() > 64) { setStatus(tr("Device name must contain 1 to 64 characters.")); return false; }
    for (const QChar character : name) if (character.category() == QChar::Other_Control) {
        setStatus(tr("Device name must not contain control characters.")); return false;
    }
    QSettings settings;
    settings.setValue("host/name", name.trimmed());
    settings.sync();
    if (settings.status() != QSettings::NoError) { setStatus(tr("Cannot save the device name.")); return false; }
    emit changed();
    return true;
}

QUrl HostManager::applicationUrl() const {
#ifdef Q_OS_MACOS
    return QUrl::fromLocalFile(QDir::cleanPath(QCoreApplication::applicationDirPath() + "/../.."));
#else
    return QUrl::fromLocalFile(QCoreApplication::applicationFilePath());
#endif
}

bool HostManager::setupComplete() const { return QSettings().value("setup/completed", false).toBool(); }

void HostManager::completeSetup() {
    QSettings().setValue("setup/completed", true);
    if (!m_Isolated && !QSettings().contains("host/startAtLogin")) setLoginStart(true);
    emit permissionsChanged();
}

QString HostManager::readiness() const {
    bool pending = false;
    for (const auto& value : permissions()) {
        const auto permission = value.toMap();
        if (permission.value("key") == "microphone") continue;
        const auto state = permission.value("state").toString();
        if (state == "denied" || state == "needsSetup" || state == "restricted") return "attention";
        if (state != "allowed") pending = true;
    }
    return pending ? "unverified" : "allowed";
}

void HostManager::refreshPermissions() { emit permissionsChanged(); }

QVariantList HostManager::permissions() const {
    QVariantList result;
    const auto add = [&result](const QString& key, const QString& title, const QString& purpose, const QString& state) {
        result.append(QVariantMap{{"key",key}, {"title",title}, {"purpose",purpose}, {"state",state}});
    };
#ifdef Q_OS_MACOS
    add("screen", tr("Screen & system audio"), tr("Let a connected device see this desktop and hear its sound."),
        CGPreflightScreenCaptureAccess() ? "allowed" : "denied");
    add("input", tr("Keyboard & mouse"), tr("Let a device you approve control this computer."),
        AXIsProcessTrusted() ? "allowed" : "denied");
    add("microphone", tr("Audio input"), tr("Needed only when your sharing audio path uses microphone access."), deskPortMicrophoneStatus());
#elif defined(Q_OS_WIN)
    add("screen", tr("Desktop capture"), tr("Shares the selected Windows display in this signed-in session."), "onShare");
    add("input", tr("Keyboard & mouse"), tr("Controls ordinary applications in this session. Windows may restrict elevated applications and secure desktops."), "onShare");
#else
    add("screen", tr("Desktop capture"), tr("KDE uses the current desktop. Other desktops may ask you to choose a screen when sharing starts."), "onShare");
    add("input", tr("Keyboard & mouse"), tr("Remote control requires access to the system input device."),
        QFileInfo("/dev/uinput").isWritable() ? "allowed" : "needsSetup");
#endif
    return result;
}

void HostManager::revealApplication() {
#ifdef Q_OS_MACOS
    QProcess::startDetached("/usr/bin/open", {"-R", applicationUrl().toLocalFile()});
#endif
}

void HostManager::permission(const QString &kind) {
#ifdef Q_OS_MACOS
    if (kind == "screen") CGRequestScreenCaptureAccess();
    else if (kind == "input") CGRequestPostEventAccess();
    QString pane;
    if (kind == "screen") pane = "ScreenCapture";
    else if (kind == "input") pane = "Accessibility";
    else if (kind == "microphone") pane = "Microphone";
    if (!pane.isEmpty()) QDesktopServices::openUrl(QUrl(
        "x-apple.systempreferences:com.apple.preference.security?Privacy_" + pane));
#else
    Q_UNUSED(kind);
#endif
    refreshPermissions();
}

void HostManager::openLogs() { Diagnostics::instance().feedback(); }
