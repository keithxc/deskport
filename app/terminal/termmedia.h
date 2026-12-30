#pragma once

#include "cli/inviteclient.h"

#include <QString>
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <mutex>
#include <vector>

struct AVCodecContext;
struct AVFrame;
struct AVPacket;
struct SwsContext;
struct OpusMSDecoder;
class IAudioRenderer;

namespace DeskPortTerm {

struct ServerSnapshot {
    uint16_t httpsPort = 0;
    int currentGameId = 0;
    int codecSupport = 0;
    bool isNvidia = false;
    bool paired = false;
    QString appVersion;
    QString gfeVersion;
    int appId = 0;
    QString resolvedHost;
};

struct DecodedFrameMailbox {
    std::mutex mutex;
    std::condition_variable cv;
    std::vector<uint8_t> rgb24;
    int width = 0;
    int height = 0;
    uint64_t generation = 0;
    bool isKeyFrame = false;
    bool corrupt = false;
    bool ready = false;
};

struct TerminalMediaState {
    AVCodecContext* codecCtx = nullptr;
    AVFrame* frame = nullptr;
    AVPacket* pkt = nullptr;
    SwsContext* sws = nullptr;
    int swsSrcW = 0, swsSrcH = 0, swsSrcFmt = -1;
    int swsDstW = 0, swsDstH = 0;
    std::vector<uint8_t> decodeBuf;

    DecodedFrameMailbox mailbox;
    std::atomic<int> targetRenderW{800};
    std::atomic<int> targetRenderH{480};
    std::atomic<int> minFrameIntervalMs{33};
    std::atomic<int> streamWidth{0};
    std::atomic<int> streamHeight{0};
    std::atomic<int> bitrateKbps{0};
    std::atomic<uint64_t> decodedFrames{0};
    std::atomic<uint64_t> keyFramesDecoded{0};
    std::atomic<uint64_t> droppedCorruptFrames{0};
    std::atomic<uint64_t> nextGeneration{0};
    std::atomic<int> terminatedCode{0};
    std::atomic<bool> matchStreamDimensions{false};
    std::atomic<bool> requireCleanKeyFrame{true};
    std::atomic<bool> bypassFrameInterval{false};
    std::mutex observerMutex;
    std::function<void(const uint8_t* rgb24, int width, int height, uint64_t generation, bool isKeyFrame)> frameObserver;
    qint64 lastScaledMs = 0;

    bool audioWanted = true;
    std::atomic<bool> audioMuted{false};
    OpusMSDecoder* opus = nullptr;
    IAudioRenderer* audioRenderer = nullptr;
    int audioChannels = 2;
    int audioSamplesPerFrame = 240;
};

void computeTerminalRatePlan(int width, int height, int fps, bool dataSaver,
                             bool liveRateSupported, int* outStreamBitrateKbps,
                             int* outRateCapKbps);

bool queryServerWithRetry(const DeskPortCli::ResolvedHost& host, const QString& appName,
                          ServerSnapshot* out, QString* error,
                          const std::atomic<bool>* cancel = nullptr);

bool startTerminalMedia(TerminalMediaState* state, const DeskPortCli::ResolvedHost& host,
                        const ServerSnapshot& snap, int width, int height, int fps,
                        bool enableAudio, bool dataSaver, bool liveRateSupported,
                        bool resume, bool* outHostSessionSettings, QString* error,
                        const std::atomic<bool>* cancel = nullptr);

void stopTerminalMedia();
void requestTerminalIdr(TerminalMediaState* state);
void quitTerminalApp(const DeskPortCli::ResolvedHost& host, const ServerSnapshot& snap);

} // namespace DeskPortTerm
