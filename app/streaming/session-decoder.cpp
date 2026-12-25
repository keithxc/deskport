// Session video decoder selection, probing and property population.
// Moved unchanged from session.cpp.
#include "session.h"
#include "canvasbridge.h"
#include "video/remotedecoder.h"

#include <Limelight.h>
#include <SDL.h>
#include <QString>

#ifdef HAVE_FFMPEG
#include "video/ffmpeg.h"
#endif

#ifdef HAVE_SLVIDEO
#include "video/slvid.h"
#endif

bool Session::chooseDecoder(StreamingPreferences::VideoDecoderSelection vds,
                            SDL_Window* window, int videoFormat, int width, int height,
                            int frameRate, bool enableVsync, bool enableFramePacing, bool testOnly,
                            IVideoDecoder*& chosenDecoder, bool lowLatency)
{
    DECODER_PARAMETERS params;

    // We should never have vsync enabled for test-mode.
    // It introduces unnecessary delay for renderers that may
    // block while waiting for a backbuffer swap.
    SDL_assert(!enableVsync || !testOnly);

    params.width = width;
    params.height = height;
    params.frameRate = frameRate;
    params.videoFormat = videoFormat;
    params.window = window;
    params.enableVsync = enableVsync;
    params.enableFramePacing = enableFramePacing;
    params.lowLatency = lowLatency;
    params.testOnly = testOnly;
    params.vds = vds;
    if (!testOnly && CanvasBridge::enabled()) {
        chosenDecoder = new RemoteVideoDecoder;
        if (chosenDecoder->initialize(&params)) return true;
        delete chosenDecoder; chosenDecoder = nullptr;
        return false;
    }

    SDL_LogInfo(SDL_LOG_CATEGORY_APPLICATION,
                "V-sync %s",
                enableVsync ? "enabled" : "disabled");

#ifdef HAVE_SLVIDEO
    chosenDecoder = new SLVideoDecoder(testOnly);
    if (chosenDecoder->initialize(&params)) {
        SDL_LogInfo(SDL_LOG_CATEGORY_APPLICATION,
                    "SLVideo video decoder chosen");
        return true;
    }
    else {
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,
                     "Unable to load SLVideo decoder");
        delete chosenDecoder;
        chosenDecoder = nullptr;
    }
#endif

#ifdef HAVE_FFMPEG
    chosenDecoder = new FFmpegVideoDecoder(testOnly);
    if (chosenDecoder->initialize(&params)) {
        SDL_LogInfo(SDL_LOG_CATEGORY_APPLICATION,
                    "FFmpeg-based video decoder chosen");
        return true;
    }
    else {
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,
                     "Unable to load FFmpeg decoder");
        delete chosenDecoder;
        chosenDecoder = nullptr;
    }
#endif

#if !defined(HAVE_FFMPEG) && !defined(HAVE_SLVIDEO)
#error No video decoding libraries available!
#endif

    // If we reach this, we didn't initialize any decoders successfully
    return false;
}

void Session::getDecoderInfo(SDL_Window* window,
                             bool& isHardwareAccelerated, bool& isFullScreenOnly,
                             bool& isHdrSupported, QSize& maxResolution)
{
    IVideoDecoder* decoder;

    // Since AV1 support on the host side is in its infancy, let's not consider
    // _only_ a working AV1 decoder to be acceptable and still show the warning
    // dialog indicating lack of hardware decoding support.

    // Try an HEVC Main10 decoder first to see if we have HDR support
    if (chooseDecoder(StreamingPreferences::VDS_FORCE_HARDWARE,
                      window, VIDEO_FORMAT_H265_MAIN10, 1920, 1080, 60,
                      false, false, true, decoder)) {
        isHardwareAccelerated = decoder->isHardwareAccelerated();
        isFullScreenOnly = decoder->isAlwaysFullScreen();
        isHdrSupported = decoder->isHdrSupported();
        maxResolution = decoder->getDecoderMaxResolution();
        delete decoder;

        return;
    }

    // Try an AV1 Main10 decoder next to see if we have HDR support
    if (chooseDecoder(StreamingPreferences::VDS_FORCE_HARDWARE,
                      window, VIDEO_FORMAT_AV1_MAIN10, 1920, 1080, 60,
                      false, false, true, decoder)) {
        // If we've got a working AV1 Main 10-bit decoder, we'll enable the HDR checkbox
        // but we will still continue probing to get other attributes for HEVC or H.264
        // decoders. See the AV1 comment at the top of the function for more info.
        isHdrSupported = decoder->isHdrSupported();
        delete decoder;
    }
    else {
        // If we found no hardware decoders with HDR, check for a renderer
        // that supports HDR rendering with software decoded frames.
        if (chooseDecoder(StreamingPreferences::VDS_FORCE_SOFTWARE,
                          window, VIDEO_FORMAT_H265_MAIN10, 1920, 1080, 60,
                          false, false, true, decoder) ||
            chooseDecoder(StreamingPreferences::VDS_FORCE_SOFTWARE,
                          window, VIDEO_FORMAT_AV1_MAIN10, 1920, 1080, 60,
                          false, false, true, decoder)) {
            isHdrSupported = decoder->isHdrSupported();
            delete decoder;
        }
        else {
            // We weren't compiled with an HDR-capable renderer or we don't
            // have the required GPU driver support for any HDR renderers.
            isHdrSupported = false;
        }
    }

    // Try a regular hardware accelerated HEVC decoder now
    if (chooseDecoder(StreamingPreferences::VDS_FORCE_HARDWARE,
                      window, VIDEO_FORMAT_H265, 1920, 1080, 60,
                      false, false, true, decoder)) {
        isHardwareAccelerated = decoder->isHardwareAccelerated();
        isFullScreenOnly = decoder->isAlwaysFullScreen();
        maxResolution = decoder->getDecoderMaxResolution();
        delete decoder;

        return;
    }

#if 0 // See AV1 comment at the top of this function
    if (chooseDecoder(StreamingPreferences::VDS_FORCE_HARDWARE,
                      window, VIDEO_FORMAT_AV1_MAIN8, 1920, 1080, 60,
                      false, false, true, decoder)) {
        isHardwareAccelerated = decoder->isHardwareAccelerated();
        isFullScreenOnly = decoder->isAlwaysFullScreen();
        maxResolution = decoder->getDecoderMaxResolution();
        delete decoder;

        return;
    }
#endif

    // If we still didn't find a hardware decoder, try H.264 now.
    // This will fall back to software decoding, so it should always work.
    if (chooseDecoder(StreamingPreferences::VDS_AUTO,
                      window, VIDEO_FORMAT_H264, 1920, 1080, 60,
                      false, false, true, decoder)) {
        isHardwareAccelerated = decoder->isHardwareAccelerated();
        isFullScreenOnly = decoder->isAlwaysFullScreen();
        maxResolution = decoder->getDecoderMaxResolution();
        delete decoder;

        return;
    }

    SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,
                 "Failed to find ANY working H.264 or HEVC decoder!");
}

Session::DecoderProbe Session::probeDecoder(SDL_Window* window,
    StreamingPreferences::VideoDecoderSelection vds, int videoFormat, int width, int height, int frameRate)
{
    const QString key = QString("%1/%2/%3/%4/%5/%6/%7").arg(quintptr(window)).arg(SDL_GetWindowDisplayIndex(window))
        .arg(int(vds)).arg(videoFormat).arg(width).arg(height).arg(frameRate);
    auto found = m_DecoderProbes.constFind(key);
    if (found != m_DecoderProbes.cend()) return found.value();
    DecoderProbe result;
    IVideoDecoder* decoder = nullptr;
    if (chooseDecoder(vds, window, videoFormat, width, height, frameRate, false, false, true, decoder)) {
        result.availability = decoder->isHardwareAccelerated() ? DecoderAvailability::Hardware : DecoderAvailability::Software;
        result.capabilities = decoder->getDecoderCapabilities();
        result.colorSpace = decoder->getDecoderColorspace();
        result.colorRange = decoder->getDecoderColorRange();
#ifdef Q_OS_LINUX
        if (CanvasBridge::enabled()) {
            // The shell's embedded Linux frontend is libplacebo, including
            // when the worker's capability probe selected VAAPI/EGL.
            result.colorSpace = COLORSPACE_REC_709;
            result.colorRange = COLOR_RANGE_FULL;
        }
#endif
        result.fullScreen = decoder->isAlwaysFullScreen();
        delete decoder;
        m_DecoderProbes.insert(key, result);
    }
    return result; // Transient failures are retried, not cached.
}

Session::DecoderAvailability Session::getDecoderAvailability(SDL_Window* window,
    StreamingPreferences::VideoDecoderSelection vds, int videoFormat, int width, int height, int frameRate)
{
    return probeDecoder(window, vds, videoFormat, width, height, frameRate).availability;
}

bool Session::populateDecoderProperties(SDL_Window* window)
{
    const auto probe = probeDecoder(window, m_Preferences->videoDecoderSelection,
                                    m_SupportedVideoFormats.first(), m_StreamConfig.width,
                                    m_StreamConfig.height, m_StreamConfig.fps);
    if (probe.availability == DecoderAvailability::None) return false;
    m_VideoCallbacks.capabilities = probe.capabilities;
    if (CanvasBridge::enabled()) m_VideoCallbacks.capabilities =
        (m_VideoCallbacks.capabilities & ~CAPABILITY_PULL_RENDERER) | CAPABILITY_DIRECT_SUBMIT;
    if (m_VideoCallbacks.capabilities & CAPABILITY_PULL_RENDERER) {
        // It is an error to pass a push callback when in pull mode
        m_VideoCallbacks.submitDecodeUnit = nullptr;
    }
    else {
        m_VideoCallbacks.submitDecodeUnit = drSubmitDecodeUnit;
    }

    {
        bool ok;

        m_StreamConfig.colorSpace = qEnvironmentVariableIntValue("COLOR_SPACE_OVERRIDE", &ok);
        if (ok) {
            SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION,
                        "Using colorspace override: %d",
                        m_StreamConfig.colorSpace);
        }
        else {
            m_StreamConfig.colorSpace = probe.colorSpace;
        }

        m_StreamConfig.colorRange = qEnvironmentVariableIntValue("COLOR_RANGE_OVERRIDE", &ok);
        if (ok) {
            SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION,
                        "Using color range override: %d",
                        m_StreamConfig.colorRange);
        }
        else {
            m_StreamConfig.colorRange = probe.colorRange;
        }
    }

    if (probe.fullScreen) {
        m_IsFullScreen = true;
    }

    return true;
}
