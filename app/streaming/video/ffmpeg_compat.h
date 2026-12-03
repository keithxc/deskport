#pragma once

extern "C" {
#include <libavcodec/avcodec.h>
}

inline const AVPixelFormat* deskportCodecPixelFormats(const AVCodec* decoder)
{
    if (!decoder) {
        return nullptr;
    }
#if LIBAVCODEC_VERSION_INT >= AV_VERSION_INT(61, 13, 100)
    const AVPixelFormat* formats = nullptr;
    int count = 0;
    if (avcodec_get_supported_config(nullptr, decoder, AV_CODEC_CONFIG_PIX_FORMAT, 0,
                                     reinterpret_cast<const void**>(&formats), &count) < 0 ||
        !formats || count <= 0) {
        return nullptr;
    }
    return formats;
#else
    return decoder->pix_fmts;
#endif
}
