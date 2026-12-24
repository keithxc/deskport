#pragma once
#include <QSysInfo>
#include <QtTest>
#include <future>
#include "adaptivedisplay.h"
#include "workspaceresolution.h"
#include <QTemporaryDir>
#include <QHostInfo>
#include <QSignalSpy>
#include <QJsonArray>
#include <QPointer>
#include <QSslSocket>
#include <QQmlEngine>
#include <QQmlComponent>
#include <QQuickWindow>
#include <QQuickItem>
#include <QUrlQuery>
#include <QLockFile>
#include "peermanager.h"
#include "sessiongraph.h"
#include "peerstore.h"
#include "qmlcachekey.h"
#include "../shared/deskport-core/include/deskport/protocol.h"

inline QByteArray credential(const char* name) {
    QFile f(qEnvironmentVariable(name)); if (!f.open(QIODevice::ReadOnly)) return {}; return f.readAll();
}
// Simulate Windows without a host while exercising production PeerManager on Linux/macOS.
class UnavailableHost : public HostManager {
public:
    using HostManager::HostManager;
    bool available() const override { return false; }
};
class InvitationHost : public HostManager {
public:
    using HostManager::HostManager;
    bool enabled = true;
    bool available() const override { return enabled && HostManager::available(); }
};
class ScriptedBindingHost : public QTcpServer {
public:
    ScriptedBindingHost(QByteArray cert, QByteArray key) : certificate(cert), privateKey(key, QSsl::Rsa) {}
    QPointer<QSslSocket> socket;
    QList<QJsonObject> messages;
    void send(const QJsonObject& frame) { socket->write(QJsonDocument(frame).toJson(QJsonDocument::Compact)+'\n'); }
protected:
    void incomingConnection(qintptr fd) override {
        socket = new QSslSocket(this);
        socket->setSocketDescriptor(fd);
        socket->setLocalCertificate(certificate); socket->setPrivateKey(privateKey);
        socket->setProtocol(QSsl::TlsV1_2OrLater); socket->setPeerVerifyMode(QSslSocket::VerifyPeer);
        connect(socket, qOverload<const QList<QSslError>&>(&QSslSocket::sslErrors), socket, [this](const QList<QSslError>& errors) {
            for (const auto& error : errors) if (error.error() != QSslError::SelfSignedCertificate &&
                error.error() != QSslError::HostNameMismatch) return;
            socket->ignoreSslErrors(errors);
        });
        connect(socket, &QSslSocket::readyRead, this, [this] {
            while (socket->canReadLine()) messages.append(QJsonDocument::fromJson(socket->readLine()).object());
        });
        socket->startServerEncryption();
    }
private:
    QSslCertificate certificate;
    QSslKey privateKey;
};

class PeerBinding : public QObject {
    Q_OBJECT
private slots:
    void seamlessNegotiation_data();
    void seamlessNegotiation();
    void seamlessInvitationUsesSidecarReadiness();
    void seamlessLifecycleRequiresAdmittedMode();
    void invitationPreviewAndConfirmation();
    void invitationFailures_data();
    void invitationFailures();
    void invitationConcurrentConfirmations();
    void concurrentControlWhileBinding();
    void sessionGraph_data();
    void sessionGraph();
    void sessionAdmission_data();
    void sessionAdmission();
    void sharedDisplayContract_data();
    void sharedDisplayContract();
    void clientOnlyBinding_data();
    void clientOnlyBinding();
    void outboundClientInitialization_data();
    void outboundClientInitialization();
    void outboundClientBindsToProductionHost_data();
    void outboundClientBindsToProductionHost();
    void outboundClientWireValidation_data();
    void outboundClientWireValidation();
    void automaticEndpointRefresh_data();
    void automaticEndpointRefresh();
    void connectionPortKeepsOldListenerAndRejectsOccupiedPort();
    void editedEndpointSurvivesRestartAndRejectsInvalidInput();
    void fallbackAddressesKeepOrderAndCompatibility();
    void fractionalOutputScale();
    void adaptiveDisplayRequiresPinnedApprovedExclusiveController();
    void preparationFailureCodes_data();
    void preparationFailureCodes();
    void adaptiveDisplayRetriesBusyRefusal_data();
    void adaptiveDisplayRetriesBusyRefusal();
    void videoPauseNegotiation_data();
    void videoPauseNegotiation();
    void videoRateNegotiation_data();
    void videoRateNegotiation();
    void adaptiveDisplayNegotiatesFiniteModes();
    void adaptiveDisplayInitialDisplayPipelining();
    void recoveryNeverFightsOccupiedHost();
    void workspaceUsesClientSystemScale();
    void fractionalWorkspacePreservesDetailAndUiSize();
    void adaptiveSizeBounds();
    void qmlCacheChangesWithContentEvenWhenTimestampsMatch();
    void actualApprovalDialogOpensAndClosesWithRequest();
    void trustPreservesExistingClientsAndRejectsBrokenState();
    void unavailableHostReportsMissingBundledComponent();
    void mutualBindingWaitsForOneApprovalAndSurvivesRestart();
    void bindingPreservesRunningHostAndLease_data();
    void bindingPreservesRunningHostAndLease();
    void removalPreservesRunningHostAndLease_data();
    void removalPreservesRunningHostAndLease();
    void invalidOversizedAndReplayedMessagesCannotGrant();
    void declinedOrDisconnectedRequestsNeverGrantAccess();
};
