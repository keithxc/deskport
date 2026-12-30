#pragma once
#include <QSize>
#include <QVector>
#include <QString>
#include <QSslCertificate>
#include <QSslKey>
#include <QThread>
#include <QMutex>
#include <QWaitCondition>
#include <memory>
#include <functional>
#include "../../shared/deskport-core/portable/include/deskport/catalog.h"

// A pinned, mutually authenticated control connection. Its lifetime spans video
// renegotiations, so a window resize does not release ownership of the display.
class AdaptiveDisplay : private QThread {
public:
    AdaptiveDisplay(QString address, quint16 port, QSslCertificate peer,
                    QByteArray certificate, QByteArray key, int policy = DP_CATALOG_POLICY_DEFAULT,
                    QString resumeToken = {}, bool policyExplicit = false, bool autoMaximize = false,
                    QSize initialSize = {}, int initialScale = 1, bool initialFullScreen = false,
                    bool allowTakeover = true);
    ~AdaptiveDisplay();
    bool beginResize(const QSize& pixels, int scale);
    bool finishResize(const std::function<void()>& progress = {},
                      const std::function<bool()>& confirmTakeover = {});
    bool resize(const QSize& pixels, int scale, const std::function<void()>& progress = {},
                const std::function<bool()>& confirmTakeover = {});
    static QSize boundedSize(QSize pixels);
    QSize selectedSize(QSize requested);
    int selectedScale(int requested);
    QSize negotiatedSize();
    bool failed();
    bool takeLeaveFullscreen();
    // Reported with each resize so the host only offers "leave full screen" when it applies.
    void setFullScreen(bool fullScreen);
    // Reported with each resize when the host advertises autoMaximize=1.
    void setAutoMaximize(bool enabled);
    bool retryable();
    QString resumeToken();
    QString warning();
    QString topologyError();
    void release();
    // A sleep stop may retain retry permission for an existing admitted token.
    void cancel(bool keepRecovery = false, QString reason = QStringLiteral("cancelled"));
    bool wasTakenOver(int timeoutMs = 0);
    bool admissionRequired();
    void setVideoPaused(bool paused);
    bool videoPauseSupported();
    bool videoPaused();
    bool setVideoPausedSync(bool paused, int timeoutMs = 4000);
    QVector<QSize> displayModes();
    // Hello enables the protocol; a rejected backend stays fixed for this controller.
    bool liveRateSupported();
    void beginRateStream(int initialKbps, bool saver, bool game = false);
    void markRateStreamReady();
    // saver/game tell the host the active streaming mode (optional contract fields).
    void setRateCeiling(int kbps, bool saver, bool game = false);
    // True once if the host recorded a ceiling but cannot apply it live; the
    // viewer then applies it by reconnecting.
    bool takeRateFallback();
private:
    void run() override;
    QString m_Address;
    quint16 m_Port;
    QSslCertificate m_Peer;
    QByteArray m_Certificate, m_Key;
    QMutex m_Mutex;
    QWaitCondition m_Wake;
    QSize m_Size, m_NegotiatedSize;
    QVector<QSize> m_Modes;
    int m_Scale = 1;
    int m_Policy = DP_CATALOG_POLICY_DEFAULT;
    bool m_PolicyExplicit = false;
    bool m_AutoMaximize = false;
    bool m_TakenOver = false;
    bool m_LeaveFullscreen = false, m_FullScreen = false;
    bool m_Retryable = true, m_Release = true, m_Lifecycle = false;
    QString m_ResumeToken, m_Warning;
    QString m_GraphIdentity, m_GraphToken, m_TopologyError;
    bool m_GraphReserved = false;
    bool m_AdmissionRequired = true, m_AllowTakeover = true, m_ConfirmationNeeded = false, m_ConfirmationReady = false, m_Confirmed = false;
    bool m_VideoPaused = false;
    bool m_VideoPauseSupported = false;
    bool m_VideoPausedApplied = false;
    bool m_VideoStateUnknown = false;
    bool m_RateSupported = false, m_RateFallback = false, m_RateReady = false;
    quint64 m_RateGeneration = 0;
    int m_RateCeiling = 0;
    bool m_RateSaver = false, m_RateGame = false;
    bool m_Pending = false, m_Complete = false, m_Result = false, m_Failed = false;
    bool m_PipelineInitial = false;
};
