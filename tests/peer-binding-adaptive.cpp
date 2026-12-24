#include "peer-binding.h"

void PeerBinding::adaptiveDisplayRequiresPinnedApprovedExclusiveController() {
        QTemporaryDir dir;
        const auto aCert = credential("TEST_CERT_A"), bCert = credential("TEST_CERT_B"), cCert = credential("TEST_CERT_C");
        const auto fp = QString::fromLatin1(QSslCertificate(aCert).digest(QCryptographicHash::Sha256).toHex());
        QDir().mkpath(dir.path()+"/binding");
        QVERIFY(PeerStore::write(dir.path()+"/binding/peers.json", {{"version", 1}, {"peers", QJsonObject{
            {fp, QJsonObject{{"ready", true}, {"granted", true}}}}}}));
        HostManager host(nullptr, dir.path()+"/host");
        PeerManager server(&host, bCert, credential("TEST_KEY_B"), dir.path()+"/binding", 0, QHostAddress::LocalHost);
        const auto hostPath = dir.path()+"/host/";
        QFile gate(hostPath+"management-start-gated");
        QVERIFY(gate.open(QIODevice::WriteOnly)); gate.close();
        host.start(2560, 1440);
        QTRY_VERIFY_WITH_TIMEOUT(host.adaptiveDisplayAvailable() && QFile::exists(hostPath+"host-started"), 5000);
        // QProcess::started advertises display availability before the fake
        // host's pinned HTTPS management endpoint can admit a controller.
        QVERIFY(!QFile::exists(hostPath+"management-ready"));
        QJsonObject management;
        bool managementFinished = false;
        auto inspectManagement = [&] {
            managementFinished = false;
            host.sessionControl({}, &host, [&](QJsonObject reply) {
                management = std::move(reply); managementFinished = true;
            });
        };
        inspectManagement();
        QTRY_VERIFY_WITH_TIMEOUT(managementFinished, 5000);
        QVERIFY(!management["status"].toBool());
        QCOMPARE(management["code"].toString(), QString("unavailable"));
        QFile release(hostPath+"management-release");
        QVERIFY(release.open(QIODevice::WriteOnly)); release.close();
        QTRY_VERIFY_WITH_TIMEOUT(QFile::exists(hostPath+"management-ready"), 5000);
        QVERIFY(!QFile::exists(hostPath+"management-gate-timed-out"));
        inspectManagement();
        QTRY_VERIFY_WITH_TIMEOUT(managementFinished, 5000);
        QVERIFY(management["status"].toBool());
        QCOMPARE(management["version"].toInt(), 1);
        QCOMPARE(management["snapshot"].toString(), QString("0:0"));
        QVERIFY(management["sessions"].isDouble());
        QCOMPARE(management["sessions"].toInt(), 0);
        QVERIFY(management["reserved"].isBool());
        QVERIFY(!management["reserved"].toBool());
        QSignalSpy resized(&host, &HostManager::displayResized), approval(&server, &PeerManager::incomingRequest);
        int progressCalls = 0;
        auto resize = [&](AdaptiveDisplay& channel, QSize size, bool takeover = false) {
            std::atomic<int> frames {0};
            auto result = std::async(std::launch::async, [&] { return channel.resize(size, 2, [&] { ++frames; }, [takeover] { return takeover; }); });
            QElapsedTimer timer; timer.start();
            while (result.wait_for(std::chrono::milliseconds(0)) != std::future_status::ready && timer.elapsed() < 11000) QTest::qWait(10);
            const bool connected = result.get();
            progressCalls = frames.load();
            return connected;
        };
        auto resizeFailure = [](AdaptiveDisplay& channel) {
            return QString("Resize failed: topologyError=%1, failed=%2")
                .arg(channel.topologyError()).arg(channel.failed());
        };
        {
            AdaptiveDisplay wrongPin("127.0.0.1", server.port(), QSslCertificate(cCert), aCert, credential("TEST_KEY_A"));
            QVERIFY(!resize(wrongPin, QSize(1920, 1080)));
        }
        QTRY_VERIFY(!server.busy());
        {
            AdaptiveDisplay unknown("127.0.0.1", server.port(), QSslCertificate(bCert), cCert, credential("TEST_KEY_C"));
            QVERIFY(!resize(unknown, QSize(1920, 1080)));
            unknown.cancel(true);
            QVERIFY(!unknown.retryable()); // Sleep cannot create an admission.
        }
        QTRY_VERIFY(!server.busy());
        QCOMPARE(resized.size(), 0); QCOMPARE(approval.size(), 0);
        {
            AdaptiveDisplay channel("127.0.0.1", server.port(), QSslCertificate(bCert), aCert, credential("TEST_KEY_A"));
            QVERIFY2(resize(channel, QSize(1920, 1080)), qPrintable(resizeFailure(channel)));
            QVERIFY2(progressCalls > 0, "Resize wait must keep the loading UI alive");
            QCOMPARE(resized.size(), 1); QVERIFY(host.running()); QVERIFY(!server.busy());
            QVERIFY(!server.canReleaseClientFullscreen()); // a windowed client has nothing to leave
            channel.setFullScreen(true);
            QVERIFY2(resize(channel, QSize(1600, 900)), qPrintable(resizeFailure(channel)));
            QVERIFY2(progressCalls > 0, "Resize wait must keep the loading UI alive");
            QVERIFY(server.canReleaseClientFullscreen());
            server.releaseClientFullscreen();
            bool receivedWindowCommand = false;
            QTRY_VERIFY_WITH_TIMEOUT((receivedWindowCommand = receivedWindowCommand || channel.takeLeaveFullscreen()), 1500);
            QVERIFY(!channel.failed());
            QVERIFY(!channel.resumeToken().isEmpty());
            // Let the worker enter its long condition wait before submitting again.
            QTest::qWait(150);
            QElapsedTimer wakeLatency; wakeLatency.start();
            QTcpServer newEntry; QVERIFY(newEntry.listen(QHostAddress::LocalHost,0));
            const int nextEntry=newEntry.serverPort(); newEntry.close();
            QVERIFY(server.setConnectionPort(nextEntry));
            // The existing authenticated display-control channel survives a port change.
            QVERIFY2(resize(channel, QSize(2560, 1440)), qPrintable(resizeFailure(channel)));
            QVERIFY2(progressCalls > 0, "Resize wait must keep the loading UI alive");
            QCOMPARE(resized.size(), 3); QVERIFY(host.running());
            QVERIFY(wakeLatency.elapsed() < 2000); // Must wake on work, not the 5 s heartbeat.
            // Geometry is opt-in. Legacy desktop leases must still receive a
            // display-pong as their next message, never unsolicited caret data.
            emit host.caretChanged({{"valid",true},{"x",0.25},{"y",0.75}});
            QTest::qWait(5200); // Idle heartbeats must preserve the display lease.

            {
                AdaptiveDisplay competing("127.0.0.1", server.port(), QSslCertificate(bCert), aCert, credential("TEST_KEY_A"));
                QVERIFY(!resize(competing, QSize(2560, 1440)));
                QCOMPARE(competing.topologyError(), QString("cancelled"));
            }
            QTRY_VERIFY(!server.busy());
            QVERIFY2(resize(channel, QSize(1600, 1000)), qPrintable(resizeFailure(channel)));
            QVERIFY2(progressCalls > 0, "Resize wait must keep the loading UI alive");
            QCOMPARE(resized.size(), 4);
            QVERIFY(!host.resizeDisplay(99999, 1000, 2, 99));
            QVERIFY(!host.resizeDisplay(1600, 1000, 9, 99));
            QCOMPARE(approval.size(), 0);
            // A real admitted client must consume unsolicited takeover before
            // its five-second heartbeat, even when the host closes immediately.
            AdaptiveDisplay incoming("127.0.0.1", server.port(), QSslCertificate(bCert), aCert, credential("TEST_KEY_A"));
            QVERIFY2(resize(incoming, QSize(1920,1080), true), qPrintable(resizeFailure(incoming)));
            QVERIFY2(progressCalls > 0, "Resize wait must keep the loading UI alive");
            QTRY_VERIFY_WITH_TIMEOUT(channel.failed(), 1500);
            QVERIFY(channel.wasTakenOver());
            QVERIFY(!incoming.wasTakenOver());
        }
        // A released controller cannot prevent the next connection taking over.
        QTest::qWait(100);
        AdaptiveDisplay next("127.0.0.1", server.port(), QSslCertificate(bCert), aCert, credential("TEST_KEY_A"));
        QVERIFY2(resize(next, QSize(2560, 1440)), qPrintable(resizeFailure(next)));
        QVERIFY2(progressCalls > 0, "Resize wait must keep the loading UI alive");
        int clientReplies = 0;
        for (const auto& reply : resized) if (reply[0].toInt() > 0) ++clientReplies;
        QCOMPARE(clientReplies, 6);
        const auto resumeToken = next.resumeToken();
        QVERIFY(!resumeToken.isEmpty());
        next.cancel(true); // Interrupting negotiation for sleep retains intent.
        QVERIFY(next.retryable()); QCOMPARE(next.resumeToken(), resumeToken);
        next.cancel(); // Explicit disconnect remains terminal after a sleep stop.
        QVERIFY(!next.retryable());
        host.stop(); QTRY_VERIFY_WITH_TIMEOUT(!host.changing(), 5000);
}

void PeerBinding::preparationFailureCodes_data() {
        QTest::addColumn<QString>("scenario");
        for (const char* value : {"unauthorized", "busy", "stale", "unavailable", "display-failed", "legacy", "cancelled", "resume-unavailable", "resume-unauthorized"})
            QTest::newRow(value) << QString(value);
}

void PeerBinding::preparationFailureCodes() {
        QFETCH(QString, scenario);
        const auto aCert = credential("TEST_CERT_A"), bCert = credential("TEST_CERT_B");
        ScriptedBindingHost server(bCert, credential("TEST_KEY_B"));
        QVERIFY(server.listen(QHostAddress::LocalHost, 0));
        AdaptiveDisplay channel("127.0.0.1", server.serverPort(), QSslCertificate(bCert), aCert, credential("TEST_KEY_A"), 0, scenario.startsWith("resume-") ? "lease" : QString());
        auto result = std::async(std::launch::async, [&] { return channel.resize(QSize(1280,720), 1); });
        QTRY_VERIFY_WITH_TIMEOUT(server.socket && server.socket->isEncrypted(), 5000);
        QJsonObject meta{{"adaptiveDisplay",1},{"sessionTakeover",1},{"sessionTopology",1}};
        if (scenario == "legacy") meta.remove("sessionTopology");
        server.send({{"type","hello"},{"meta",meta}});
        if (scenario != "legacy") {
            QTRY_VERIFY_WITH_TIMEOUT(!server.messages.isEmpty(), 5000);
            server.messages.takeFirst();
            if (scenario == "cancelled") channel.cancel();
            else if (scenario == "display-failed") {
                server.send({{"type","session-state"},{"admitted",true}});
                QTRY_VERIFY_WITH_TIMEOUT(!server.messages.isEmpty(), 5000);
                auto request = server.messages.takeFirst();
                server.send({{"type","display-result"},{"seq",request["seq"]},{"error","private.example.net /private/path"}});
            } else server.send({{"type","session-result"},{"admitted",false},{"code",scenario.startsWith("resume-") ? scenario.mid(7) : scenario},{"error","private.example.net"}});
        }
        QTRY_VERIFY_WITH_TIMEOUT(result.wait_for(std::chrono::milliseconds(0)) == std::future_status::ready, 5000);
        QVERIFY(!result.get());
        QCOMPARE(channel.topologyError(), scenario == "legacy" ? QString("topology-unsupported") : scenario.startsWith("resume-") ? scenario.mid(7) : scenario);
        if (scenario.startsWith("resume-")) QCOMPARE(channel.retryable(), scenario == "resume-unavailable");
        QVERIFY(channel.admissionRequired());
}

void PeerBinding::adaptiveDisplayRetriesBusyRefusal_data() {
        QTest::addColumn<QString>("scenario");
        for (const char* scenario : {"recovers", "persistent", "cancelled", "policy-error", "helper-error", "wrong-sequence", "disconnected"})
            QTest::newRow(scenario) << QString(scenario);
}

void PeerBinding::adaptiveDisplayRetriesBusyRefusal() {
        QFETCH(QString, scenario);
        const auto aCert = credential("TEST_CERT_A"), bCert = credential("TEST_CERT_B");
        ScriptedBindingHost server(bCert, credential("TEST_KEY_B"));
        QVERIFY(server.listen(QHostAddress::LocalHost, 0));
        AdaptiveDisplay channel("127.0.0.1", server.serverPort(), QSslCertificate(bCert), aCert, credential("TEST_KEY_A"));
        std::atomic<int> progress {0};
        auto result = std::async(std::launch::async, [&] { return channel.resize(QSize(1280, 720), 1, [&] { ++progress; }); });
        QTRY_VERIFY_WITH_TIMEOUT(server.socket && server.socket->isEncrypted(), 5000);
        server.send({{"type", "hello"}, {"meta", QJsonObject{{"adaptiveDisplay", 1}, {"sessionTakeover", 1}, {"sessionTopology", 1}}}});
        QTRY_VERIFY_WITH_TIMEOUT(!server.messages.isEmpty(), 5000);
        QCOMPARE(server.messages.takeFirst()["type"].toString(), QString("session-status"));
        server.send({{"type", "session-state"}, {"admitted", true}});
        QTRY_VERIFY_WITH_TIMEOUT(!server.messages.isEmpty(), 5000);
        const auto first = server.messages.takeFirst();
        QCOMPARE(first["type"].toString(), QString("display-resize"));
        QJsonObject refusal{{"type", "display-result"}, {"seq", first["seq"]},
                            {"error", "Display size is invalid or the display is busy"}};
        if (scenario == "policy-error") refusal["error"] = "Invalid or changed session display policy";
        if (scenario == "helper-error") refusal["error"] = "Virtual display resize timed out";
        if (scenario == "wrong-sequence") refusal["seq"] = first["seq"].toInt() + 1;
        QElapsedTimer elapsed; elapsed.start();
        server.send(refusal);
        if (scenario == "cancelled") {
            QTest::qWait(80); // The retry interval must be interruptible.
            channel.cancel();
            elapsed.restart();
            QTRY_VERIFY_WITH_TIMEOUT(result.wait_for(std::chrono::milliseconds(0)) == std::future_status::ready, 200);
            QVERIFY(!result.get());
            QCOMPARE(channel.topologyError(), QString("cancelled"));
            QVERIFY(server.messages.isEmpty());
            return;
        }
        if (scenario == "disconnected") {
            QTest::qWait(80);
            server.socket->abort();
        }
        int requests = 1, previousSequence = first["seq"].toInt();
        auto answerRetries = [&] {
            while (!server.messages.isEmpty()) {
                const auto request = server.messages.takeFirst();
                // No second admission or TLS connection is needed for a retry.
                if (request["type"].toString() != "display-resize" || request["seq"].toInt() != previousSequence + 1 ||
                    request["width"] != first["width"] || request["height"] != first["height"] || request["scale"] != first["scale"])
                    return false;
                previousSequence = request["seq"].toInt();
                ++requests;
                if (scenario == "recovers")
                    server.send({{"type", "display-result"}, {"seq", request["seq"]}, {"width", 1280}, {"height", 720}});
                else { refusal["seq"] = request["seq"]; server.send(refusal); }
            }
            return true;
        };
        bool validRetries = true;
        QTRY_VERIFY_WITH_TIMEOUT((validRetries = answerRetries() && validRetries,
            result.wait_for(std::chrono::milliseconds(0)) == std::future_status::ready), 5000);
        QVERIFY(validRetries);
        QCOMPARE(result.get(), scenario == "recovers");
        if (scenario == "recovers") {
            QCOMPARE(requests, 2);
            QVERIFY(!channel.failed());
            QCOMPARE(channel.negotiatedSize(), QSize(1280, 720));
            QVERIFY(progress.load() >= 3); // Loading callbacks keep running during backoff.
            QVERIFY(elapsed.elapsed() >= 250);
            // The next resize gets a fresh retry budget on the same lease.
            result = std::async(std::launch::async, [&] { return channel.resize(QSize(1600, 900), 1); });
            QTRY_VERIFY_WITH_TIMEOUT(!server.messages.isEmpty(), 1500);
            auto request = server.messages.takeFirst();
            refusal["seq"] = request["seq"]; server.send(refusal);
            QTRY_VERIFY_WITH_TIMEOUT(!server.messages.isEmpty(), 1500);
            const auto retry = server.messages.takeFirst();
            QCOMPARE(retry["seq"].toInt(), request["seq"].toInt() + 1);
            QCOMPARE(retry["width"].toInt(), 1600); QCOMPARE(retry["height"].toInt(), 900);
            server.send({{"type", "display-result"}, {"seq", retry["seq"]}, {"width", 1600}, {"height", 900}});
            QTRY_VERIFY_WITH_TIMEOUT(result.wait_for(std::chrono::milliseconds(0)) == std::future_status::ready, 1500);
            QVERIFY(result.get());
        } else if (scenario == "persistent") {
            QVERIFY(requests >= 2 && requests <= 11);
            QVERIFY(elapsed.elapsed() >= 2800 && elapsed.elapsed() < 4500);
            QCOMPARE(channel.topologyError(), QString("display-failed"));
            QVERIFY(!channel.retryable());
        } else {
            QCOMPARE(requests, 1);
            QVERIFY(elapsed.elapsed() < 1500);
            QCOMPARE(channel.topologyError(), scenario == "disconnected" ? QString("unavailable") : QString("display-failed"));
        }
}

void PeerBinding::videoPauseNegotiation_data() {
        QTest::addColumn<QString>("scenario");
        for (const char* value : {"legacy", "supported", "error", "wrong-sequence", "disconnect", "timeout", "recovered"})
            QTest::newRow(value) << QString(value);
}

void PeerBinding::videoPauseNegotiation() {
        QFETCH(QString, scenario);
        const auto aCert = credential("TEST_CERT_A"), bCert = credential("TEST_CERT_B");
        ScriptedBindingHost server(bCert, credential("TEST_KEY_B"));
        QVERIFY(server.listen(QHostAddress::LocalHost, 0));
        AdaptiveDisplay channel("127.0.0.1", server.serverPort(), QSslCertificate(bCert), aCert, credential("TEST_KEY_A"), 0, scenario == "recovered" ? "lease" : QString());
        auto result = std::async(std::launch::async, [&] { return channel.resize(QSize(1280,720), 1); });
        QTRY_VERIFY_WITH_TIMEOUT(server.socket && server.socket->isEncrypted(), 5000);
        QJsonObject meta{{"adaptiveDisplay",1},{"sessionTakeover",1},{"sessionTopology",1}};
        if (scenario != "legacy") meta["videoPause"] = 1;
        server.send({{"type","hello"},{"meta",meta}});
        QTRY_VERIFY_WITH_TIMEOUT(!server.messages.isEmpty(), 5000);
        const auto query = server.messages.takeFirst();
        QCOMPARE(query["videoPause"].toInt(), scenario == "legacy" ? 0 : 1);
        server.send({{"type","session-state"},{"admitted",true}});
        QTRY_VERIFY_WITH_TIMEOUT(!server.messages.isEmpty(), 5000);
        auto request = server.messages.takeFirst();
        server.send({{"type","display-result"},{"seq",request["seq"]},{"width",1280},{"height",720}});
        QTRY_VERIFY_WITH_TIMEOUT(result.wait_for(std::chrono::milliseconds(0)) == std::future_status::ready,5000);
        QVERIFY(result.get());
        int firstSequence = 1;
        if (scenario == "recovered") {
            QTRY_VERIFY_WITH_TIMEOUT(!server.messages.isEmpty(),1500);
            request = server.messages.takeFirst();
            QCOMPARE(request["type"].toString(),QString("video-state"));
            QVERIFY(!request["paused"].toBool());
            server.send({{"type","video-result"},{"seq",1},{"paused",false}});
            firstSequence = 2;
        }
        channel.setVideoPaused(true);
        if (scenario == "legacy") {
            QTest::qWait(300); QVERIFY(server.messages.isEmpty()); QVERIFY(!channel.failed()); return;
        }
        QTRY_VERIFY_WITH_TIMEOUT(!server.messages.isEmpty(),1500);
        request = server.messages.takeFirst();
        QCOMPARE(request["type"].toString(),QString("video-state"));
        QCOMPARE(request["seq"].toInt(),firstSequence); QVERIFY(request["paused"].toBool());
        // Coalesce several switches while the first command is in flight.
        channel.setVideoPaused(false); channel.setVideoPaused(true); channel.setVideoPaused(false);
        QTest::qWait(100); QVERIFY(server.messages.isEmpty());
        QJsonObject reply{{"type","video-result"},{"seq",firstSequence},{"paused",true}};
        if (scenario == "error") reply["error"] = "unavailable";
        if (scenario == "wrong-sequence") reply["seq"] = 2;
        if (scenario == "disconnect") server.socket->abort(); else if (scenario != "timeout") server.send(reply);
        if (scenario != "supported" && scenario != "recovered") { QTRY_VERIFY_WITH_TIMEOUT(channel.failed(),14000); return; }
        QTRY_VERIFY_WITH_TIMEOUT(!server.messages.isEmpty(),1500);
        request = server.messages.takeFirst();
        QCOMPARE(request["seq"].toInt(),firstSequence+1); QVERIFY(!request["paused"].toBool());
        server.send({{"type","video-result"},{"seq",firstSequence+1},{"paused",false}});
        QTest::qWait(150); QVERIFY(server.messages.isEmpty()); QVERIFY(!channel.failed());
}

void PeerBinding::videoRateNegotiation_data() {
        QTest::addColumn<QString>("scenario");
        for (const char* value : {"legacy", "live", "recorded", "error"}) QTest::newRow(value) << QString(value);
}

void PeerBinding::videoRateNegotiation() {
        QFETCH(QString, scenario);
        const auto aCert = credential("TEST_CERT_A"), bCert = credential("TEST_CERT_B");
        ScriptedBindingHost server(bCert, credential("TEST_KEY_B"));
        QVERIFY(server.listen(QHostAddress::LocalHost, 0));
        AdaptiveDisplay channel("127.0.0.1", server.serverPort(), QSslCertificate(bCert), aCert, credential("TEST_KEY_A"), 0);
        auto result = std::async(std::launch::async, [&] { return channel.resize(QSize(1280,720), 1); });
        QTRY_VERIFY_WITH_TIMEOUT(server.socket && server.socket->isEncrypted(), 5000);
        QJsonObject meta{{"adaptiveDisplay",1},{"sessionTakeover",1},{"sessionTopology",1}};
        if (scenario != "legacy") meta["videoRate"] = 1;
        server.send({{"type","hello"},{"meta",meta}});
        QTRY_VERIFY_WITH_TIMEOUT(!server.messages.isEmpty(), 5000);
        const auto query = server.messages.takeFirst();
        QCOMPARE(query["videoRate"].toInt(), scenario == "legacy" ? 0 : 1);
        server.send({{"type","session-state"},{"admitted",true}});
        QTRY_VERIFY_WITH_TIMEOUT(!server.messages.isEmpty(), 5000);
        auto request = server.messages.takeFirst();
        server.send({{"type","display-result"},{"seq",request["seq"]},{"width",1280},{"height",720}});
        QTRY_VERIFY_WITH_TIMEOUT(result.wait_for(std::chrono::milliseconds(0)) == std::future_status::ready,5000);
        QVERIFY(result.get());
        QCOMPARE(channel.liveRateSupported(), scenario != "legacy");
        // Session starts the rate generation before video has a key frame.
        // Merely completing display resize must not send an encoder command.
        channel.beginRateStream(0, false);
        channel.setRateCeiling(12000, true);
        QTest::qWait(300); QVERIFY(server.messages.isEmpty()); QVERIFY(!channel.failed());
        // Mirror Session's first-key-frame event. The worker polls the socket
        // for up to 100ms between commands; no production timeout is shortened.
        channel.markRateStreamReady();
        if (scenario == "legacy") {
            // Older hosts never receive the message; the session reconnects instead.
            QTest::qWait(300); QVERIFY(server.messages.isEmpty()); QVERIFY(!channel.failed()); return;
        }
        QTRY_VERIFY_WITH_TIMEOUT(!server.messages.isEmpty(),1500);
        request = server.messages.takeFirst();
        QCOMPARE(request["type"].toString(),QString("video-rate"));
        QCOMPARE(request["seq"].toInt(),1); QCOMPARE(request["ceilingKbps"].toInt(),12000);
        QCOMPARE(request["saver"].toBool(),true);
        // Changes while one command is in flight coalesce to the latest ceiling.
        channel.setRateCeiling(30000, true); channel.setRateCeiling(56000, false);
        QTest::qWait(100); QVERIFY(server.messages.isEmpty());
        QJsonObject reply{{"type","video-rate-result"},{"seq",1},{"ceilingKbps",12000},{"live",scenario != "recorded"}};
        if (scenario == "error") reply["error"] = "unavailable";
        server.send(reply);
        if (scenario == "error") {
            QTRY_VERIFY_WITH_TIMEOUT(channel.failed(),5000);
            QVERIFY(!channel.retryable()); QVERIFY(!channel.takeRateFallback()); return;
        }
        if (scenario == "recorded") {
            // A fixed backend records the first cap, then withdraws live
            // capability. Pending changes must be negotiated by reconnecting,
            // never sent as another live request on this retained controller.
            QTRY_VERIFY_WITH_TIMEOUT(!channel.liveRateSupported(),1500);
            QVERIFY(channel.takeRateFallback());
            QVERIFY(!channel.takeRateFallback());
            QTest::qWait(300); QVERIFY(server.messages.isEmpty()); QVERIFY(!channel.failed());
            channel.beginRateStream(56000, false);
            channel.markRateStreamReady();
            channel.setRateCeiling(56000, true);
            QTest::qWait(300); QVERIFY(server.messages.isEmpty()); QVERIFY(!channel.failed());
            QVERIFY(!channel.liveRateSupported()); QVERIFY(!channel.takeRateFallback());
            return;
        }
        QTRY_VERIFY_WITH_TIMEOUT(!server.messages.isEmpty(),1500);
        request = server.messages.takeFirst();
        QCOMPARE(request["type"].toString(),QString("video-rate"));
        QCOMPARE(request["seq"].toInt(),2); QCOMPARE(request["ceilingKbps"].toInt(),56000);
        QCOMPARE(request["saver"].toBool(),false);
        QCOMPARE(channel.takeRateFallback(), scenario == "recorded");
        QVERIFY(!channel.takeRateFallback()); // reported once
        server.send({{"type","video-rate-result"},{"seq",2},{"ceilingKbps",56000},{"live",true},{"saver",false}});
        QTest::qWait(150); QVERIFY(server.messages.isEmpty()); QVERIFY(!channel.failed());
        // Data saver on with an unchanged ceiling (a manual bitrate below the
        // saver cap) is still sent; a host without the echo is accepted.
        channel.setRateCeiling(56000, true);
        QTRY_VERIFY_WITH_TIMEOUT(!server.messages.isEmpty(),1500);
        request = server.messages.takeFirst();
        QCOMPARE(request["type"].toString(),QString("video-rate"));
        QCOMPARE(request["ceilingKbps"].toInt(),56000);
        QCOMPARE(request["seq"].toInt(),3); QCOMPARE(request["saver"].toBool(),true);
        server.send({{"type","video-rate-result"},{"seq",3},{"ceilingKbps",56000},{"live",true}});
        QTest::qWait(150); QVERIFY(server.messages.isEmpty()); QVERIFY(!channel.failed());
        // A new stream needs the same policy reapplied, but only after its
        // own key frame. Equal bitrate/saver values cannot hide the generation.
        channel.beginRateStream(56000, true);
        QTest::qWait(300); QVERIFY(server.messages.isEmpty());
        channel.markRateStreamReady();
        QTRY_VERIFY_WITH_TIMEOUT(!server.messages.isEmpty(),1500);
        request = server.messages.takeFirst();
        QCOMPARE(request["type"].toString(),QString("video-rate"));
        QCOMPARE(request["seq"].toInt(),4); QCOMPARE(request["ceilingKbps"].toInt(),56000);
        QCOMPARE(request["saver"].toBool(),true);
        server.send({{"type","video-rate-result"},{"seq",4},{"ceilingKbps",56000},{"live",true},{"saver",true}});
        QTest::qWait(150); QVERIFY(server.messages.isEmpty()); QVERIFY(!channel.failed());
}

void PeerBinding::adaptiveDisplayNegotiatesFiniteModes() {
        const auto aCert=credential("TEST_CERT_A"),bCert=credential("TEST_CERT_B");
        ScriptedBindingHost server(bCert,credential("TEST_KEY_B"));
        QVERIFY(server.listen(QHostAddress::LocalHost,0));
        AdaptiveDisplay channel("127.0.0.1",server.serverPort(),QSslCertificate(bCert),aCert,credential("TEST_KEY_A"));
        auto result=std::async(std::launch::async,[&]{return channel.resize(QSize(1400,800),2);});
        QTRY_VERIFY_WITH_TIMEOUT(server.socket && server.socket->isEncrypted(),5000);
        server.send({{"type","hello"},{"meta",QJsonObject{{"adaptiveDisplay",1},{"sessionTakeover",1},{"sessionTopology",1},{"displayModes",QJsonArray{
            QJsonObject{{"width",1280},{"height",720}},QJsonObject{{"width",1920},{"height",1080}}}}}}});
        QTRY_VERIFY_WITH_TIMEOUT(!server.messages.isEmpty(),5000);
        QCOMPARE(server.messages.takeFirst()["type"].toString(),QString("session-status"));
        server.send({{"type","session-state"},{"busy",false},{"admitted",true}});
        QTRY_VERIFY_WITH_TIMEOUT(!server.messages.isEmpty(),5000);
        const auto request=server.messages.takeFirst();
        QCOMPARE(request["width"].toInt(),1280);QCOMPARE(request["height"].toInt(),720);QCOMPARE(request["scale"].toInt(),1);
        server.send({{"type","display-result"},{"seq",request["seq"]},{"width",1280},{"height",720},{"scale",1}});
        QTRY_VERIFY_WITH_TIMEOUT(result.wait_for(std::chrono::milliseconds(0))==std::future_status::ready,5000);
        QVERIFY(result.get());QCOMPARE(channel.negotiatedSize(),QSize(1280,720));
        QCOMPARE(channel.selectedSize(QSize(1400,800)),QSize(1280,720));
        QCOMPARE(channel.selectedSize(QSize(1920,1080)),QSize(1920,1080));
        QCOMPARE(channel.selectedScale(2),1);
}

void PeerBinding::workspaceUsesClientSystemScale() {
        const auto fractional = DeskPortDisplay::forClient(QSize(2880, 1620), 1.5);
        QCOMPARE(fractional.pixels, QSize(3840, 2160)); QCOMPARE(fractional.scale, 2);
        QCOMPARE(DeskPortDisplay::forClient(QSize(2868, 1500), 1.5).pixels, QSize(3824, 2000));
        QCOMPARE(DeskPortDisplay::forClient(QSize(3828, 2040), 1.5).pixels, QSize(5104, 2720));
        const auto retina = DeskPortDisplay::forClient(QSize(2880, 1800), 2.0);
        QCOMPARE(retina.pixels, QSize(2880, 1800)); QCOMPARE(retina.scale, 2);
        const auto standard = DeskPortDisplay::forClient(QSize(1920, 1080), 1.0);
        QCOMPARE(standard.pixels, QSize(1920, 1080)); QCOMPARE(standard.scale, 1);
        const auto slight = DeskPortDisplay::forClient(QSize(2400, 1350), 1.25);
        QCOMPARE(slight.pixels, QSize(3840, 2160)); QCOMPARE(slight.scale, 2);
        // The 2x logical desktop keeps the 960x540 minimum.
        QCOMPARE(DeskPortDisplay::forClient(QSize(800, 450), 2.0).pixels, QSize(1920, 1080));
        QCOMPARE(DeskPortDisplay::forClient(QSize(8000, 4500), 2.0).pixels, QSize(7680, 4320));
        QVERIFY(!DeskPortDisplay::forClient(QSize(), 1.5).pixels.isValid());
        QVERIFY(!DeskPortDisplay::forClient(QSize(1920,1080), 0).pixels.isValid());
}

void PeerBinding::fractionalWorkspacePreservesDetailAndUiSize() {
        // Compare the visible UI scale after fitting the stream to the window.
        // Merely asserting a chosen resolution would miss the old oversized UI.
        for (double scale : {1.0, 1.25, 1.5, 1.75, 2.0}) {
            for (QSize drawable : {QSize(2868, 1500), QSize(2400, 1600), QSize(1920, 2400)}) {
                const auto workspace = DeskPortDisplay::forClient(drawable, scale);
                QVERIFY(workspace.pixels.width() >= drawable.width());
                QVERIFY(workspace.pixels.height() >= drawable.height());
                const double visibleScale = double(workspace.scale) * drawable.width() / workspace.pixels.width();
                QVERIFY(std::abs(visibleScale - scale) < 0.005);
                QCOMPARE(workspace.pixels.width() % 4, 0);
                QCOMPARE(workspace.pixels.height() % 4, 0);
            }
        }
        const auto dense = DeskPortDisplay::forClient(QSize(3840, 2160), 3.0);
        QCOMPARE(dense.pixels, QSize(3840, 2160)); // No low-resolution upscaling above 2x.
        const auto cappedPortrait = DeskPortDisplay::forClient(QSize(1620, 2880), 1.25);
        QCOMPARE(cappedPortrait.pixels, QSize(2432, 4320));
}

void PeerBinding::adaptiveSizeBounds() {
        QCOMPARE(AdaptiveDisplay::boundedSize(QSize(15360, 8640)), QSize(7680, 4320));
        QCOMPARE(AdaptiveDisplay::boundedSize(QSize(1001, 777)), QSize(1000, 776));
        QCOMPARE(AdaptiveDisplay::boundedSize(QSize(100, 100)), QSize(640, 360));
        QVERIFY(!AdaptiveDisplay::boundedSize(QSize(0, 0)).isValid());
}

void PeerBinding::qmlCacheChangesWithContentEvenWhenTimestampsMatch() {
        QTemporaryDir dir;
        QFile file(dir.path()+"/main.qml");
        QVERIFY(file.open(QIODevice::WriteOnly)); file.write("old UI"); file.close();
        const auto timestamp = QFileInfo(file).lastModified();
        const auto before = qmlCacheKey(dir.path());
        QCOMPARE(before,qmlCacheKey(dir.path()));
        QVERIFY(file.open(QIODevice::WriteOnly)); file.write("new UI");
        QVERIFY(file.setFileTime(timestamp,QFileDevice::FileModificationTime)); file.close();
        QVERIFY(before != qmlCacheKey(dir.path()));
        const auto after = qmlCacheKey(dir.path());
        QFile child(dir.path()+"/Approval.qml");
        QVERIFY(child.open(QIODevice::WriteOnly)); child.write("Dialog {}"); child.close();
        QVERIFY(after != qmlCacheKey(dir.path()));
        QVERIFY(child.remove()); QCOMPARE(after,qmlCacheKey(dir.path()));
}

void PeerBinding::actualApprovalDialogOpensAndClosesWithRequest() {
        QTemporaryDir dir;
        HostManager ah(nullptr,dir.path()+"/ah"),bh(nullptr,dir.path()+"/bh");
        PeerManager a(&ah,credential("TEST_CERT_A"),credential("TEST_KEY_A"),dir.path()+"/ab",0,QHostAddress::LocalHost);
        PeerManager b(&bh,credential("TEST_CERT_B"),credential("TEST_KEY_B"),dir.path()+"/bb",0,QHostAddress::LocalHost);
        QQmlEngine engine;
        QQuickWindow window;
        QQmlComponent component(&engine,QUrl::fromLocalFile(qEnvironmentVariable("TEST_BINDING_QML")));
        QVERIFY2(component.isReady(),qPrintable(component.errorString()));
        QScopedPointer<QObject> dialog(component.createWithInitialProperties({
            {"manager",QVariant::fromValue(&b)}, {"appWindow",QVariant::fromValue(&window)},
            {"parent",QVariant::fromValue(window.contentItem())}}));
        QVERIFY2(dialog,qPrintable(component.errorString()));
        a.request(QString("127.0.0.1:%1").arg(b.port()));
        QTRY_VERIFY_WITH_TIMEOUT(dialog->property("visible").toBool(),5000);
        QCOMPARE(dialog->property("transaction").toString(),b.requestId());
        QVERIFY(a.peers().isEmpty()); QVERIFY(b.peers().isEmpty());
        a.cancel();
        QTRY_VERIFY(!dialog->property("visible").toBool());
}

void PeerBinding::trustPreservesExistingClientsAndRejectsBrokenState() {
        QTemporaryDir dir; const QString file = dir.path()+"/state.json";
        const QSslCertificate cert(credential("TEST_CERT_A"));
        QVERIFY(!cert.isNull());
        QVERIFY(PeerStore::write(file, {{"extra", 42}, {"root", QJsonObject{{"uniqueid", "stable"},
            {"named_devices", QJsonArray{QJsonObject{{"uuid", "other"}, {"name", "existing"}}}}}}}));
        QVERIFY(PeerStore::trust(file, "new", "new device", cert));
        auto state = PeerStore::read(file);
        QCOMPARE(state["extra"].toInt(), 42);
        QCOMPARE(state["root"].toObject()["uniqueid"].toString(), QString("stable"));
        QCOMPARE(state["root"].toObject()["named_devices"].toArray().size(), 2);
        QVERIFY(PeerStore::trust(file, "legacy-replacement", "same certificate", cert));
        QCOMPARE(PeerStore::read(file)["root"].toObject()["named_devices"].toArray().size(), 2);
        QVERIFY(PeerStore::trust(file, "new", "renamed", cert));
        QCOMPARE(PeerStore::read(file)["root"].toObject()["named_devices"].toArray().size(), 2);
        QVERIFY(PeerStore::trust(file, "new", "", QSslCertificate(), true));
        QCOMPARE(PeerStore::read(file)["root"].toObject()["named_devices"].toArray().size(), 1);
        QFile broken(file); QVERIFY(broken.open(QIODevice::WriteOnly)); broken.write("{broken"); broken.close();
        QVERIFY(!PeerStore::trust(file, "new", "new", cert));
        QVERIFY(broken.open(QIODevice::ReadOnly)); QCOMPARE(broken.readAll(), QByteArray("{broken"));
}

void PeerBinding::unavailableHostReportsMissingBundledComponent() {
        QTemporaryDir dir;
        UnavailableHost host(nullptr, dir.path()+"/host");
        host.start(2560, 1440);
        QVERIFY(host.status().contains("bundled DeskPort host is missing"));
        QVERIFY(!host.running());
}

void PeerBinding::mutualBindingWaitsForOneApprovalAndSurvivesRestart() {
        QTemporaryDir dir;
        const auto aCert = credential("TEST_CERT_A"), bCert = credential("TEST_CERT_B");
        const auto aKey = credential("TEST_KEY_A"), bKey = credential("TEST_KEY_B");
        QString aId, bId;
        {
            HostManager ah(nullptr, dir.path()+"/ah"), bh(nullptr, dir.path()+"/bh");
            PeerManager a(&ah,aCert,aKey,dir.path()+"/ab",0,QHostAddress::LocalHost);
            PeerManager b(&bh,bCert,bKey,dir.path()+"/bb",0,QHostAddress::LocalHost);
            QVERIFY(a.port() > 0); QVERIFY(b.port() > 0);
            aId=ah.identity()["hostId"].toString(); bId=bh.identity()["hostId"].toString();
            QSignalSpy incoming(&b,&PeerManager::incomingRequest), aDone(&a,&PeerManager::peerBound), bDone(&b,&PeerManager::peerBound);
            bool completedBeforeHostReady = false;
            connect(&b, &PeerManager::peerBound, &b, [&] { completedBeforeHostReady = !bh.canPair(); });
            a.request(QString("localhost:%1").arg(b.port()));
            QTRY_COMPARE_WITH_TIMEOUT(incoming.size(), 1, 5000);
            QTRY_VERIFY(a.status().contains("Request received"));
            QVERIFY(a.peers().isEmpty()); QVERIFY(b.peers().isEmpty());
            QCOMPARE(PeerStore::read(dir.path()+"/ah/state.json")["root"].toObject()["named_devices"].toArray().size(),0);
            b.approve("wrong-transaction"); QVERIFY(a.peers().isEmpty()); QVERIFY(b.peers().isEmpty());
            b.approve(b.requestId());
            QTRY_COMPARE_WITH_TIMEOUT(aDone.size(),1,7000);
            QTRY_COMPARE_WITH_TIMEOUT(bDone.size(),1,7000);
            QVERIFY(aDone.first().at(1).toBool());
            QVERIFY(bDone.first().at(1).toBool());
            // Check at the peerBound emission itself, before any later event
            // loop turn can make the host ready.
            QVERIFY(!completedBeforeHostReady);
            QCOMPARE(a.peers().first().toMap()["os"].toString(), QSysInfo::prettyProductName());
            QCOMPARE(a.peers().first().toMap()["address"].toString(), QString("localhost"));
            QCOMPARE(b.peers().first().toMap()["address"].toString(), QHostInfo::localHostName());
            QVERIFY(a.peers().first().toMap()["ready"].toBool()); QVERIFY(b.peers().first().toMap()["ready"].toBool());
            auto clients=PeerStore::read(dir.path()+"/ah/state.json")["root"].toObject()["named_devices"].toArray();
            QCOMPARE(clients.size(),1); QCOMPARE(QSslCertificate(clients[0].toObject()["cert"].toString().toUtf8()),QSslCertificate(bCert));
            QFile metadata(dir.path()+"/ab/peers.json"); QVERIFY(metadata.open(QIODevice::ReadOnly)); QVERIFY(!metadata.readAll().contains("PRIVATE KEY"));
            auto legacy = PeerStore::read(dir.path()+"/ab/peers.json");
            auto peers = legacy["peers"].toObject();
            auto it = peers.begin(); auto peer = it.value().toObject();
            peer["address"] = "127.0.0.1"; peer.remove("resolvedAddress");
            it.value() = peer; legacy["peers"] = peers;
            QVERIFY(PeerStore::write(dir.path()+"/ab/peers.json", legacy));
        }
        {
            HostManager ah(nullptr,dir.path()+"/ah"),bh(nullptr,dir.path()+"/bh");
            PeerManager a(&ah,aCert,aKey,dir.path()+"/ab",0,QHostAddress::LocalHost);
            PeerManager b(&bh,bCert,bKey,dir.path()+"/bb",0,QHostAddress::LocalHost);
            QCOMPARE(ah.identity()["hostId"].toString(),aId); QCOMPARE(bh.identity()["hostId"].toString(),bId);
            QSignalSpy restored(&a,&PeerManager::peerBound); a.restoreHosts(); QCOMPARE(restored.size(),1);
            QCOMPARE(restored.first().first().toMap()["address"].toString(), QString("localhost"));
            HostManager ch(nullptr,dir.path()+"/ch");
            PeerManager c(&ch,credential("TEST_CERT_C"),credential("TEST_KEY_C"),dir.path()+"/cb",quint16(a.peers().first().toMap()["bindingPort"].toInt()),QHostAddress::LocalHost);
            QSignalSpy substituted(&c,&PeerManager::incomingRequest);
            a.request(QString("localhost:%1").arg(c.port()));
            QTRY_VERIFY_WITH_TIMEOUT(!a.busy(),5000);
            QCOMPARE(substituted.size(),0); QVERIFY(c.peers().isEmpty());
            QVERIFY(a.status().contains("different device key"));
            QSignalSpy removed(&a, &PeerManager::deviceRemovalFinished);
            a.removeDevice(bId);
            QTRY_COMPARE_WITH_TIMEOUT(removed.size(),1,5000);
            QCOMPARE(removed.first().first().toString(),bId);
            QVERIFY(removed.first().at(1).toBool());
            QTRY_VERIFY_WITH_TIMEOUT(!a.busy(),5000); QVERIFY(a.peers().isEmpty());
            restored.clear(); a.restoreHosts(); QCOMPARE(restored.size(),0);
            QVERIFY(PeerStore::read(dir.path()+"/ab/peers.json")["peers"].toObject().isEmpty());
            QCOMPARE(PeerStore::read(dir.path()+"/ah/state.json")["root"].toObject()["named_devices"].toArray().size(),0);
        }
}

void PeerBinding::bindingPreservesRunningHostAndLease_data() {
        QTest::addColumn<bool>("reject");
        QTest::newRow("live-grant") << false;
        QTest::newRow("unsupported-helper-no-restart") << true;
}

void PeerBinding::bindingPreservesRunningHostAndLease() {
        QFETCH(bool, reject);
        QTemporaryDir dir;
        HostManager ah(nullptr, dir.path()+"/ah"), bh(nullptr, dir.path()+"/bh");
        PeerManager a(&ah,credential("TEST_CERT_A"),credential("TEST_KEY_A"),dir.path()+"/ab",0,QHostAddress::LocalHost);
        PeerManager b(&bh,credential("TEST_CERT_B"),credential("TEST_KEY_B"),dir.path()+"/bb",0,QHostAddress::LocalHost);
        bh.start(2560,1440);
        const auto statePath = dir.path()+"/bh/test-sessions.json";
        QTRY_VERIFY_WITH_TIMEOUT(bh.canPair() && QFile::exists(statePath),5000);
        const QJsonObject active{{"generation",17},{"sessions",1},{"lease","existing-controller"}};
        QVERIFY(PeerStore::write(statePath, active));
        if (reject) { QFile marker(dir.path()+"/bh/reject-live-trust"); QVERIFY(marker.open(QIODevice::WriteOnly)); }
        bool interrupted = false;
        connect(&bh, &HostManager::changed, &bh, [&] { if (!bh.canPair()) interrupted = true; });
        QSignalSpy incoming(&b,&PeerManager::incomingRequest), bound(&b,&PeerManager::peerBound), trust(&bh,&HostManager::trustUpdated);
        a.request(QString("127.0.0.1:%1").arg(b.port()));
        QTRY_COMPARE_WITH_TIMEOUT(incoming.size(),1,5000);
        b.approve(b.requestId());
        QTRY_COMPARE_WITH_TIMEOUT(trust.size(),1,7000);
        QCOMPARE(trust.first().first().toBool(), !reject);
        if (!reject) QTRY_COMPARE_WITH_TIMEOUT(bound.size(),1,7000);
        else QCOMPARE(bound.size(),0);
        QVERIFY(!interrupted);
        QVERIFY(bh.canPair());
        QCOMPARE(PeerStore::read(statePath),active);
        const auto records = PeerStore::read(dir.path()+"/bh/state.json")["root"].toObject()["named_devices"].toArray();
        QCOMPARE(records.size(),reject ? 0 : 1);
}

void PeerBinding::removalPreservesRunningHostAndLease_data() {
        QTest::addColumn<bool>("reject");
        QTest::newRow("live-remove") << false;
        QTest::newRow("unsupported-helper-no-restart") << true;
}

void PeerBinding::removalPreservesRunningHostAndLease() {
        QFETCH(bool, reject);
        QTemporaryDir dir;
        HostManager ah(nullptr,dir.path()+"/ah"), bh(nullptr,dir.path()+"/bh");
        PeerManager a(&ah,credential("TEST_CERT_A"),credential("TEST_KEY_A"),dir.path()+"/ab",0,QHostAddress::LocalHost);
        PeerManager b(&bh,credential("TEST_CERT_B"),credential("TEST_KEY_B"),dir.path()+"/bb",0,QHostAddress::LocalHost);
        a.request(QString("127.0.0.1:%1").arg(b.port()));
        QTRY_VERIFY_WITH_TIMEOUT(!b.requestId().isEmpty(),5000);
        b.approve(b.requestId());
        QTRY_VERIFY_WITH_TIMEOUT(!a.busy() && !b.busy() && b.peers().size()==1,7000);
        bh.start(2560,1440);
        const auto statePath = dir.path()+"/bh/test-sessions.json";
        QTRY_VERIFY_WITH_TIMEOUT(bh.canPair() && QFile::exists(statePath),5000);
        const QJsonObject active{{"generation",17},{"sessions",1},{"lease","unrelated-controller"}};
        QVERIFY(PeerStore::write(statePath,active));
        if (reject) { QFile marker(dir.path()+"/bh/reject-live-trust"); QVERIFY(marker.open(QIODevice::WriteOnly)); }
        bool interrupted=false;
        connect(&bh,&HostManager::changed,&bh,[&] { if (!bh.canPair()) interrupted=true; });
        QSignalSpy removed(&b,&PeerManager::deviceRemovalFinished);
        b.removeDevice(ah.identity()["hostId"].toString());
        QVERIFY(b.busy());
        QCOMPARE(removed.size(),0);
        QTRY_COMPARE_WITH_TIMEOUT(removed.size(),1,5000);
        QCOMPARE(removed.first().at(1).toBool(),!reject);
        QVERIFY(!interrupted);
        QVERIFY(bh.canPair());
        QCOMPARE(PeerStore::read(statePath),active);
        QCOMPARE(b.peers().size(),reject ? 1 : 0);
        QCOMPARE(PeerStore::read(dir.path()+"/bb/peers.json")["peers"].toObject().size(),reject ? 1 : 0);
        QCOMPARE(PeerStore::read(dir.path()+"/bh/state.json")["root"].toObject()["named_devices"].toArray().size(),reject ? 1 : 0);
}

void PeerBinding::invalidOversizedAndReplayedMessagesCannotGrant() {
        QTemporaryDir dir;
        HostManager ah(nullptr,dir.path()+"/ah"),bh(nullptr,dir.path()+"/bh");
        QVERIFY(ah.prepareIdentity(credential("TEST_CERT_A"),credential("TEST_KEY_A")));
        PeerManager b(&bh,credential("TEST_CERT_B"),credential("TEST_KEY_B"),dir.path()+"/bb",0,QHostAddress::LocalHost);
        for (int mode = 0; mode < 3; ++mode) {
            QSslSocket socket;
            socket.setLocalCertificate(QSslCertificate(credential("TEST_CERT_A")));
            socket.setPrivateKey(QSslKey(credential("TEST_KEY_A"), QSsl::Rsa));
            connect(&socket,qOverload<const QList<QSslError>&>(&QSslSocket::sslErrors),&socket,[&socket](const QList<QSslError>& e){ socket.ignoreSslErrors(e); });
            socket.connectToHostEncrypted("127.0.0.1",quint16(b.port()));
            QTRY_VERIFY_WITH_TIMEOUT(socket.isEncrypted(),5000);
            if (mode == 0) socket.write("{not-json}\n");
            if (mode == 1) socket.write(QByteArray(40000,'x'));
            if (mode == 2) {
                auto meta=ah.identity(); meta["version"]=1; meta["bindingPort"]=48991; meta["name"]="Test A";
                const auto request=QJsonDocument(QJsonObject{{"type","request"},{"tx",QUuid::createUuid().toString(QUuid::WithoutBraces)},{"meta",meta}}).toJson(QJsonDocument::Compact)+ '\n';
                socket.write(request); QTRY_VERIFY(!b.requestId().isEmpty());
                socket.write(request);
            }
            QTRY_VERIFY_WITH_TIMEOUT(!b.busy(),5000);
            QVERIFY(b.peers().isEmpty());
            QCOMPARE(PeerStore::read(dir.path()+"/bh/state.json")["root"].toObject()["named_devices"].toArray().size(),0);
        }
}

void PeerBinding::declinedOrDisconnectedRequestsNeverGrantAccess() {
        QTemporaryDir dir;
        HostManager ah(nullptr,dir.path()+"/ah"),bh(nullptr,dir.path()+"/bh");
        PeerManager a(&ah,credential("TEST_CERT_A"),credential("TEST_KEY_A"),dir.path()+"/ab",0,QHostAddress::LocalHost);
        PeerManager b(&bh,credential("TEST_CERT_B"),credential("TEST_KEY_B"),dir.path()+"/bb",0,QHostAddress::LocalHost);
        a.request(QString("localhost:%1").arg(b.port()));
        QTRY_VERIFY_WITH_TIMEOUT(!b.requestId().isEmpty(),5000);
        b.reject(b.requestId());
        QTRY_VERIFY(!a.busy()); QVERIFY(a.peers().isEmpty()); QVERIFY(b.peers().isEmpty());
        a.request(QString("localhost:%1").arg(b.port()));
        QTRY_VERIFY_WITH_TIMEOUT(!b.requestId().isEmpty(),5000);
        const QString stale=b.requestId(); a.cancel(); QTRY_VERIFY(!b.busy());
        b.approve(stale); QVERIFY(a.peers().isEmpty()); QVERIFY(b.peers().isEmpty());
}

void PeerBinding::adaptiveDisplayInitialDisplayPipelining() {
        QTemporaryDir dir;
        const auto aCert = credential("TEST_CERT_A"), bCert = credential("TEST_CERT_B");
        const auto fp = QString::fromLatin1(QSslCertificate(aCert).digest(QCryptographicHash::Sha256).toHex());
        QDir().mkpath(dir.path()+"/binding");
        QVERIFY(PeerStore::write(dir.path()+"/binding/peers.json", {{"version", 1}, {"peers", QJsonObject{
            {fp, QJsonObject{{"ready", true}, {"granted", true}}}}}}));
        HostManager host(nullptr, dir.path()+"/host");
        PeerManager server(&host, bCert, credential("TEST_KEY_B"), dir.path()+"/binding", 0, QHostAddress::LocalHost);
        host.start(2560, 1440);
        QTRY_VERIFY_WITH_TIMEOUT(host.adaptiveDisplayAvailable() && QFile::exists(dir.path()+"/host/management-ready"), 5000);
        QSignalSpy resized(&host, &HostManager::displayResized);

        // 1. Production PeerManager honors initialDisplay in one round-trip.
        {
            AdaptiveDisplay channel("127.0.0.1", server.port(), QSslCertificate(bCert), aCert, credential("TEST_KEY_A"),
                                    DP_DISPLAY_PRIMARY_MIRROR, QString(), false, false, QSize(1920, 1080), 2, true);
            auto result = std::async(std::launch::async, [&] { return channel.finishResize(); });
            QElapsedTimer timer; timer.start();
            while (result.wait_for(std::chrono::milliseconds(0)) != std::future_status::ready && timer.elapsed() < 8000) QTest::qWait(10);
            QVERIFY(result.get());
            QCOMPARE(channel.negotiatedSize(), QSize(1920, 1080));
            QCOMPARE(resized.size(), 1);
            QVERIFY(server.canReleaseClientFullscreen());
        }
        QTRY_VERIFY(!server.busy());

        // 2. Older host ignoring initialDisplay (no initialDisplayStarted) falls
        // back seamlessly to the separate display-resize round-trip.
        {
            ScriptedBindingHost legacy(bCert, credential("TEST_KEY_B"));
            QVERIFY(legacy.listen(QHostAddress::LocalHost, 0));
            AdaptiveDisplay channel("127.0.0.1", legacy.serverPort(), QSslCertificate(bCert), aCert, credential("TEST_KEY_A"),
                                    DP_CATALOG_POLICY_DEFAULT, QString(), false, false, QSize(1600, 900), 1, false);
            auto result = std::async(std::launch::async, [&] { return channel.finishResize(); });
            QTRY_VERIFY_WITH_TIMEOUT(legacy.socket && legacy.socket->isEncrypted(), 5000);
            legacy.send({{"type", "hello"}, {"meta", QJsonObject{
                {"adaptiveDisplay", 1}, {"sessionTakeover", 1}, {"sessionTopology", 1}}}});
            QTRY_VERIFY_WITH_TIMEOUT(!legacy.messages.isEmpty(), 5000);
            const auto status = legacy.messages.takeFirst();
            QCOMPARE(status["type"].toString(), QString("session-status"));
            QVERIFY(status["initialDisplay"].isObject());
            legacy.send({{"type", "session-state"}, {"admitted", true}});
            QTRY_VERIFY_WITH_TIMEOUT(!legacy.messages.isEmpty(), 5000);
            const auto req = legacy.messages.takeFirst();
            QCOMPARE(req["type"].toString(), QString("display-resize"));
            QCOMPARE(req["width"].toInt(), 1600);
            QCOMPARE(req["height"].toInt(), 900);
            legacy.send({{"type", "display-result"}, {"seq", req["seq"]}, {"width", 1600}, {"height", 900}});
            QTRY_VERIFY_WITH_TIMEOUT(result.wait_for(std::chrono::milliseconds(0)) == std::future_status::ready, 5000);
            QVERIFY(result.get());
            QCOMPARE(channel.negotiatedSize(), QSize(1600, 900));
        }

        host.stop(); QTRY_VERIFY_WITH_TIMEOUT(!host.changing(), 5000);
}

void PeerBinding::recoveryNeverFightsOccupiedHost() {
        QTemporaryDir dir;
        const auto aCert = credential("TEST_CERT_A"), bCert = credential("TEST_CERT_B"), cCert = credential("TEST_CERT_C");
        const auto fpA = QString::fromLatin1(QSslCertificate(aCert).digest(QCryptographicHash::Sha256).toHex());
        const auto fpC = QString::fromLatin1(QSslCertificate(cCert).digest(QCryptographicHash::Sha256).toHex());
        QDir().mkpath(dir.path()+"/binding");
        QVERIFY(PeerStore::write(dir.path()+"/binding/peers.json", {{"version", 1}, {"peers", QJsonObject{
            {fpA, QJsonObject{{"ready", true}, {"granted", true}}},
            {fpC, QJsonObject{{"ready", true}, {"granted", true}}}}}}));
        HostManager host(nullptr, dir.path()+"/host");
        PeerManager server(&host, bCert, credential("TEST_KEY_B"), dir.path()+"/binding", 0, QHostAddress::LocalHost);
        host.start(2560, 1440);
        QTRY_VERIFY_WITH_TIMEOUT(host.adaptiveDisplayAvailable() && QFile::exists(dir.path()+"/host/management-ready"), 5000);

        auto state = [&] {
            QFile f(dir.path()+"/host/test-sessions.json");
            return f.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(f.readAll()).object() : QJsonObject{};
        };
        auto runResize = [](AdaptiveDisplay& channel, QSize size, bool* prompted = nullptr, bool confirmResult = true) {
            auto result = std::async(std::launch::async, [&] {
                return channel.resize(size, 1, {}, [&] {
                    if (prompted) *prompted = true;
                    return confirmResult;
                });
            });
            QElapsedTimer timer; timer.start();
            while (result.wait_for(std::chrono::milliseconds(0)) != std::future_status::ready && timer.elapsed() < 8000) QTest::qWait(10);
            return result.get();
        };

        // 1. Another client (C) actively owns the host. A recovering client (A)
        // with allowTakeover=false must detect busy, never prompt or take over,
        // mark recovery non-retryable, and leave client C completely undisturbed.
        QSignalSpy displayEvents(&host, &HostManager::displayResized);
        {
            AdaptiveDisplay activeClient("127.0.0.1", server.port(), QSslCertificate(bCert), cCert, credential("TEST_KEY_C"));
            QVERIFY(runResize(activeClient, QSize(1920, 1080)));
            const int takeoversBefore = state()["takeovers"].toInt();

            bool prompted = false;
            AdaptiveDisplay recovering("127.0.0.1", server.port(), QSslCertificate(bCert), aCert, credential("TEST_KEY_A"),
                                       DP_DISPLAY_PRIMARY_MIRROR, QStringLiteral("stale-lease-token"), false, false,
                                       QSize(), 1, false, /*allowTakeover=*/false);
            QVERIFY(!runResize(recovering, QSize(1600, 900), &prompted, true));
            QVERIFY(!prompted);
            QCOMPARE(recovering.topologyError(), QStringLiteral("busy"));
            QVERIFY(!recovering.retryable());
            QVERIFY(!recovering.wasTakenOver());
            QCOMPARE(state()["takeovers"].toInt(), takeoversBefore);
            // Active client C remains healthy and owns display control.
            QVERIFY(!activeClient.failed());
            QVERIFY(!activeClient.wasTakenOver());
            QVERIFY(runResize(activeClient, QSize(1280, 720)));
            displayEvents.clear();
        }
        QTRY_VERIFY_WITH_TIMEOUT(state()["lease"].toString().isEmpty() && !displayEvents.isEmpty(), 5000);

        // 2. Host is idle after grace expiry: recovering client A with an old
        // resumeToken and allowTakeover=false reacquires cleanly without takeover.
        {
            bool prompted = false;
            AdaptiveDisplay recovering("127.0.0.1", server.port(), QSslCertificate(bCert), aCert, credential("TEST_KEY_A"),
                                       DP_DISPLAY_PRIMARY_MIRROR, QStringLiteral("expired-lease-token"), false, false,
                                       QSize(), 1, false, /*allowTakeover=*/false);
            QVERIFY(runResize(recovering, QSize(1920, 1080), &prompted, false));
            QVERIFY(!prompted);
            QVERIFY(!recovering.resumeToken().isEmpty());
            QVERIFY(recovering.resumeToken() != QStringLiteral("expired-lease-token"));
            QCOMPARE(state()["takeovers"].toInt(), 0);
        }
        QTRY_VERIFY_WITH_TIMEOUT(state()["lease"].toString().isEmpty(), 5000);

        // 3. Browser session is active (even before Sunshine marks reserved=true):
        // PeerManager reports busy and recovering native client stops immediately.
        host.setBrowserTakeover([] { return true; }, [](std::function<void()> done) { done(); });
        {
            bool prompted = false;
            AdaptiveDisplay recovering("127.0.0.1", server.port(), QSslCertificate(bCert), aCert, credential("TEST_KEY_A"),
                                       DP_DISPLAY_PRIMARY_MIRROR, QStringLiteral("old-lease"), false, false,
                                       QSize(), 1, false, /*allowTakeover=*/false);
            QVERIFY(!runResize(recovering, QSize(1920, 1080), &prompted, true));
            QVERIFY(!prompted);
            QCOMPARE(recovering.topologyError(), QStringLiteral("busy"));
            QVERIFY(!recovering.retryable());
            QCOMPARE(state()["takeovers"].toInt(), 0);
        }
        host.setBrowserTakeover({}, {});

        // 4. Wire-level check: an unadmitted recovering client rejected as busy
        // sends neither session-takeover nor session-release.
        {
            ScriptedBindingHost scripted(bCert, credential("TEST_KEY_B"));
            QVERIFY(scripted.listen(QHostAddress::LocalHost, 0));
            bool prompted = false;
            AdaptiveDisplay recovering("127.0.0.1", scripted.serverPort(), QSslCertificate(bCert), aCert, credential("TEST_KEY_A"),
                                       DP_DISPLAY_PRIMARY_MIRROR, QStringLiteral("old-lease"), false, false,
                                       QSize(), 1, false, /*allowTakeover=*/false);
            auto result = std::async(std::launch::async, [&] {
                return recovering.resize(QSize(1280, 720), 1, {}, [&] { prompted = true; return true; });
            });
            QTRY_VERIFY_WITH_TIMEOUT(scripted.socket && scripted.socket->isEncrypted(), 5000);
            scripted.send({{"type", "hello"}, {"meta", QJsonObject{
                {"adaptiveDisplay", 1}, {"sessionTakeover", 1}, {"sessionTopology", 1}, {"sessionLifecycle", 1}}}});
            QTRY_VERIFY_WITH_TIMEOUT(!scripted.messages.isEmpty(), 5000);
            QCOMPARE(scripted.messages.takeFirst()["type"].toString(), QStringLiteral("session-status"));
            scripted.send({{"type", "session-state"}, {"busy", true}, {"admitted", false},
                           {"challenge", "occupied-challenge"}, {"expiresInMs", 30000}});
            QTRY_VERIFY_WITH_TIMEOUT(result.wait_for(std::chrono::milliseconds(0)) == std::future_status::ready, 5000);
            QVERIFY(!result.get());
            QVERIFY(!prompted);
            QCOMPARE(recovering.topologyError(), QStringLiteral("busy"));
            QVERIFY(!recovering.retryable());
            QTRY_COMPARE_WITH_TIMEOUT(scripted.socket->state(), QAbstractSocket::UnconnectedState, 2000);
            QTest::qWait(100);
            QVERIFY2(scripted.messages.isEmpty(), "Rejected recovery must send neither session-takeover nor session-release");
        }

        // 5. Deadline timeout cancel reason distinguishes timeout from user cancel.
        {
            ScriptedBindingHost scripted(bCert, credential("TEST_KEY_B"));
            QVERIFY(scripted.listen(QHostAddress::LocalHost, 0));
            AdaptiveDisplay recovering("127.0.0.1", scripted.serverPort(), QSslCertificate(bCert), aCert, credential("TEST_KEY_A"),
                                       DP_DISPLAY_PRIMARY_MIRROR, QStringLiteral("old-lease"), false, false,
                                       QSize(), 1, false, /*allowTakeover=*/false);
            auto result = std::async(std::launch::async, [&] { return recovering.resize(QSize(1280, 720), 1); });
            QTRY_VERIFY_WITH_TIMEOUT(scripted.socket && scripted.socket->isEncrypted(), 5000);
            recovering.cancel(false, QStringLiteral("timeout"));
            QTRY_VERIFY_WITH_TIMEOUT(result.wait_for(std::chrono::milliseconds(0)) == std::future_status::ready, 5000);
            QVERIFY(!result.get());
            QCOMPARE(recovering.topologyError(), QStringLiteral("timeout"));
            QVERIFY(!recovering.retryable());
        }

        host.stop(); QTRY_VERIFY_WITH_TIMEOUT(!host.changing(), 5000);
}
