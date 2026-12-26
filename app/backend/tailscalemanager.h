#pragma once

#include <QEvent>
#include <QMutex>
#include <QObject>
#include <QString>
#include <QVariantList>

#include <cstdint>

class TailscaleManager : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool available READ available CONSTANT)
    Q_PROPERTY(bool configured READ configured NOTIFY changed)
    Q_PROPERTY(bool enabled READ enabled NOTIFY changed)
    Q_PROPERTY(QString state READ state NOTIFY changed)
    Q_PROPERTY(QString summaryText READ summaryText NOTIFY changed)
    Q_PROPERTY(QString systemStatusText READ systemStatusText NOTIFY changed)
    Q_PROPERTY(bool systemActive READ systemActive NOTIFY changed)
    Q_PROPERTY(QString selfIp READ selfIp NOTIFY changed)
    Q_PROPERTY(QString selfName READ selfName NOTIFY changed)
    Q_PROPERTY(QString tailnet READ tailnet NOTIFY changed)
    Q_PROPERTY(QString controlUrl READ controlUrl NOTIFY changed)
    Q_PROPERTY(QString hostname READ hostname NOTIFY changed)
    Q_PROPERTY(QString authUrl READ authUrl NOTIFY changed)
    Q_PROPERTY(QString lastError READ lastError NOTIFY changed)
    Q_PROPERTY(QVariantList peers READ peers NOTIFY changed)

public:
    explicit TailscaleManager(QObject *parent = nullptr);
    ~TailscaleManager() override;

    static TailscaleManager *instance();

    bool available() const;
    bool configured() const;
    bool enabled() const;
    QString state() const;
    QString summaryText() const;
    QString systemStatusText() const;
    bool systemActive() const;
    QString selfIp() const;
    QString selfName() const;
    QString tailnet() const;
    QString controlUrl() const;
    QString hostname() const;
    QString authUrl() const;
    QString lastError() const;
    QVariantList peers() const;

    void bootstrap();

    Q_INVOKABLE void setEnabled(bool on);
    Q_INVOKABLE void startInteractiveSignIn();
    Q_INVOKABLE void saveConfig(const QString &controlUrl, const QString &hostname);
    Q_INVOKABLE void signInWithAuthKey(const QString &authKey);
    Q_INVOKABLE void logout();
    Q_INVOKABLE void refresh();
    Q_INVOKABLE void pingPeer(const QString &target);
    Q_INVOKABLE QString peerRouteLabel(const QString &host) const;
    Q_INVOKABLE bool isRouteRelayed(const QString &host) const;
    Q_INVOKABLE bool copyText(const QString &text) const;

    // Static helpers for transport layers (thread-safe; safe when disabled or uncompiled).
    static bool stateFileHasRegisteredProfile(const QString &stateFilePath);
    static bool resolveTcp(const QString &host, uint16_t port, QString *outHost, uint16_t *outPort);
    static uint16_t openUdpForward(const QString &host, uint16_t port);
    static void closeUdpForward(uint16_t localPort);

    // Host inbound listener management (forwards tailnet TCP/UDP -> local Sunshine + PeerManager).
    void syncHostListeners(bool hostActive, int basePort, int peerPort);

    // Active stream host tracking for live Direct vs DERP Relay indicator in stats overlay.
    static void setActiveStreamHost(const QString &host);
    static QString activeRouteLabel();
    static QString activeRouteLabelAscii();

signals:
    void changed();
    void pingFinished(const QString &target, bool ok, const QString &summary);

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    void syncConfiguredFromStatus();
    bool hasSavedNodeIdentity() const;
    void applyHostListeners();

    bool hostActive_ = false;
    int hostBasePort_ = 0;
    int hostPeerPort_ = 0;
    mutable QMutex streamMutex_;
    QString activeStreamHost_;
};
