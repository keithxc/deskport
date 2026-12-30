#include "termmedia.h"

#include "backend/nvaddress.h"
#include "backend/nvapp.h"
#include "backend/nvhttp.h"
#include "backend/streambudget.h"
#include "streaming/audio/renderers/sdl.h"
#ifdef HAVE_SOUNDIO
#include "streaming/audio/renderers/soundioaudiorenderer.h"
#endif

#include <Limelight.h>
#include <opus_multistream.h>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavutil/frame.h>
#include <libswscale/swscale.h>
}

#include <QDateTime>
#include <QElapsedTimer>
#include <QHostAddress>
#include <QHostInfo>
#include <QRandomGenerator>
#include <QSslCertificate>
#include <QThread>
#include <cstring>

namespace DeskPortTerm {
namespace {

TerminalMediaState* s_Active = nullptr;

QString resolveNumericAddress(const QString& host) {
    if (!QHostAddress(host).isNull()) return host;
    const QHostInfo info = QHostInfo::fromName(host);
    if (info.error() != QHostInfo::NoError || info.addresses().isEmpty()) return host;
    for (const QHostAddress& addr : info.addresses()) {
        if (addr.protocol() == QAbstractSocket::IPv4Protocol) return addr.toString();
    }
    return info.addresses().first().toString();
}

int drSetup(int videoFormat, int width, int height, int, void*, int) {
    auto* ctx = s_Active;
    if (!ctx) return -1;
    AVCodecID codecId = AV_CODEC_ID_H264;
    if (videoFormat & VIDEO_FORMAT_MASK_H265) codecId = AV_CODEC_ID_HEVC;
    else if (videoFormat & VIDEO_FORMAT_MASK_AV1) codecId = AV_CODEC_ID_AV1;

    const AVCodec* decoder = avcodec_find_decoder(codecId);
    if (!decoder) return -1;
    ctx->codecCtx = avcodec_alloc_context3(decoder);
    if (!ctx->codecCtx) return -1;
    ctx->codecCtx->width = width;
    ctx->codecCtx->height = height;
    ctx->codecCtx->flags |= AV_CODEC_FLAG_LOW_DELAY;
    ctx->codecCtx->flags2 |= AV_CODEC_FLAG2_FAST;
    ctx->codecCtx->thread_type = FF_THREAD_SLICE;
    ctx->codecCtx->thread_count = qBound(1, QThread::idealThreadCount(), 4);
    if (avcodec_open2(ctx->codecCtx, decoder, nullptr) < 0) {
        avcodec_free_context(&ctx->codecCtx);
        return -1;
    }
    ctx->frame = av_frame_alloc();
    ctx->pkt = av_packet_alloc();
    ctx->streamWidth.store(width);
    ctx->streamHeight.store(height);
    ctx->requireCleanKeyFrame.store(true);
    return (ctx->frame && ctx->pkt) ? 0 : -1;
}

void drCleanup() {
    auto* ctx = s_Active;
    if (!ctx) return;
    if (ctx->sws) { sws_freeContext(ctx->sws); ctx->sws = nullptr; }
    if (ctx->frame) av_frame_free(&ctx->frame);
    if (ctx->pkt) av_packet_free(&ctx->pkt);
    if (ctx->codecCtx) avcodec_free_context(&ctx->codecCtx);
    ctx->swsSrcW = ctx->swsSrcH = ctx->swsDstW = ctx->swsDstH = 0;
    ctx->swsSrcFmt = -1;
}

int drSubmitDecodeUnit(PDECODE_UNIT du) {
    auto* ctx = s_Active;
    if (!ctx || !ctx->codecCtx || !du) return DR_OK;

    const size_t total = size_t(du->fullLength);
    if (ctx->decodeBuf.size() < total + AV_INPUT_BUFFER_PADDING_SIZE) {
        ctx->decodeBuf.resize(total + AV_INPUT_BUFFER_PADDING_SIZE);
    }
    size_t offset = 0;
    for (PLENTRY entry = du->bufferList; entry != nullptr; entry = entry->next) {
        if (entry->length > 0 && offset + size_t(entry->length) <= total) {
            std::memcpy(ctx->decodeBuf.data() + offset, entry->data, size_t(entry->length));
            offset += size_t(entry->length);
        }
    }
    std::memset(ctx->decodeBuf.data() + offset, 0, AV_INPUT_BUFFER_PADDING_SIZE);

    ctx->pkt->data = ctx->decodeBuf.data();
    ctx->pkt->size = int(offset);
    const bool isIdr = (du->frameType == FRAME_TYPE_IDR);
    if (avcodec_send_packet(ctx->codecCtx, ctx->pkt) < 0) {
        ctx->requireCleanKeyFrame.store(true);
        return DR_NEED_IDR;
    }

    while (avcodec_receive_frame(ctx->codecCtx, ctx->frame) == 0) {
        ctx->decodedFrames.fetch_add(1);
        bool frameCorrupt = (ctx->frame->decode_error_flags != 0);
#ifdef AV_FRAME_FLAG_CORRUPT
        if (ctx->frame->flags & AV_FRAME_FLAG_CORRUPT) frameCorrupt = true;
#endif
        bool frameKey = isIdr;
#ifdef AV_FRAME_FLAG_KEY
        if (ctx->frame->flags & AV_FRAME_FLAG_KEY) frameKey = true;
#else
        if (ctx->frame->key_frame) frameKey = true;
#endif
        if (frameCorrupt) {
            ctx->droppedCorruptFrames.fetch_add(1);
            ctx->requireCleanKeyFrame.store(true);
            LiRequestIdrFrame();
            continue;
        }
        if (ctx->requireCleanKeyFrame.load()) {
            if (!frameKey) continue;
            ctx->requireCleanKeyFrame.store(false);
        }
        if (frameKey) {
            ctx->keyFramesDecoded.fetch_add(1);
        }
        if (ctx->frame->width > 0 && ctx->frame->height > 0) {
            ctx->streamWidth.store(ctx->frame->width);
            ctx->streamHeight.store(ctx->frame->height);
        }

        const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
        if (!frameKey && !ctx->bypassFrameInterval.load() &&
            nowMs - ctx->lastScaledMs < ctx->minFrameIntervalMs.load()) {
            continue;
        }
        const int dstW = ctx->matchStreamDimensions.load() ? ctx->frame->width : ctx->targetRenderW.load();
        const int dstH = ctx->matchStreamDimensions.load() ? ctx->frame->height : ctx->targetRenderH.load();
        if (dstW <= 0 || dstH <= 0) continue;

        if (!ctx->sws || ctx->swsSrcW != ctx->frame->width || ctx->swsSrcH != ctx->frame->height ||
            ctx->swsSrcFmt != ctx->frame->format || ctx->swsDstW != dstW || ctx->swsDstH != dstH) {
            if (ctx->sws) sws_freeContext(ctx->sws);
            ctx->sws = sws_getContext(ctx->frame->width, ctx->frame->height,
                                      static_cast<AVPixelFormat>(ctx->frame->format),
                                      dstW, dstH, AV_PIX_FMT_RGB24, SWS_BILINEAR,
                                      nullptr, nullptr, nullptr);
            ctx->swsSrcW = ctx->frame->width;
            ctx->swsSrcH = ctx->frame->height;
            ctx->swsSrcFmt = ctx->frame->format;
            ctx->swsDstW = dstW;
            ctx->swsDstH = dstH;
        }
        if (!ctx->sws) continue;

        std::vector<uint8_t> rgb(size_t(dstW) * size_t(dstH) * 3u);
        uint8_t* dstSlice[1] = {rgb.data()};
        int dstStride[1] = {dstW * 3};
        sws_scale(ctx->sws, ctx->frame->data, ctx->frame->linesize,
                  0, ctx->frame->height, dstSlice, dstStride);

        const uint64_t gen = ctx->nextGeneration.fetch_add(1) + 1;
        std::function<void(const uint8_t*, int, int, uint64_t, bool)> obs;
        {
            std::lock_guard<std::mutex> lock(ctx->observerMutex);
            obs = ctx->frameObserver;
        }
        if (obs) {
            obs(rgb.data(), dstW, dstH, gen, frameKey);
        }

        {
            std::lock_guard<std::mutex> lock(ctx->mailbox.mutex);
            ctx->mailbox.rgb24.swap(rgb);
            ctx->mailbox.width = dstW;
            ctx->mailbox.height = dstH;
            ctx->mailbox.generation = gen;
            ctx->mailbox.isKeyFrame = frameKey;
            ctx->mailbox.corrupt = false;
            ctx->mailbox.ready = true;
        }
        ctx->lastScaledMs = nowMs;
        ctx->mailbox.cv.notify_all();
    }
    return DR_OK;
}

int arInit(int, const POPUS_MULTISTREAM_CONFIGURATION opusConfig, void*, int) {
    auto* ctx = s_Active;
    if (!ctx || !ctx->audioWanted || !opusConfig) return 0;
    int rc = 0;
    ctx->opus = opus_multistream_decoder_create(
        opusConfig->sampleRate, opusConfig->channelCount,
        opusConfig->streams, opusConfig->coupledStreams,
        opusConfig->mapping, &rc);
    if (!ctx->opus || rc != OPUS_OK) { ctx->opus = nullptr; return 0; }
    ctx->audioChannels = opusConfig->channelCount;
    ctx->audioSamplesPerFrame = opusConfig->samplesPerFrame;

    auto* sdl = new SdlAudioRenderer();
    if (sdl->prepareForPlayback(opusConfig)) {
        ctx->audioRenderer = sdl;
    } else {
        delete sdl;
#ifdef HAVE_SOUNDIO
        auto* sio = new SoundIoAudioRenderer();
        if (sio->prepareForPlayback(opusConfig)) ctx->audioRenderer = sio;
        else delete sio;
#endif
    }
    return 0;
}

void arCleanup() {
    auto* ctx = s_Active;
    if (!ctx) return;
    delete ctx->audioRenderer;
    ctx->audioRenderer = nullptr;
    if (ctx->opus) { opus_multistream_decoder_destroy(ctx->opus); ctx->opus = nullptr; }
}

void arDecodeAndPlay(char* data, int length) {
    auto* ctx = s_Active;
    if (!ctx || !ctx->opus || !ctx->audioRenderer || ctx->audioMuted.load()) return;
    int bufSize = 0;
    void* buf = ctx->audioRenderer->getAudioBuffer(&bufSize);
    const int sampleSize = ctx->audioRenderer->getAudioBufferSampleSize();
    const int needed = ctx->audioSamplesPerFrame * ctx->audioChannels * sampleSize;
    if (!buf || bufSize < needed) return;
    int decoded = 0;
    if (ctx->audioRenderer->getAudioBufferFormat() == IAudioRenderer::AudioFormat::Float32NE) {
        decoded = opus_multistream_decode_float(
            ctx->opus, reinterpret_cast<const unsigned char*>(data), length,
            static_cast<float*>(buf), ctx->audioSamplesPerFrame, 0);
    } else {
        decoded = opus_multistream_decode(
            ctx->opus, reinterpret_cast<const unsigned char*>(data), length,
            static_cast<opus_int16*>(buf), ctx->audioSamplesPerFrame, 0);
    }
    if (decoded > 0) {
        ctx->audioRenderer->submitAudio(decoded * ctx->audioChannels * sampleSize);
    }
}

void clConnectionTerminated(int errorCode) {
    if (s_Active) {
        s_Active->terminatedCode.store(errorCode ? errorCode : -1);
        s_Active->mailbox.cv.notify_all();
    }
}

void clLogMessage(const char*, ...) {}

} // namespace

namespace {

bool sleepInterruptible(int totalMs, const std::atomic<bool>* cancel) {
    int remaining = totalMs;
    while (remaining > 0) {
        if (cancel && cancel->load()) return false;
        const int slice = qMin(remaining, 25);
        QThread::msleep(static_cast<unsigned long>(slice));
        remaining -= slice;
    }
    return !(cancel && cancel->load());
}

} // namespace

bool queryServerWithRetry(const DeskPortCli::ResolvedHost& host, const QString& appName,
                          ServerSnapshot* out, QString* error,
                          const std::atomic<bool>* cancel) {
    const QSslCertificate cert(host.streamCertPem);
    const QString endpoint = resolveNumericAddress(host.address);
    QElapsedTimer deadline;
    deadline.start();

    QString serverInfo;
    while (true) {
        if (cancel && cancel->load()) {
            if (error) *error = QStringLiteral("Connection cancelled.");
            return false;
        }
        try {
            NvHTTP http(NvAddress(endpoint, host.hostPort), 0, cert);
            if (cancel) http.setCancellationFlag(cancel);
            serverInfo = http.getServerInfo(NvHTTP::NVLL_ERROR, false);
            break;
        } catch (const QtNetworkReplyException& e) {
            if (cancel && cancel->load()) {
                if (error) *error = QStringLiteral("Connection cancelled.");
                return false;
            }
            const bool retryable = e.getError() == QNetworkReply::ConnectionRefusedError ||
                                   e.getError() == QNetworkReply::RemoteHostClosedError ||
                                   e.getError() == QNetworkReply::TimeoutError;
            if (!retryable || deadline.elapsed() >= 9000) {
                if (error) *error = QStringLiteral("Could not query host streaming endpoint (%1:%2): %3")
                                        .arg(endpoint).arg(host.hostPort).arg(e.toQString());
                return false;
            }
            if (!sleepInterruptible(250, cancel)) {
                if (error) *error = QStringLiteral("Connection cancelled.");
                return false;
            }
        } catch (const std::exception& e) {
            if (error) *error = QString::fromUtf8(e.what());
            return false;
        }
    }

    const int httpsPort = NvHTTP::getXmlString(serverInfo, QStringLiteral("HttpsPort")).toInt();
    out->httpsPort = httpsPort > 0 ? uint16_t(httpsPort) : uint16_t(host.hostPort - 5);
    out->paired = NvHTTP::getXmlString(serverInfo, QStringLiteral("PairStatus")) == QStringLiteral("1");
    out->appVersion = NvHTTP::getXmlString(serverInfo, QStringLiteral("appversion"));
    out->gfeVersion = NvHTTP::getXmlString(serverInfo, QStringLiteral("GfeVersion"));
    out->codecSupport = NvHTTP::getXmlString(serverInfo, QStringLiteral("ServerCodecModeSupport")).toInt();
    out->isNvidia = NvHTTP::getXmlString(serverInfo, QStringLiteral("state")).contains(QStringLiteral("MJOLNIR"));
    out->currentGameId = NvHTTP::getCurrentGame(serverInfo);
    out->resolvedHost = endpoint;

    if (!out->paired) {
        if (error) *error = QStringLiteral("Host did not recognize this client certificate as paired.");
        return false;
    }

    try {
        NvHTTP http(NvAddress(endpoint, host.hostPort), out->httpsPort, cert);
        if (cancel) http.setCancellationFlag(cancel);
        const QVector<NvApp> apps = http.getAppList();
        if (apps.isEmpty()) {
            if (error) *error = QStringLiteral("Host advertised no streamable desktop applications.");
            return false;
        }
        out->appId = apps.first().id;
        for (const NvApp& app : apps) {
            if (app.name.compare(appName, Qt::CaseInsensitive) == 0) {
                out->appId = app.id;
                break;
            }
        }
    } catch (const std::exception& e) {
        if (error) *error = QStringLiteral("Could not fetch host app list: %1").arg(QString::fromUtf8(e.what()));
        return false;
    }
    return true;
}

void computeTerminalRatePlan(int width, int height, int fps, bool dataSaver,
                             bool /*liveRateSupported*/, int* outStreamBitrateKbps,
                             int* outRateCapKbps) {
    // Negotiate the target bitrate directly at launch/resume so --data-saver starts
    // at its low-bandwidth ceiling immediately without triggering a startup fallback
    // reconnect on fixed-rate encoders (e.g. AMD VAAPI).
    const int streamBitrate = DeskPortStream::sessionBitrate(
        true, dataSaver, 0, width, height, fps, false);
    if (outStreamBitrateKbps) *outStreamBitrateKbps = streamBitrate;
    if (outRateCapKbps) *outRateCapKbps = 0;
}

bool startTerminalMedia(TerminalMediaState* state, const DeskPortCli::ResolvedHost& host,
                        const ServerSnapshot& snap, int width, int height, int fps,
                        bool enableAudio, bool dataSaver, bool liveRateSupported,
                        bool resume, bool* outHostSessionSettings, QString* error,
                        const std::atomic<bool>* cancel) {
    s_Active = state;
    int streamBitrateKbps = 0;
    int rateCapKbps = 0;
    computeTerminalRatePlan(width, height, fps, dataSaver, liveRateSupported,
                            &streamBitrateKbps, &rateCapKbps);

    STREAM_CONFIGURATION sc {};
    LiInitializeStreamConfiguration(&sc);
    sc.width = width;
    sc.height = height;
    sc.fps = fps;
    sc.bitrate = streamBitrateKbps;
    sc.packetSize = 896;
    sc.streamingRemotely = STREAM_CFG_REMOTE;
    sc.audioConfiguration = AUDIO_CONFIGURATION_STEREO;
    sc.supportedVideoFormats = VIDEO_FORMAT_H264;
    if (avcodec_find_decoder(AV_CODEC_ID_HEVC) && (snap.codecSupport & SCM_HEVC)) {
        sc.supportedVideoFormats |= VIDEO_FORMAT_H265;
    }
    sc.colorSpace = COLORSPACE_REC_709;
    sc.colorRange = COLOR_RANGE_LIMITED;
    sc.encryptionFlags = ENCFLG_ALL;
    QRandomGenerator::system()->fillRange(reinterpret_cast<quint32*>(sc.remoteInputAesKey),
                                          int(sizeof(sc.remoteInputAesKey) / sizeof(quint32)));
    QRandomGenerator::system()->fillRange(reinterpret_cast<quint32*>(sc.remoteInputAesIv),
                                          int(sizeof(sc.remoteInputAesIv) / sizeof(quint32)));

    QString rtspUrl;
    const QSslCertificate cert(host.streamCertPem);
    bool hostSettings = true;
    bool useResume = resume;
    for (int attempt = 0;; ++attempt) {
        if (cancel && cancel->load()) {
            s_Active = nullptr;
            if (error) *error = QStringLiteral("Connection cancelled.");
            return false;
        }
        try {
            // Use a fresh NvHTTP instance per attempt: reusing a QNetworkAccessManager
            // across clearAccessCache() after an HTTP 503 can trigger spurious
            // SslHandshakeFailedError on macOS Qt6 TLS backends.
            NvHTTP http(NvAddress(snap.resolvedHost, host.hostPort), snap.httpsPort, cert);
            if (cancel) http.setCancellationFlag(cancel);
            http.startApp(useResume ? QStringLiteral("resume") : QStringLiteral("launch"),
                          snap.isNvidia, snap.appId, &sc, false, false, 0, false, rtspUrl,
                          useResume ? 15000 : 30000, enableAudio, true, true,
                          dataSaver, rateCapKbps, &hostSettings);
            break;
        } catch (const GfeHttpResponseException& e) {
            if (cancel && cancel->load()) {
                s_Active = nullptr;
                if (error) *error = QStringLiteral("Connection cancelled.");
                return false;
            }
            const QString msg = e.toQString();
            if (useResume && e.getStatusCode() == 503 &&
                msg.startsWith(QStringLiteral("No running app to resume"))) {
                useResume = false;
                continue;
            }
            const bool transientCapture =
                e.getStatusCode() == 503 &&
                msg.startsWith(QStringLiteral("Failed to initialize video capture/encoding."));
            const bool transientPrevStream =
                e.getStatusCode() == 409 &&
                msg.contains(QStringLiteral("previous stream is still active"), Qt::CaseInsensitive);
            if (attempt < 6 && (transientCapture || transientPrevStream)) {
                if (!sleepInterruptible(250 * (attempt + 1), cancel)) {
                    s_Active = nullptr;
                    if (error) *error = QStringLiteral("Connection cancelled.");
                    return false;
                }
                continue;
            }
            s_Active = nullptr;
            if (error) *error = QStringLiteral("Failed to start remote stream: %1").arg(msg);
            return false;
        } catch (const std::exception& e) {
            s_Active = nullptr;
            if (cancel && cancel->load()) {
                if (error) *error = QStringLiteral("Connection cancelled.");
                return false;
            }
            if (error) *error = QStringLiteral("Failed to start remote stream: %1").arg(QString::fromUtf8(e.what()));
            return false;
        }
    }
    if (cancel && cancel->load()) {
        s_Active = nullptr;
        if (error) *error = QStringLiteral("Connection cancelled.");
        return false;
    }

    const auto mediaSettings = DeskPortStream::sessionMediaSettings(dataSaver, enableAudio, true, hostSettings);
    state->audioWanted = mediaSettings.remoteAudio;
    state->bitrateKbps.store(rateCapKbps > 0 ? rateCapKbps : sc.bitrate);
    if (outHostSessionSettings) *outHostSessionSettings = hostSettings;

    QByteArray addrBytes = snap.resolvedHost.toLatin1();
    QByteArray appVerBytes = snap.appVersion.toLatin1();
    QByteArray gfeVerBytes = snap.gfeVersion.toLatin1();
    QByteArray rtspBytes = rtspUrl.toLatin1();

    SERVER_INFORMATION info {};
    LiInitializeServerInformation(&info);
    info.address = addrBytes.constData();
    info.serverInfoAppVersion = appVerBytes.constData();
    info.serverInfoGfeVersion = gfeVerBytes.isEmpty() ? nullptr : gfeVerBytes.constData();
    info.rtspSessionUrl = rtspBytes.isEmpty() ? nullptr : rtspBytes.constData();
    info.serverCodecModeSupport = snap.codecSupport;

    CONNECTION_LISTENER_CALLBACKS cl {};
    LiInitializeConnectionCallbacks(&cl);
    cl.connectionTerminated = clConnectionTerminated;
    cl.logMessage = clLogMessage;

    DECODER_RENDERER_CALLBACKS dr {};
    LiInitializeVideoCallbacks(&dr);
    dr.setup = drSetup;
    dr.cleanup = drCleanup;
    dr.submitDecodeUnit = drSubmitDecodeUnit;
    dr.capabilities = CAPABILITY_DIRECT_SUBMIT;

    AUDIO_RENDERER_CALLBACKS ar {};
    LiInitializeAudioCallbacks(&ar);
    ar.init = arInit;
    ar.cleanup = arCleanup;
    ar.decodeAndPlaySample = arDecodeAndPlay;
    ar.capabilities = CAPABILITY_DIRECT_SUBMIT;

    const int rc = LiStartConnection(&info, &sc, &cl, &dr, &ar, nullptr, 0, nullptr, 0);
    if (rc != 0) {
        s_Active = nullptr;
        if (error) *error = QStringLiteral("Media connection handshake failed (error %1).").arg(rc);
        return false;
    }
    return true;
}

void stopTerminalMedia() {
    LiStopConnection();
    s_Active = nullptr;
}

void requestTerminalIdr(TerminalMediaState* state) {
    if (state) state->requireCleanKeyFrame.store(true);
    LiRequestIdrFrame();
}

void quitTerminalApp(const DeskPortCli::ResolvedHost& host, const ServerSnapshot& snap) {
    if (snap.resolvedHost.isEmpty() || !snap.httpsPort) return;
    try {
        NvHTTP http(NvAddress(snap.resolvedHost, host.hostPort), snap.httpsPort, QSslCertificate(host.streamCertPem));
        http.quitApp();
    } catch (const std::exception&) {
    }
}

} // namespace DeskPortTerm
