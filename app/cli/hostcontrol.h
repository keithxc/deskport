#pragma once

#include <QObject>
#include <QLocalServer>
#include <QPointer>
#include <QStringList>
#include <QJsonObject>
#include <QJsonArray>
#include <functional>

class HostManager;
class PeerManager;

namespace DeskPortCli {

// Arguments include argv[0]. These paths require only QCoreApplication.
bool isControlCommand(const QStringList& arguments);
int runControlCommand(const QStringList& arguments);
const char* helpText();
QString socketName(const QString& directory = QString());

class ControlServer : public QObject {
public:
    explicit ControlServer(HostManager* host, PeerManager* peers,
                           QObject* parent = nullptr, const QString& directory = QString(),
                           const QString& mode = QStringLiteral("desktop"));
    ~ControlServer();
    // The caller must already own SingleInstance for this configuration. Only
    // that owner may remove a socket left behind by an earlier process.
    bool listen();
    QString errorString() const { return m_Error.isEmpty() ? m_Server.errorString() : m_Error; }
    void setBrowserInfo(std::function<QJsonObject()> info) { m_BrowserInfo = std::move(info); }
    void setBrowserPairings(std::function<QJsonArray()> list,
                            std::function<bool(const QString&)> revoke) {
        m_BrowserPairings = std::move(list); m_RevokeBrowser = std::move(revoke);
    }
    void setBrowserAuthenticator(std::function<QString()> uri, std::function<bool()> reset) {
        m_BrowserAuthenticator = std::move(uri); m_ResetBrowserCode = std::move(reset);
    }
    void setStatusExtension(std::function<QJsonObject()> status) { m_StatusExtension = std::move(status); }
    void setWindowOpener(std::function<bool(const QString&, const QString&, const QString&)> opener) {
        m_OpenWindow = std::move(opener);
    }
private:
    void acceptConnections();
    void dispatch(QObject* request, const QStringList& arguments);
    QJsonObject currentStatus() const;
    HostManager* m_Host;
    PeerManager* m_Peers;
    QString m_Name;
    QString m_Error;
    QString m_Mode;
    QLocalServer m_Server;
    QPointer<QObject> m_Mutation;
    int m_Connections = 0;
    std::function<QJsonObject()> m_BrowserInfo;
    std::function<QJsonArray()> m_BrowserPairings;
    std::function<bool(const QString&)> m_RevokeBrowser;
    std::function<QString()> m_BrowserAuthenticator;
    std::function<bool()> m_ResetBrowserCode;
    std::function<QJsonObject()> m_StatusExtension;
    std::function<bool(const QString&, const QString&, const QString&)> m_OpenWindow;
};

}
