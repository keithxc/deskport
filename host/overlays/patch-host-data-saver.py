#!/usr/bin/env python3
"""Data saver cadence and FEC on both pinned host revisions (after remote-rate).

The viewer's data saver state comes from the launch request and then from the
optional `saver` field of video-rate (deskport::liveSaver). While it is on, the
encoder spends few frames on unchanged or slowly changing content and small
frames carry one parity shard on a clean link. See host/common/framecadence.h.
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
        raise SystemExit(f'Data saver anchor mismatch: {name}: {old[:80]!r}')
    path.write_text(source.replace(old, new))

# Launch state; a later video-rate command may change it.
patch('src/rtsp.cpp', '''      deskport::liveCeilingPermille = deskport::ceilingPermille(session.deskport_rate_cap, configuredBitrateKbps);''', '''      deskport::liveCeilingPermille = deskport::ceilingPermille(session.deskport_rate_cap, configuredBitrateKbps);
      deskport::liveSaver = session.deskport_saver ? 1 : 0;
      deskport::liveGame = (session.deskport_game && !session.deskport_saver) ? 1 : 0;''')

# Asynchronous encoder (VideoToolbox and other FFmpeg encoders).
# Saver and game mode are explicit session policies even when automatic
# streaming is disabled.
patch('src/video.cpp', '''    const bool smart = config.deskport_smart;''', '''    const bool smart = config.deskport_smart || config.deskport_saver || config.deskport_game;''')

# A capture lifecycle tick must not broadcast an old picture as new content.
# Retain one real image for encoders joining an idle shared capture, and release it
# immediately when capture exits so display reinitialization cannot wait on it.
patch('src/video.cpp', '''      auto push_captured_image_callback = [&](std::shared_ptr<platf::img_t> &&img, bool frame_captured) -> bool {
        KITTY_WHILE_LOOP''', '''      std::shared_ptr<platf::img_t> deskport_latest_image;
      auto push_captured_image_callback = [&](std::shared_ptr<platf::img_t> &&img, bool frame_captured) -> bool {
        if (frame_captured && img) deskport_latest_image = img;
        KITTY_WHILE_LOOP''')
patch('src/video.cpp', '''          capture_ctxs.emplace_back(std::move(*capture_ctx_queue->pop()));''', '''          capture_ctxs.emplace_back(std::move(*capture_ctx_queue->pop()));
          if (deskport_latest_image) capture_ctxs.back().images->raise(deskport_latest_image);''')
patch('src/video.cpp', '''      auto status = disp->capture(push_captured_image_callback, pull_free_image_callback, &display_cursor);

      if (artificial_reinit''', '''      auto status = disp->capture(push_captured_image_callback, pull_free_image_callback, &display_cursor);
      deskport_latest_image.reset();

      if (artificial_reinit''')

# Optional capture damage hint (-1 = unknown, 0 = large, 1 = small local damage).
patch('src/platform/common.h', '''    std::int32_t row_pitch {};''', '''    std::int32_t row_pitch {};
    int deskport_damage_hint {-1};''')
macos_display_path = root / 'src/platform/macos/display.mm'
if macos_display_path.is_file() and 'src/deskport/macos/screen-video.h' in macos_display_path.read_text():
    patch('src/platform/macos/display.mm', '''        img_out->pixel_pitch = img_out->row_pitch / img_out->width;''', '''        img_out->pixel_pitch = img_out->row_pitch / img_out->width;
        img_out->deskport_damage_hint = DPSampleSmallDamageHint(sampleBuffer);''')

patch('src/video.cpp', '''    deskport::KeyframeGate deskport_key_gate;''', '''    deskport::KeyframeGate deskport_key_gate;
    deskport::SaverGate deskport_saver_gate;
    deskport::SaverAmbient deskport_ambient;
    int deskport_last_damage_hint = -1;
    bool deskport_saver_pending = false;
    bool deskport_fast_refine = false;
    std::int64_t deskport_change_candidate_ms = -1;
    deskport::SaverRefinement deskport_refinement;''')

# Encoded picture size for the saver's refinement decision (both encoder paths).
patch('src/video.cpp', '''      if (av_packet && av_packet->pts == frame_nr) {
        packet->frame_timestamp = frame_timestamp;''', '''      if (av_packet && av_packet->pts == frame_nr) {
        deskport::lastEncodedFrame = {frame_nr, av_packet->size};
        packet->frame_timestamp = frame_timestamp;''')
patch('src/video.cpp', '''    auto packet = std::make_unique<packet_raw_generic>(std::move(encoded_frame.data), encoded_frame.frame_index, encoded_frame.idr);''', '''    deskport::lastEncodedFrame = {std::int64_t(encoded_frame.frame_index), int(encoded_frame.data.size())};
    auto packet = std::make_unique<packet_raw_generic>(std::move(encoded_frame.data), encoded_frame.frame_index, encoded_frame.idr);''')

# A saver change starts refinement only once its picture encodes larger than a
# small update; the decision waits for the encode, including a gated picture.
# Refreshes then continue until consecutive duplicates meet the size heuristic.
patch('src/video.cpp', '''          deskport_last_change_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
              std::chrono::steady_clock::now().time_since_epoch()).count();
          if (session->convert(*img)) {''', '''          const auto deskport_captured_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
              std::chrono::steady_clock::now().time_since_epoch()).count();
          (deskport_saving ? deskport_change_candidate_ms : deskport_last_change_ms) = deskport_captured_ms;
          if (session->convert(*img)) {''')
video_src = (root / 'src/video.cpp').read_text()
if 'deskport_tail_completion' not in video_src:
    patch('src/video.cpp', '''      last_encoded = std::chrono::steady_clock::now();
      if (encode(frame_nr++, *session, packets, channel_data, frame_timestamp)) {''', '''#ifdef __APPLE__
      deskport::vt::ScopedFrameCompletion deskport_tail_completion(!images->peek());
#endif
      last_encoded = std::chrono::steady_clock::now();
      if (encode(frame_nr++, *session, packets, channel_data, frame_timestamp)) {''')
patch('src/video.cpp', '''      if (encode(frame_nr++, *session, packets, channel_data, frame_timestamp)) {
        BOOST_LOG(error) << "Could not encode video packet"sv;
        return;
      }''', '''      if (encode(frame_nr++, *session, packets, channel_data, frame_timestamp)) {
        BOOST_LOG(error) << "Could not encode video packet"sv;
        return;
      }
      const int deskport_bytes = deskport::encodedBytes(frame_nr - 1);
      auto *deskport_avcodec_session = dynamic_cast<avcodec_encode_session_t *>(session.get());
      if (deskport_change_candidate_ms >= 0) {
        const bool deskport_enc_interactive = deskport_change_candidate_ms < boost.untilMs;
        const bool deskport_has_damage = deskport_last_damage_hint >= 0;
        const bool deskport_small_damage = deskport_last_damage_hint == 1;
        if (deskport_saving) {
          deskport_ambient.encoded(deskport_enc_interactive, deskport_bytes, deskport_has_damage, deskport_small_damage);
        }
        if (deskport_avcodec_session) {
          const auto deskport_encoded_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
              std::chrono::steady_clock::now().time_since_epoch()).count();
          deskport_avcodec_session->deskport_quality.noteEncoded(deskport_bytes, deskport_encoded_ms);
        }
        const bool deskport_motion_refine = deskport_avcodec_session &&
            deskport_avcodec_session->deskport_quality.needsMotionRefine();
        const bool deskport_skip_refine = deskport_saving && !deskport_motion_refine &&
            deskport_ambient.suppressRefinement(deskport_enc_interactive, deskport_bytes, deskport_has_damage, deskport_small_damage);
        if (!deskport_skip_refine) {
          deskport_refinement.changed(deskport_change_candidate_ms, deskport_motion_refine ? -1 : deskport_bytes);
        }
        deskport_change_candidate_ms = -1;
        deskport_fast_refine = deskport_saving && !deskport_skip_refine &&
            deskport_bytes >= 0 &&
            (deskport_motion_refine || deskport_bytes > deskport::kSaverConvergedBytes) &&
            deskport_bytes <= deskport::saverFastRefineMaxBytes(deskport_applied_rate.kbps);
      } else {
        if (deskport_avcodec_session && deskport_bytes >= 0) {
          const auto deskport_encoded_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
              std::chrono::steady_clock::now().time_since_epoch()).count();
          deskport_avcodec_session->deskport_quality.noteEncoded(deskport_bytes, deskport_encoded_ms);
        }
        const bool deskport_pending_refine = deskport_avcodec_session &&
            deskport_avcodec_session->deskport_quality.pendingRefine();
        deskport_refinement.refreshed(deskport_bytes, deskport_pending_refine);
        deskport_fast_refine = false;
      }''')
# A recovery key frame refines like a large change.
patch('src/video.cpp', '''        if (requested_idr_frame) deskport_last_change_ms = deskport_key_ms;''', '''        if (requested_idr_frame) {
          deskport_last_change_ms = deskport_key_ms;
          deskport_ambient.reset();
          deskport_last_damage_hint = -1;
          deskport_refinement.changed(deskport_key_ms);
          deskport_change_candidate_ms = deskport_key_ms;
        }''')
patch('src/video.cpp', '''      if (smart) {
        if (auto event = activity->pop(0ms)) boost = *event;''', '''      const bool deskport_saving = smart && deskport::liveSaver.load() == 1;
      const bool deskport_game = smart && !deskport_saving && deskport::liveGame.load() == 1;
      if (smart) {
        if (auto event = activity->pop(0ms)) boost = *event;''')
patch('src/video.cpp', '''        const int fps = std::max(deskport::activityFrameRate(boost, absolute_ms, policy.frameRate(now_us / 1000)),
                                 deskport::refineFrameRate(absolute_ms, deskport_last_change_ms, policy.frameRate(now_us / 1000)));''', '''        const int deskport_ceiling_fps = policy.frameRate(now_us / 1000, deskport_game);
        const int fps = deskport_saving
            ? deskport::saverFrameRate(absolute_ms, deskport_refinement.active(absolute_ms), boost, deskport_ceiling_fps)
            : deskport_game
            ? deskport_ceiling_fps
            : std::max(deskport::activityFrameRate(boost, absolute_ms, deskport_ceiling_fps),
                       deskport::refineFrameRate(absolute_ms, deskport_last_change_ms, deskport_ceiling_fps));''')
patch('src/video.cpp', '''        if (config.deskport_saver && fps <= 1) max_frametime = std::chrono::duration<double, std::milli>(5000.0);''', '''        if (deskport_saving && fps <= 1) max_frametime = std::chrono::duration<double, std::milli>(double(deskport::kSaverIdleMs));
        else if (!deskport_saving && fps >= 15) max_frametime = std::chrono::duration<double, std::milli>(1000.0 / fps + 4.0);''')
patch('src/video.cpp', '''          if (!policy.admit(captured_us, requested_idr_frame)) {
            const auto ready = smart_start + std::chrono::microseconds(policy.readyUs(captured_us));''', '''          if (!policy.admit(captured_us, requested_idr_frame || deskport_invalidation_wake, deskport_game)) {
            const auto ready = smart_start + std::chrono::microseconds(policy.readyUs(captured_us, deskport_game));''')
# Content frames: most images arrive while the loop waits in pop(), so the gate
# applies after a pop. A denied image is still converted (the encoder input holds
# the latest picture) and is sent as soon as the gate opens.
patch('src/video.cpp', '''          if (session->convert(*img)) {
            BOOST_LOG(error) << "Could not convert image"sv;
            return;
          }
        } else if (!images->running()) {
          break;
        } else if (smart && !requested_idr_frame''', '''          if (session->convert(*img)) {
            BOOST_LOG(error) << "Could not convert image"sv;
            return;
          }
          const auto deskport_saver_us = std::chrono::duration_cast<std::chrono::microseconds>(
              std::chrono::steady_clock::now() - smart_start).count();
          const bool deskport_interactive = deskport_captured_ms < boost.untilMs;
          deskport_last_damage_hint = img->deskport_damage_hint;
          if (deskport_saving) {
            deskport_ambient.captured(deskport_interactive, img->deskport_damage_hint >= 0, img->deskport_damage_hint == 1);
            if (auto *deskport_avcodec_cap = dynamic_cast<avcodec_encode_session_t *>(session.get())) {
              deskport_avcodec_cap->deskport_quality.noteMotion(
                  deskport_captured_ms, deskport_interactive, img->deskport_damage_hint == 1);
            }
          }
          if (deskport_saving && !deskport_saver_gate.admit(deskport_saver_us, requested_idr_frame, deskport_interactive,
                                                            deskport_ambient.active(deskport_interactive))) {
            deskport_saver_pending = true;
            continue;
          }
          deskport_saver_pending = false;
        } else if (!images->running()) {
          break;
        } else if (deskport_saving && deskport_saver_pending &&
                   deskport_saver_gate.admit(std::chrono::duration_cast<std::chrono::microseconds>(
                       std::chrono::steady_clock::now() - smart_start).count(), false, deskport_key_ms < boost.untilMs,
                       deskport_ambient.active(deskport_key_ms < boost.untilMs))) {
          deskport_saver_pending = false; // the held picture goes out now
        } else if (deskport_saving && !deskport_saver_pending && deskport_fast_refine &&
                   std::chrono::steady_clock::now() - last_encoded >= std::chrono::milliseconds(deskport::kSaverFastRefineMs)) {
          // One fast-settle sharpen pass after content stops changing.
        } else if (deskport_invalidation_wake) {
          // Non-saver reference invalidation already queued an encoder IDR;
          // encode immediately rather than waiting for the idle timer.
        } else if (smart && !requested_idr_frame''')

# Synchronous encoder (VAAPI and other shared-capture encoders).
patch('src/video.cpp', '''          if (ctx->config.deskport_smart) {''', '''          if (ctx->config.deskport_smart || ctx->config.deskport_game || deskport::liveSaver.load() == 1 || deskport::liveGame.load() == 1) {''')
patch('src/video.cpp', '''            const int floor = cadence.floor(now_us);''', '''            cadence.saver = deskport::liveSaver.load() == 1;
            cadence.game = !cadence.saver && (deskport::liveGame.load() == 1 || ctx->config.deskport_game);
            const int floor = cadence.floor(now_us);''')
patch('src/video.cpp', '''            const int ceiling = cadence.policy.frameRate(now_us / 1000);''', '''            const int ceiling = cadence.policy.frameRate(now_us / 1000, cadence.game && !cadence.saver);''')
patch('src/video.cpp', '''          if (deskport::pipewireControlTicks && !ctx->config.deskport_smart && deskport::liveSaver.load() != 1 &&''', '''          if (deskport::pipewireControlTicks && !ctx->config.deskport_smart && !ctx->config.deskport_game && deskport::liveSaver.load() != 1 && deskport::liveGame.load() != 1 &&''')
patch('src/video.cpp', '''            const auto ready_us = ctx->config.deskport_smart || deskport::liveSaver.load() == 1''', '''            const auto ready_us = ctx->config.deskport_smart || ctx->config.deskport_game || deskport::liveSaver.load() == 1 || deskport::liveGame.load() == 1''')
patch('src/video.cpp', '''          if (encode(ctx->frame_nr++, *pos->session, ctx->packets, ctx->channel_data, frame_timestamp)) {
            BOOST_LOG(error) << "Could not encode video packet"sv;
            ctx->shutdown_event->raise(true);

            continue;
          }''', '''          if (encode(ctx->frame_nr++, *pos->session, ctx->packets, ctx->channel_data, frame_timestamp)) {
            BOOST_LOG(error) << "Could not encode video packet"sv;
            ctx->shutdown_event->raise(true);

            continue;
          }
          if (pos->deskport_cadence) pos->deskport_cadence->encoded(deskport::encodedBytes(ctx->frame_nr - 1));''')

# FEC: remember the last unrecoverable block and relax the parity minimum.
# Also record mid-stream recovery IDR requests (after video starts) so mobile
# clients that recover via IDR without 0x5502 FEC reports still activate the
# temporary FEC boost and restore saver parity on lossy links.
patch('src/stream.cpp', '''    std::atomic<int> deskport_remote {-1};''', '''    std::atomic<int> deskport_remote {-1};
    std::atomic<bool> deskport_video_started {false};
    std::atomic<std::int64_t> deskport_unrecoverable_ms {-deskport::kSaverCleanMs};''')
patch('src/stream.cpp', '''          session->deskport_remote.store(remote ? 1 : 0, std::memory_order_relaxed);''', '''          session->deskport_remote.store(remote ? 1 : 0, std::memory_order_relaxed);
          session->deskport_video_started.store(true, std::memory_order_relaxed);''')
patch('src/stream.cpp', '''      session->video.idr_events->raise(true);''', '''      if (session->deskport_video_started.load(std::memory_order_relaxed)) {
        session->deskport_unrecoverable_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now().time_since_epoch()).count();
      }
      session->video.idr_events->raise(true);''')
patch('src/stream.cpp', '''        session->mail->event<int>("deskport_congestion")->raise(1);''', '''        session->mail->event<int>("deskport_congestion")->raise(1);
        session->deskport_unrecoverable_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now().time_since_epoch()).count();''')
patch('src/stream.cpp', '''      auto fecPercentage = config::stream.fec_percentage;''', '''      auto fecPercentage = deskport::adaptiveFecPercentage(
          deskport::liveGame.load() == 1, deskport::liveSaver.load() == 1,
          config::stream.fec_percentage,
          std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count(),
          session->deskport_unrecoverable_ms.load());''')
patch('src/stream.cpp', '''session->config.minRequiredFecPackets''', '''deskport::saverMinParity(deskport::liveSaver.load() == 1, session->config.minRequiredFecPackets,
              std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count(),
              session->deskport_unrecoverable_ms.load(),
              deskport::liveGame.load() == 1)''')
patch('src/stream.cpp', '''        const bool deskport_saver_throttle = session->deskport_pace_constrained ||
            session->deskport_pace_rtt_ms.load(std::memory_order_relaxed) >= 40;''', '''        const bool deskport_saver_throttle = session->deskport_pace_constrained ||
            session->deskport_pace_rtt_ms.load(std::memory_order_relaxed) >= 40 ||
            (std::chrono::duration_cast<std::chrono::milliseconds>(
                 std::chrono::steady_clock::now().time_since_epoch()).count() -
             session->deskport_unrecoverable_ms.load() < deskport::kSaverCleanMs);''')

# Only saver knows about the pending converted picture. The common smart
# overlay already owns the event-driven wait and its stable pause anchors.
patch('src/video.cpp', '''        auto deadline = last_encoded + std::chrono::duration_cast<std::chrono::steady_clock::duration>(max_frametime);
''', '''        auto deadline = last_encoded + std::chrono::duration_cast<std::chrono::steady_clock::duration>(max_frametime);
        if (deskport_invalidation_wake) deadline = last_encoded;
        if (deskport_saving && deskport_saver_pending) {
          const auto pending_us = std::chrono::duration_cast<std::chrono::microseconds>(
              std::chrono::steady_clock::now() - smart_start).count();
          const auto pending_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
              std::chrono::steady_clock::now().time_since_epoch()).count();
          deadline = std::min(deadline, smart_start + std::chrono::microseconds(
              deskport_saver_gate.readyUs(pending_us, pending_ms < boost.untilMs,
                                          deskport_ambient.active(pending_ms < boost.untilMs))));
        }
        if (deskport_saving && !deskport_saver_pending && deskport_fast_refine) {
          deadline = std::min(deadline, last_encoded + std::chrono::milliseconds(deskport::kSaverFastRefineMs));
        }
''')

# Transmit the final padded data shard of each FEC block without trailing zero
# bytes on the wire. Reed-Solomon parity was already encoded over the full
# zero-padded blocksize, and moonlight-common-c's RtpVideoQueue zero-pads any
# short data packet locally before RS reconstruction.
patch('src/stream.cpp', '''          size_t next_shard_to_send = 0;''', '''          size_t next_shard_to_send = 0;
          const size_t deskport_tail_rem = current_payload.size() % blocksize;
          const bool deskport_unpadded_tail = deskport_tail_rem > sizeof(video_packet_raw_t) &&
              deskport_tail_rem < size_t(blocksize) && shards.data_shards > 0;
          const size_t deskport_tail_shard = deskport_unpadded_tail ? (shards.data_shards - 1) : size_t(-1);''')
patch('src/stream.cpp', '''              session->video.cipher->encrypt(std::string_view {(char *) inspect, (size_t) blocksize}, prefix->tag, (uint8_t *) inspect, &iv);''', '''              const size_t deskport_shard_len = (deskport_unpadded_tail && size_t(x) == deskport_tail_shard)
                  ? deskport_tail_rem : size_t(blocksize);
              session->video.cipher->encrypt(std::string_view {(char *) inspect, deskport_shard_len}, prefix->tag, (uint8_t *) inspect, &iv);''')
stream_src = (root / 'src/stream.cpp').read_text()
if 'x + 1 == shards.size() ||\n                (deskport_unpadded_tail && size_t(x) == deskport_tail_shard)) {' not in stream_src:
    if 'if (x - next_shard_to_send + 1 >= send_batch_size ||\n                x + 1 == shards.size()) {' in stream_src:
        patch('src/stream.cpp', '''            if (x - next_shard_to_send + 1 >= send_batch_size ||
                x + 1 == shards.size()) {''', '''            if (x - next_shard_to_send + 1 >= send_batch_size ||
                x + 1 == shards.size() ||
                (deskport_unpadded_tail && size_t(x) == deskport_tail_shard)) {''')
    else:
        patch('src/stream.cpp', '''            if (x - next_shard_to_send + 1 >= send_batch_size || x + 1 == shards.size()) {''', '''            if (x - next_shard_to_send + 1 >= send_batch_size || x + 1 == shards.size() ||
                (deskport_unpadded_tail && size_t(x) == deskport_tail_shard)) {''')
patch('src/stream.cpp', '''              size_t current_batch_size = x - next_shard_to_send + 1;
              batch_info.block_offset = next_shard_to_send;
              batch_info.block_count = current_batch_size;

              frame_send_batch_latency_logger.first_point_now();
              // Use a batched send if it's supported on this platform
              if (!platf::send_batch(batch_info)) {
                // Batched send is not available, so send each packet individually
                BOOST_LOG(verbose) << "Falling back to unbatched send"sv;
                for (auto y = 0; y < current_batch_size; y++) {
                  auto send_info = platf::send_info_t {
                    shards.prefix(next_shard_to_send + y),
                    shards.prefixsize,
                    shards.data(next_shard_to_send + y),
                    shards.blocksize,
                    (uintptr_t) sock.native_handle(),
                    peer_address,
                    session->video.peer.port(),
                    session->localAddress,
                  };

                  platf::send(send_info);
                }
              }
              frame_send_batch_latency_logger.second_point_now_and_log();''', '''              size_t current_batch_size = x - next_shard_to_send + 1;
              const bool deskport_send_short_tail = deskport_unpadded_tail && size_t(x) == deskport_tail_shard;
              const size_t deskport_full_batch = deskport_send_short_tail ? (current_batch_size - 1) : current_batch_size;

              frame_send_batch_latency_logger.first_point_now();
              if (deskport_full_batch > 0) {
                batch_info.block_offset = next_shard_to_send;
                batch_info.block_count = deskport_full_batch;
                // Use a batched send if it's supported on this platform
                if (!platf::send_batch(batch_info)) {
                  // Batched send is not available, so send each packet individually
                  BOOST_LOG(verbose) << "Falling back to unbatched send"sv;
                  for (size_t y = 0; y < deskport_full_batch; y++) {
                    auto send_info = platf::send_info_t {
                      shards.prefix(next_shard_to_send + y),
                      shards.prefixsize,
                      shards.data(next_shard_to_send + y),
                      shards.blocksize,
                      (uintptr_t) sock.native_handle(),
                      peer_address,
                      session->video.peer.port(),
                      session->localAddress,
                    };

                    platf::send(send_info);
                  }
                }
              }
              if (deskport_send_short_tail) {
                auto send_info = platf::send_info_t {
                  shards.prefix(x),
                  shards.prefixsize,
                  shards.data(x),
                  deskport_tail_rem,
                  (uintptr_t) sock.native_handle(),
                  peer_address,
                  session->video.peer.port(),
                  session->localAddress,
                };
                platf::send(send_info);
              }
              frame_send_batch_latency_logger.second_point_now_and_log();''')

# Keep Linux RADV Vulkan bounded VBR enabled in game mode too, and disable
# PipeWire redundant-frame suppression while game mode requests continuous fps.
if 'deskport::rateControl(config.deskport_smart,' in (root / 'src/video.cpp').read_text():
    patch('src/video.cpp', 'deskport::rateControl(config.deskport_smart,',
          'deskport::rateControl(config.deskport_smart || config.deskport_game,')
pipewire_path = root / 'src/platform/linux/pipewire.cpp'
if pipewire_path.is_file() and 'deskport_smart = config.deskport_smart || config.deskport_saver;' in pipewire_path.read_text():
    patch('src/platform/linux/pipewire.cpp', '#include "src/deskport/common/smartstream.h"',
          '#include "src/deskport/common/smartstream.h"\n#include "src/deskport/common/ratecontrol.h"')
    patch('src/platform/linux/pipewire.cpp', 'deskport_smart = config.deskport_smart || config.deskport_saver;',
          'deskport_smart = config.deskport_smart || config.deskport_saver || config.deskport_game;')
    patch('src/platform/linux/pipewire.cpp', '''      if (deskport_smart && last_seq && img->seq && *img->seq == *last_seq + 1 &&
          img->pw_damage.has_value() && !*img->pw_damage) {''', '''      const bool deskport_game = deskport::liveGame.load() == 1 && deskport::liveSaver.load() != 1;
      if (deskport_smart && !deskport_game && last_seq && img->seq && *img->seq == *last_seq + 1 &&
          img->pw_damage.has_value() && !*img->pw_damage) {''')
