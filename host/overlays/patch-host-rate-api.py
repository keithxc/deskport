#!/usr/bin/env python3
"""Live viewer bitrate ceiling on the authenticated loopback API (both pins).

Runs after patch-host-video-pause.py and uses the same lease validation. The
encoder thread reads the ceiling from deskport/common/ratecontrol.h.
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
        raise SystemExit(f'Rate API anchor mismatch: {name}: {old[:80]!r}')
    path.write_text(source.replace(old, new))

patch('src/confighttp.cpp', '#include "confighttp.h"', '#include "confighttp.h"\n#include "deskport/common/ratecontrol.h"\n#include <thread>')
patch('src/confighttp.cpp', '''        if (action == "video") {''', '''        if (action == "rate") {
          const auto ceiling = input.contains("ceilingKbps") && input["ceilingKbps"].is_number_integer()
            ? input["ceilingKbps"].get<long long>() : -1;
          // Optional data saver and game mode state; absent keeps the current one.
          const bool saver_valid = !input.contains("saver") || input["saver"].is_boolean();
          const bool game_valid = !input.contains("game") || input["game"].is_boolean();
          if (deskport_admission::lease.empty() || input.value("lease", "") != deskport_admission::lease ||
              ceiling < 500 || ceiling > 200000 || !saver_valid || !game_valid || rtsp_stream::session_count() > 1) {
            output["status"] = false; output["code"] = "unauthorized";
          } else {
            // Saver first: the encoder applies the ceiling with the saver's burst.
            const int permille = deskport::ceilingPermille(ceiling, deskport::requestedKbps.load());
            if (input.contains("saver")) {
              const bool next_saver = input["saver"].get<bool>();
              deskport::liveSaver = next_saver ? 1 : 0;
              if (next_saver && !input.contains("game")) deskport::liveGame = 0;
              output["saver"] = next_saver;
            }
            if (input.contains("game")) {
              const bool next_game = input["game"].get<bool>();
              deskport::liveGame = (next_game && deskport::liveSaver.load() != 1) ? 1 : 0;
              output["game"] = next_game;
            }
            deskport::liveCeilingPermille = permille;
            deskport::cadenceControls.notify();
            const int saver = deskport::liveSaver.load();
            const int game = saver ? 0 : deskport::liveGame.load();
            output["status"] = true;
            output["ceilingKbps"] = ceiling;
            // The old capability describes the previous target. Wait briefly
            // for encoder initialization and the encode thread's acknowledgment;
            // fixed backends publish liveEncoder == -1 and return at once.
            // A stalled/paused encoder safely uses the existing reconnect
            // fallback instead of claiming a queued change is applied.
            const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(250);
            while (rtsp_stream::session_count() == 1 && deskport::liveEncoder.load() != -1 &&
                   (deskport::liveEncoder.load() != 1 || deskport::appliedCeilingPermille.load() != permille ||
                    deskport::appliedSaver.load() != saver || deskport::appliedGame.load() != game) &&
                   std::chrono::steady_clock::now() < deadline)
              std::this_thread::sleep_for(std::chrono::milliseconds(5));
            output["live"] = deskport::liveEncoder.load() == 1 && deskport::appliedCeilingPermille.load() == permille &&
                deskport::appliedSaver.load() == saver && deskport::appliedGame.load() == game;
          }
        } else if (action == "video") {''')
