#!/usr/bin/env python3
"""Complete data-saver VideoToolbox callbacks before FFmpeg checks its queue.

The host links its pinned FFmpeg statically. vtlatency.h forwards the public
native encode API and completes the submitted PTS only inside the scoped host
encode call. No polling, second submission, FFmpeg flush or private codec ABI.
"""
from pathlib import Path
import sys

root = Path(sys.argv[1])

def patch(name, old, new):
    path = root / name
    source = path.read_text()
    if new in source:
        return
    if source.count(old) != 1:
        raise SystemExit(f'VideoToolbox latency anchor mismatch: {name}: {old[:80]!r}')
    path.write_text(source.replace(old, new))

patch('src/video.cpp', '#include "video.h"', '''#include "video.h"
#ifdef __APPLE__
  #include "deskport/macos/vtlatency.h"
  #include "deskport/macos/vtclock.h"
#endif''')
patch('src/video.cpp', '  class avcodec_encode_session_t: public encode_session_t {', '''  class avcodec_encode_session_t: public encode_session_t {
  public:
    bool deskport_complete_vt_frames = false;
#ifdef __APPLE__
    deskport::vt::FrameClock deskport_clock;
    std::int64_t deskport_last_submitted_pts = -1;
    int deskport_applied_min_qp = 0;
    bool deskport_recovery_idr_qp = false;
#endif''')
patch('src/video.cpp', '''    // send the frame to the encoder
    auto ret = avcodec_send_frame(ctx.get(), frame);''', '''#ifdef __APPLE__
    deskport::vt::ScopedFrameCompletion deskport_completion(session.deskport_complete_vt_frames);
    const bool deskport_vt_codec = ctx->codec &&
        (std::string_view(ctx->codec->name) == "h264_videotoolbox" ||
         std::string_view(ctx->codec->name) == "hevc_videotoolbox");
    const bool deskport_timed_vt = deskport_vt_codec &&
        (session.deskport_complete_vt_frames || session.deskport_clock.active());
    const bool deskport_quality_vt = deskport_vt_codec && session.deskport_complete_vt_frames;
    const auto deskport_now_us = (deskport_timed_vt || deskport_quality_vt)
        ? std::chrono::duration_cast<std::chrono::microseconds>(
              std::chrono::steady_clock::now().time_since_epoch()).count()
        : 0;
    bool deskport_current_produced = false;
    if (deskport_quality_vt) {
      const bool deskport_key = (frame->flags & AV_FRAME_FLAG_KEY) != 0;
      const auto deskport_qp = session.deskport_quality.requestedRange(
          deskport_key, deskport_now_us / 1000, frame_nr > 1 && deskport_key);
      if (session.deskport_quality.needsRange(deskport_qp)) {
        const bool deskport_qp_ok = (deskport_qp.minimum == session.deskport_quality.appliedMinimum())
            ? deskport::vt::applyQualityCeiling(deskport::vt::session(ctx.get()), deskport_qp.maximum)
            : deskport::vt::applyQualityRange(deskport::vt::session(ctx.get()), deskport_qp.minimum, deskport_qp.maximum);
        if (!deskport_qp_ok) {
          BOOST_LOG(error) << "VideoToolbox picture quality failed"; return -1;
        }
        session.deskport_quality.appliedRange(deskport_qp);
        BOOST_LOG(info) << "DeskPort live quality: min_qp=" << deskport_qp.minimum
                        << ", max_qp=" << deskport_qp.maximum
                        << ", strict=" << (deskport_qp.maximum < 51 ? "on" : "off");
      }
    } else if (deskport_vt_codec) {
      const bool deskport_recovery_key = frame_nr > 1 && (frame->flags & AV_FRAME_FLAG_KEY);
      if (deskport_recovery_key && session.deskport_applied_min_qp < deskport::kRecoveryIdrMinQp) {
        if (auto *deskport_vt = deskport::vt::session(ctx.get())) {
          if (deskport::vt::applyQualityFloor(deskport_vt, deskport::kRecoveryIdrMinQp)) {
            session.deskport_recovery_idr_qp = true;
          }
        }
      } else if (!deskport_recovery_key && session.deskport_recovery_idr_qp) {
        if (auto *deskport_vt = deskport::vt::session(ctx.get())) {
          if (deskport::vt::applyQualityFloor(deskport_vt, session.deskport_applied_min_qp)) {
            session.deskport_recovery_idr_qp = false;
          }
        }
      }
    }
    if (deskport_timed_vt) {
      const auto pts = session.deskport_clock.submit(deskport_now_us, frame_nr, ctx->time_base.num, ctx->time_base.den);
      if (!pts) { BOOST_LOG(error) << "Invalid VideoToolbox frame clock"; return -1; }
      frame->pts = *pts;
    }
    session.deskport_last_submitted_pts = std::max(session.deskport_last_submitted_pts, frame->pts);
#endif
    // send the frame to the encoder
    auto ret = avcodec_send_frame(ctx.get(), frame);''')
for call in ('    auto ret = avcodec_send_frame(ctx.get(), frame);',
             '      ret = avcodec_receive_packet(ctx.get(), av_packet);'):
    indent = call[:len(call) - len(call.lstrip())]
    patch('src/video.cpp', call, call + '''
#ifdef __APPLE__
''' + indent + '''if (deskport_completion.status() != noErr) {
''' + indent + '''  BOOST_LOG(error) << "VideoToolbox frame completion failed: " << deskport_completion.status();
''' + indent + '''  return -1;
''' + indent + '''}
#endif''')
patch('src/video.cpp', '''      if (ret == AVERROR(EAGAIN) || ret == AVERROR_EOF) {
        return 0;''', '''      if (ret == AVERROR(EAGAIN) || ret == AVERROR_EOF) {
#ifdef __APPLE__
        if (deskport_quality_vt) session.deskport_quality.completed(deskport_current_produced, deskport_now_us / 1000);
#endif
        return 0;''')
# Match recovery against native PTS, then restore the submitted frame ID before
# the existing capture timestamp, encoded-size and contiguous wire numbering.
patch('src/video.cpp', '''      if (session.deskport_keys.take(av_packet->pts) && !(av_packet->flags & AV_PKT_FLAG_KEY)) {
        BOOST_LOG(error) << "Encoder did not produce IDR frame when requested! Returned PTS="sv
                         << av_packet->pts << ", encoder="sv << ctx->codec->name;
      }''', '''      if (session.deskport_keys.take(av_packet->pts) && !(av_packet->flags & AV_PKT_FLAG_KEY)) {
        BOOST_LOG(error) << "Encoder did not produce IDR frame when requested! Returned PTS="sv
                         << av_packet->pts << ", encoder="sv << ctx->codec->name;
      }
#ifdef __APPLE__
      if (deskport_timed_vt) {
        const auto identity = session.deskport_clock.take(av_packet->pts);
        if (identity) {
          av_packet->pts = *identity;
        } else if (av_packet->pts > session.deskport_clock.rebasedBefore()) {
          BOOST_LOG(error) << "Unmapped VideoToolbox output timestamp"; return -1;
        }
        if (av_packet->pts == frame_nr) deskport_current_produced = true;
      }
#endif''')
# Only actual popped capture images arm the sharp first attempt. A conversion
# failure terminates this session before submission can consume the mark. Keep
# conversion anchors intact for the later data-saver admission/pending overlay.
# Recovery IDR requests do not pass through this captured-image branch.
patch('src/video.cpp', '''
          frame_timestamp = img->frame_timestamp;''', '''
          if (auto *avcodec_session = dynamic_cast<avcodec_encode_session_t *>(session.get())) {
            avcodec_session->deskport_quality.captured();
          }
          frame_timestamp = img->frame_timestamp;''')
# The two pinned revisions spell this cast differently; match only the unique
# avcodec factory, leaving its format/injection expression untouched. Only a
# data-saver session completes frames, rewrites PTS or bounds QP: normal and
# smart streaming keep FFmpeg's original asynchronous VideoToolbox path.
p = root / 'src/video.cpp'
source = p.read_text()
assignment = '    session->deskport_complete_vt_frames = config.deskport_saver;'
if assignment not in source:
    start = source.index('    auto session = std::make_unique<avcodec_encode_session_t>(')
    end = source.index('\n    );', start) + len('\n    );')
    source = source[:end] + '\n' + assignment + source[end:]
    p.write_text(source)
