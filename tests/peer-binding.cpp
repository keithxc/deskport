#include "peer-binding.h"

void PeerBinding::seamlessNegotiation_data() {
        QTest::addColumn<int>("mode");
        QTest::addColumn<bool>("availableAtHello");
        QTest::addColumn<bool>("availableAtRequest");
        QTest::addColumn<bool>("approved");
        QTest::addColumn<int>("version");
        QTest::addColumn<QString>("sessionMode");
        QTest::addColumn<bool>("accepted");
        QTest::addColumn<QString>("code");
        QTest::newRow("seamless-ready") << int(PeerManager::Mode::SeamlessHost) << true << true << true
            << DP_SEAMLESS_PROTOCOL_VERSION << QString(DP_SESSION_MODE_SEAMLESS) << true << QString();
        QTest::newRow("desktop-isolated") << int(PeerManager::Mode::PlatformDefault) << true << true << true
            << DP_SEAMLESS_PROTOCOL_VERSION << QString(DP_SESSION_MODE_SEAMLESS) << false << QString(DP_SEAMLESS_ERROR_MODE_NOT_ADVERTISED);
        QTest::newRow("helper-not-ready") << int(PeerManager::Mode::SeamlessHost) << false << false << true
            << DP_SEAMLESS_PROTOCOL_VERSION << QString(DP_SESSION_MODE_SEAMLESS) << false << QString(DP_SEAMLESS_ERROR_MODE_NOT_ADVERTISED);
        QTest::newRow("ready-after-hello") << int(PeerManager::Mode::SeamlessHost) << false << true << true
            << DP_SEAMLESS_PROTOCOL_VERSION << QString(DP_SESSION_MODE_SEAMLESS) << false << QString(DP_SEAMLESS_ERROR_MODE_NOT_ADVERTISED);
        QTest::newRow("stopped-after-hello") << int(PeerManager::Mode::SeamlessHost) << true << false << true
            << DP_SEAMLESS_PROTOCOL_VERSION << QString(DP_SESSION_MODE_SEAMLESS) << true << QString();
        QTest::newRow("wrong-version") << int(PeerManager::Mode::SeamlessHost) << true << true << true
            << (DP_SEAMLESS_PROTOCOL_VERSION + 1) << QString(DP_SESSION_MODE_SEAMLESS) << false << QString(DP_SEAMLESS_ERROR_UNSUPPORTED_VERSION);
        QTest::newRow("wrong-mode") << int(PeerManager::Mode::SeamlessHost) << true << true << true
            << DP_SEAMLESS_PROTOCOL_VERSION << QString(DP_SESSION_MODE_DESKTOP) << false << QString(DP_SEAMLESS_ERROR_WRONG_SESSION_MODE);
        QTest::newRow("invalid-mode") << int(PeerManager::Mode::SeamlessHost) << true << true << true
            << DP_SEAMLESS_PROTOCOL_VERSION << QString("other") << false << QString(DP_SEAMLESS_ERROR_INVALID_MESSAGE);
        QTest::newRow("unapproved") << int(PeerManager::Mode::SeamlessHost) << true << true << false
            << DP_SEAMLESS_PROTOCOL_VERSION << QString(DP_SESSION_MODE_SEAMLESS) << false << QString("unauthorized");
}

void PeerBinding::seamlessNegotiation() {
        QFETCH(int, mode);
        QFETCH(bool, availableAtHello);
        QFETCH(bool, availableAtRequest);
        QFETCH(bool, approved);
        QFETCH(int, version);
        QFETCH(QString, sessionMode);
        QFETCH(bool, accepted);
        QFETCH(QString, code);
        QTemporaryDir dir;
        const auto clientCertificate = credential("TEST_CERT_A");
        const auto fingerprint = QString::fromLatin1(
            QSslCertificate(clientCertificate).digest(QCryptographicHash::Sha256).toHex());
        QDir().mkpath(dir.path() + "/binding");
        const QJsonObject savedPeers = approved ?
            QJsonObject{{fingerprint, QJsonObject{{"ready", true}, {"granted", true}}}} : QJsonObject();
        QVERIFY(PeerStore::write(dir.path() + "/binding/peers.json",
                                 {{"version", 1}, {"peers", savedPeers}}));
        HostManager host(nullptr, dir.path() + "/host", false);
        PeerManager manager(&host, credential("TEST_CERT_B"), credential("TEST_KEY_B"),
            dir.path() + "/binding", 0, QHostAddress::LocalHost,
            PeerManager::Mode(mode));
        manager.setSeamlessAvailable(availableAtHello);

        QSslSocket socket;
        socket.setLocalCertificate(QSslCertificate(clientCertificate));
        socket.setPrivateKey(QSslKey(credential("TEST_KEY_A"), QSsl::Rsa));
        connect(&socket, qOverload<const QList<QSslError>&>(&QSslSocket::sslErrors), &socket,
            [&socket](const QList<QSslError>& errors) { socket.ignoreSslErrors(errors); });
        socket.connectToHostEncrypted("127.0.0.1", quint16(manager.port()));
        QTRY_VERIFY_WITH_TIMEOUT(socket.isEncrypted(), 5000);
        QTRY_VERIFY_WITH_TIMEOUT(socket.canReadLine(), 5000);
        const auto hello = QJsonDocument::fromJson(socket.readLine()).object();
        QCOMPARE(hello["type"].toString(), QString("hello"));
        const bool advertised = hello["meta"].toObject()[DP_SEAMLESS_CAPABILITY].toInt() == DP_SEAMLESS_PROTOCOL_VERSION;
        QCOMPARE(advertised, mode == int(PeerManager::Mode::SeamlessHost) && availableAtHello);
        manager.setSeamlessAvailable(availableAtRequest);

        socket.write(QJsonDocument(QJsonObject{
            {"type", DP_MESSAGE_SEAMLESS_NEGOTIATE},
            {DP_SEAMLESS_VERSION_FIELD, version}, {DP_SESSION_MODE_FIELD, sessionMode}
        }).toJson(QJsonDocument::Compact) + '\n');
        QTRY_VERIFY_WITH_TIMEOUT(socket.canReadLine(), 5000);
        const auto result = QJsonDocument::fromJson(socket.readLine()).object();
        QCOMPARE(result["type"].toString(), QString(DP_MESSAGE_SEAMLESS_RESULT));
        QCOMPARE(result[DP_SEAMLESS_VERSION_FIELD].toInt(), DP_SEAMLESS_PROTOCOL_VERSION);
        QCOMPARE(result[DP_SESSION_MODE_FIELD].toString(), QString(DP_SESSION_MODE_SEAMLESS));
        QCOMPARE(result["accepted"].toBool(), accepted);
        QCOMPARE(result["code"].toString(), code);
        QTRY_COMPARE_WITH_TIMEOUT(socket.state(), QAbstractSocket::UnconnectedState, 5000);
}

void PeerBinding::seamlessInvitationUsesSidecarReadiness() {
        QTemporaryDir dir;
        UnavailableHost host(nullptr, dir.path() + "/host", false);
        QVERIFY(!host.available());
        PeerManager manager(&host, credential("TEST_CERT_B"), credential("TEST_KEY_B"),
            dir.path() + "/binding", 0, QHostAddress::LocalHost,
            PeerManager::Mode::SeamlessHost);
        manager.setSeamlessAvailable(false);
        QVERIFY(manager.createInvitation(QStringLiteral("127.0.0.1")).isEmpty());
        manager.setSeamlessAvailable(true);
        QVERIFY(!manager.createInvitation(QStringLiteral("127.0.0.1")).isEmpty());
        manager.setSeamlessAvailable(false);
        QVERIFY(manager.createInvitation(QStringLiteral("127.0.0.1")).isEmpty());
}

void PeerBinding::seamlessLifecycleRequiresAdmittedMode() {
        QTemporaryDir dir;
        const auto clientCertificate = credential("TEST_CERT_A");
        const auto fingerprint = QString::fromLatin1(
            QSslCertificate(clientCertificate).digest(QCryptographicHash::Sha256).toHex());
        QDir().mkpath(dir.path() + "/binding");
        QVERIFY(PeerStore::write(dir.path() + "/binding/peers.json",
            {{"version", 1}, {"peers", QJsonObject{{fingerprint,
                QJsonObject{{"ready", true}, {"granted", true}}}}}}));
        HostManager host(nullptr, dir.path() + "/host", false);
        PeerManager manager(&host, credential("TEST_CERT_B"), credential("TEST_KEY_B"),
            dir.path() + "/binding", 0, QHostAddress::LocalHost,
            PeerManager::Mode::SeamlessHost);
        manager.setSeamlessAvailable(true);

        QSslSocket socket;
        socket.setLocalCertificate(QSslCertificate(clientCertificate));
        socket.setPrivateKey(QSslKey(credential("TEST_KEY_A"), QSsl::Rsa));
        connect(&socket, qOverload<const QList<QSslError>&>(&QSslSocket::sslErrors), &socket,
            [&socket](const QList<QSslError>& errors) { socket.ignoreSslErrors(errors); });
        socket.connectToHostEncrypted("127.0.0.1", quint16(manager.port()));
        QTRY_VERIFY_WITH_TIMEOUT(socket.canReadLine(), 5000);
        socket.readLine();
        socket.write(QJsonDocument(QJsonObject{
            {"type", DP_MESSAGE_SEAMLESS_WINDOW_CREATE}, {"id", 1},
            {"width", 800}, {"height", 600}
        }).toJson(QJsonDocument::Compact) + '\n');
        QTRY_VERIFY_WITH_TIMEOUT(socket.canReadLine(), 5000);
        const auto result = QJsonDocument::fromJson(socket.readLine()).object();
        QCOMPARE(result["type"].toString(), QString(DP_MESSAGE_SEAMLESS_PROTOCOL_ERROR));
        QCOMPARE(result["code"].toString(), QString(DP_SEAMLESS_ERROR_WRONG_SESSION_MODE));
        QTRY_COMPARE_WITH_TIMEOUT(socket.state(), QAbstractSocket::UnconnectedState, 5000);
}

void PeerBinding::invitationPreviewAndConfirmation() {
        QTemporaryDir dir;
        HostManager host(nullptr, dir.path()+"/host", false);
        PeerManager server(&host, credential("TEST_CERT_B"), credential("TEST_KEY_B"), dir.path()+"/binding", 0, QHostAddress::LocalHost);
        const auto invitation = server.createInvitation("127.0.0.1");
        QVERIFY(!invitation.isEmpty());
        const QUrlQuery query(QUrl(invitation["uri"].toString()));
        QCOMPARE(query.queryItems().size(), 6);
        QCOMPARE(query.queryItemValue("entry", QUrl::FullyDecoded), QString("127.0.0.1:%1").arg(server.port()));
        QCOMPARE(query.queryItemValue("fp"), QString::fromLatin1(QSslCertificate(credential("TEST_CERT_B")).digest(QCryptographicHash::Sha256).toHex()));
        QCOMPARE(query.queryItemValue("id"), QUuid(host.identity()["hostId"].toString()).toString(QUuid::WithoutBraces).toLower());
        const auto token = query.queryItemValue("token"); QCOMPARE(token.size(), 43);
        QSignalSpy incoming(&server, &PeerManager::incomingRequest), finished(&server, &PeerManager::bindingFinished);
        auto start = [&](QSslSocket& socket) {
            socket.setLocalCertificate(QSslCertificate(credential("TEST_CERT_A")));
            socket.setPrivateKey(QSslKey(credential("TEST_KEY_A"), QSsl::Rsa));
            connect(&socket, qOverload<const QList<QSslError>&>(&QSslSocket::sslErrors), &socket,
                    [&socket](const QList<QSslError>& errors) { socket.ignoreSslErrors(errors); });
            socket.connectToHostEncrypted("127.0.0.1", server.port());
        };
        QSslSocket preview; start(preview);
        QTRY_VERIFY(preview.canReadLine());
        const auto hello = QJsonDocument::fromJson(preview.readLine()).object();
        QCOMPARE(hello["meta"].toObject()["pairingInvite"].toInt(), 1);
        QCOMPARE(QString::fromLatin1(preview.peerCertificate().digest(QCryptographicHash::Sha256).toHex()), query.queryItemValue("fp"));
        preview.abort(); QTest::qWait(30);
        QVERIFY(!server.busy()); QVERIFY(server.peers().isEmpty()); QCOMPARE(incoming.size(), 0);
        QVERIFY(!host.running());
        QVERIFY(PeerStore::read(dir.path()+"/host/state.json")["root"].toObject()["named_devices"].toArray().isEmpty());
        QSslSocket confirmed; start(confirmed); QTRY_VERIFY(confirmed.canReadLine()); confirmed.readLine();
        const auto tx = QUuid::createUuid().toString(QUuid::WithoutBraces);
        const QJsonObject request{{"type","request"},{"tx",tx},{"inviteToken",token},
            {"meta",QJsonObject{{"version",1},{"clientBinding",1},{"role","client"},{"name","Invited tablet"}}}};
        confirmed.write(QJsonDocument(request).toJson(QJsonDocument::Compact)+'\n');
        QStringList types;
        QTRY_VERIFY_WITH_TIMEOUT([&] {
            while (confirmed.canReadLine()) {
                const auto frame = QJsonDocument::fromJson(confirmed.readLine()).object();
                types.append(frame["type"].toString());
            }
            return types.contains("ready");
        }(), 7000);
        QCOMPARE(types, QStringList({"pending", "accept", "ready"}));
        QCOMPARE(incoming.size(), 0); QCOMPARE(finished.size(), 0);
        QVERIFY(!server.peers().first().toMap()["ready"].toBool());
        confirmed.write(QJsonDocument(QJsonObject{{"type","client-ready"},{"tx",tx}}).toJson(QJsonDocument::Compact)+'\n');
        QTRY_VERIFY(confirmed.canReadLine());
        QCOMPARE(QJsonDocument::fromJson(confirmed.readLine()).object()["type"].toString(), QString("bound"));
        QCOMPARE(finished.size(), 1); QVERIFY(finished.first()[1].toBool()); QVERIFY(!server.busy());
        QVERIFY(server.peers().first().toMap()["ready"].toBool());
        const auto saved = QJsonDocument(PeerStore::read(dir.path()+"/binding/peers.json")).toJson();
        QVERIFY(!saved.contains(token.toUtf8())); QVERIFY(!saved.contains("inviteToken"));
        QVERIFY(!server.status().contains(token));
        QSslSocket replay; start(replay); QTRY_VERIFY(replay.canReadLine()); replay.readLine();
        replay.write(QJsonDocument(request).toJson(QJsonDocument::Compact)+'\n');
        QTRY_COMPARE(replay.state(), QAbstractSocket::UnconnectedState);
        QCOMPARE(finished.size(), 1); QCOMPARE(server.peers().size(), 1); QCOMPARE(incoming.size(), 0);
        host.stop(); QTRY_VERIFY(!host.running());
}

void PeerBinding::invitationFailures_data() {
        QTest::addColumn<QString>("scenario");
        for (const char* scenario : {"wrong-token", "null-token", "expired", "revoked", "replaced", "restart", "invalid-meta", "invalid-tx", "mutual", "busy", "unavailable", "trust-failure"})
            QTest::newRow(scenario) << QString(scenario);
}

void PeerBinding::invitationFailures() {
        QFETCH(QString, scenario);
        QTemporaryDir dir;
        InvitationHost host(nullptr, dir.path()+"/host", false);
        auto makeServer = [&] { return std::make_unique<PeerManager>(&host, credential("TEST_CERT_B"), credential("TEST_KEY_B"), dir.path()+"/binding", 0, QHostAddress::LocalHost); };
        auto server = makeServer();
        auto invitation = server->createInvitation("127.0.0.1", scenario == "expired" ? 1 : 300);
        QVERIFY(!invitation.isEmpty());
        QJsonValue token = QUrlQuery(QUrl(invitation["uri"].toString())).queryItemValue("token");
        if (scenario == "wrong-token") token = QString(43, 'A');
        if (scenario == "null-token") token = QJsonValue(QJsonValue::Null);
        if (scenario == "expired") QTest::qWait(1100);
        if (scenario == "revoked") QVERIFY(server->revokeInvitation());
        if (scenario == "replaced") QVERIFY(!server->createInvitation("127.0.0.1:443").isEmpty());
        if (scenario == "restart") { server.reset(); server = makeServer(); }
        if (scenario == "unavailable") host.enabled = false;
        QSignalSpy incoming(server.get(), &PeerManager::incomingRequest);
        auto start = [&](QSslSocket& socket) {
            socket.setLocalCertificate(QSslCertificate(credential("TEST_CERT_A")));
            socket.setPrivateKey(QSslKey(credential("TEST_KEY_A"), QSsl::Rsa));
            connect(&socket, qOverload<const QList<QSslError>&>(&QSslSocket::sslErrors), &socket,
                    [&socket](const QList<QSslError>& errors) { socket.ignoreSslErrors(errors); });
            socket.connectToHostEncrypted("127.0.0.1", server->port());
        };
        const auto tx = QUuid::createUuid().toString(QUuid::WithoutBraces);
        QJsonObject meta{{"version",1},{"clientBinding",1},{"role","client"},{"name","Invited tablet"}};
        QSslSocket manual;
        if (scenario == "busy") {
            start(manual); QTRY_VERIFY(manual.canReadLine()); manual.readLine();
            manual.write(QJsonDocument(QJsonObject{{"type","request"},{"tx",tx},{"meta",meta}}).toJson(QJsonDocument::Compact)+'\n');
            QTRY_COMPARE(server->requestId(), tx); QCOMPARE(incoming.size(), 1);
        }
        if (scenario == "invalid-meta") meta["name"] = "";
        if (scenario == "mutual") {
            meta.remove("role"); meta["hostId"] = QUuid::createUuid().toString(QUuid::WithoutBraces);
            meta["hostCert"] = QString::fromUtf8(credential("TEST_CERT_A")); meta["hostPort"] = 48989; meta["bindingPort"] = 48991;
        }
        QLockFile denied(dir.path()+"/host/instance.lock");
        if (scenario == "trust-failure") QVERIFY(denied.tryLock());
        QSslSocket socket; start(socket); QTRY_VERIFY(socket.canReadLine()); socket.readLine();
        socket.write(QJsonDocument(QJsonObject{{"type","request"},{"tx",scenario == "invalid-tx" ? "bad" : tx},
            {"inviteToken",token},{"meta",meta}}).toJson(QJsonDocument::Compact)+'\n');
        QTRY_COMPARE_WITH_TIMEOUT(socket.state(), QAbstractSocket::UnconnectedState, 7000);
        QCOMPARE(incoming.size(), scenario == "busy" ? 1 : 0);
        if (scenario == "busy") { QCOMPARE(server->requestId(), tx); server->reject(tx); }
        QVERIFY(!server->busy()); QVERIFY(!host.running());
        const bool preserved = QStringList{"wrong-token","null-token","replaced","invalid-meta","invalid-tx","mutual","busy","unavailable"}.contains(scenario);
        QCOMPARE(server->revokeInvitation(), preserved);
        for (const auto& peer : server->peers()) QVERIFY(!peer.toMap()["ready"].toBool());
        QVERIFY(PeerStore::read(dir.path()+"/host/state.json")["root"].toObject()["named_devices"].toArray().isEmpty());
}

void PeerBinding::invitationConcurrentConfirmations() {
        QTemporaryDir dir;
        HostManager host(nullptr, dir.path()+"/host", false);
        PeerManager server(&host, credential("TEST_CERT_B"), credential("TEST_KEY_B"), dir.path()+"/binding", 0, QHostAddress::LocalHost);
        const auto invitation = server.createInvitation("127.0.0.1"); QVERIFY(!invitation.isEmpty());
        const auto token = QUrlQuery(QUrl(invitation["uri"].toString())).queryItemValue("token");
        QSslSocket a, b;
        for (auto socket : {&a, &b}) {
            const bool first = socket == &a;
            socket->setLocalCertificate(QSslCertificate(credential(first ? "TEST_CERT_A" : "TEST_CERT_C")));
            socket->setPrivateKey(QSslKey(credential(first ? "TEST_KEY_A" : "TEST_KEY_C"), QSsl::Rsa));
            connect(socket, qOverload<const QList<QSslError>&>(&QSslSocket::sslErrors), socket,
                    [socket](const QList<QSslError>& errors) { socket->ignoreSslErrors(errors); });
            socket->connectToHostEncrypted("127.0.0.1", server.port());
            QTRY_VERIFY(socket->canReadLine()); socket->readLine();
        }
        const auto tx = QUuid::createUuid().toString(QUuid::WithoutBraces);
        const auto request = QJsonDocument(QJsonObject{{"type","request"},{"tx",tx},{"inviteToken",token},
            {"meta",QJsonObject{{"version",1},{"clientBinding",1},{"role","client"},{"name","Racing tablet"}}}}).toJson(QJsonDocument::Compact)+'\n';
        // Both clients enqueue confirmation before the event loop can process either.
        a.write(request); a.flush(); b.write(request); b.flush();
        QStringList aTypes, bTypes;
        QTRY_VERIFY_WITH_TIMEOUT([&] {
            for (auto socket : {&a, &b}) while (socket->canReadLine()) {
                auto& types = socket == &a ? aTypes : bTypes;
                types.append(QJsonDocument::fromJson(socket->readLine()).object()["type"].toString());
            }
            return aTypes.contains("ready") || bTypes.contains("ready");
        }(), 7000);
        QCOMPARE(aTypes.count("accept") + bTypes.count("accept"), 1);
        auto winner = aTypes.contains("ready") ? &a : &b;
        auto loser = winner == &a ? &b : &a;
        QTRY_COMPARE(loser->state(), QAbstractSocket::UnconnectedState);
        winner->write(QJsonDocument(QJsonObject{{"type","client-ready"},{"tx",tx}}).toJson(QJsonDocument::Compact)+'\n');
        QTRY_VERIFY(!server.busy()); QCOMPARE(server.peers().size(), 1);
        QVERIFY(server.peers().first().toMap()["ready"].toBool()); QVERIFY(!server.revokeInvitation());
        QCOMPARE(PeerStore::read(dir.path()+"/host/state.json")["root"].toObject()["named_devices"].toArray().size(), 1);
        host.stop(); QTRY_VERIFY(!host.running());
}

void PeerBinding::concurrentControlWhileBinding() {
        QTemporaryDir dir;
        const auto cert = credential("TEST_CERT_A"), key = credential("TEST_KEY_A");
        const auto peerId = SessionGraph::identity(QSslCertificate(cert));
        QVERIFY(QDir().mkpath(dir.path()+"/binding"));
        QVERIFY(PeerStore::write(dir.path()+"/binding/peers.json", {{"version",1},
            {"peers",QJsonObject{{peerId,QJsonObject{{"ready",true},{"granted",true}}}}}}));
        HostManager host(nullptr,dir.path()+"/host");
        PeerManager manager(&host,credential("TEST_CERT_B"),credential("TEST_KEY_B"),dir.path()+"/binding",0,QHostAddress::LocalHost);
        auto start = [&](QSslSocket& socket) {
            socket.setLocalCertificate(QSslCertificate(cert)); socket.setPrivateKey(QSslKey(key,QSsl::Rsa));
            connect(&socket,qOverload<const QList<QSslError>&>(&QSslSocket::sslErrors),&socket,
                    [&socket](const QList<QSslError>& errors){socket.ignoreSslErrors(errors);});
            socket.connectToHostEncrypted("127.0.0.1",manager.port());
        };
        auto send = [](QSslSocket& socket,const QJsonObject& frame) {
            socket.write(QJsonDocument(frame).toJson(QJsonDocument::Compact)+'\n');
        };
        QTcpSocket stalled; stalled.connectToHost(QHostAddress::LocalHost,manager.port());
        QTRY_COMPARE(stalled.state(),QAbstractSocket::ConnectedState);
        // The original stalled TLS candidate stays open while a fresh retry succeeds.
        QSslSocket endpoint; start(endpoint); QTRY_VERIFY(endpoint.isEncrypted());
        QTRY_VERIFY(endpoint.canReadLine()); endpoint.readLine();
        send(endpoint,{{"type","endpoint-query"}});
        QTRY_VERIFY(endpoint.canReadLine());
        QCOMPARE(QJsonDocument::fromJson(endpoint.readLine()).object()["type"].toString(),QString("endpoint-result"));
        QCOMPARE(stalled.state(),QAbstractSocket::ConnectedState);
        stalled.abort();
        QSslSocket binding;
        start(binding); QTRY_VERIFY(binding.isEncrypted());
        QTRY_VERIFY(binding.canReadLine()); binding.readLine();
        const auto tx=QUuid::createUuid().toString(QUuid::WithoutBraces);
        const QJsonObject meta{{"version",1},{"clientBinding",1},{"role","client"},{"name","Test tablet"}};
        send(binding,{{"type","request"},{"tx",tx},{"meta",meta}});
        QTRY_COMPARE(manager.requestId(),tx);
        const auto status = manager.status();
        // A second binding must not replace the existing approval or its status.
        QSslSocket rival; start(rival); QTRY_VERIFY(rival.isEncrypted());
        QTRY_VERIFY(rival.canReadLine()); rival.readLine();
        send(rival,{{"type","request"},{"tx",QUuid::createUuid().toString()},{"meta",meta}});
        QTRY_COMPARE(rival.state(),QAbstractSocket::UnconnectedState);
        QCOMPARE(manager.requestId(),tx); QCOMPARE(manager.status(),status);
        // Fresh simultaneous TLS sockets exercise classification and prompt cleanup.
        for (int round=0; round<64; ++round) {
            std::vector<std::unique_ptr<QSslSocket>> sockets;
            for(int i=0;i<8;++i) { sockets.emplace_back(new QSslSocket); start(*sockets.back()); }
            for(auto& socket:sockets) {
                QTRY_VERIFY_WITH_TIMEOUT(socket->isEncrypted(),5000);
                QTRY_VERIFY(socket->canReadLine()); socket->readLine();
                send(*socket,{{"type","session-path"},{"path",QJsonArray{peerId}}});
            }
            for(auto& socket:sockets) {
                QTRY_VERIFY_WITH_TIMEOUT(socket->canReadLine(),5000);
                const auto result=QJsonDocument::fromJson(socket->readLine()).object();
                QCOMPARE(result["type"].toString(),QString("session-path-result"));
                QVERIFY(result["safe"].toBool());
                QTRY_COMPARE(socket->state(),QAbstractSocket::UnconnectedState);
            }
            QCOMPARE(manager.requestId(),tx); QCOMPARE(manager.status(),status);
        }
        manager.reject(tx); QTRY_VERIFY(!manager.busy());
        QTRY_VERIFY(manager.findChildren<QSslSocket*>().isEmpty());
        // Slow handshakes are bounded, and disconnecting them restores capacity.
        std::vector<std::unique_ptr<QTcpSocket>> slow;
        for(int i=0;i<64;++i) {
            slow.emplace_back(new QTcpSocket);
            slow.back()->connectToHost(QHostAddress::LocalHost,manager.port());
            QTRY_COMPARE(slow.back()->state(),QAbstractSocket::ConnectedState);
            QTRY_COMPARE(manager.findChildren<QSslSocket*>().size(),i+1);
        }
        QTRY_COMPARE(manager.findChildren<QSslSocket*>().size(),64);
        QTcpSocket overflow; overflow.connectToHost(QHostAddress::LocalHost,manager.port());
        QSignalSpy disconnected(&overflow,&QTcpSocket::disconnected);
        QTRY_VERIFY(!disconnected.isEmpty());
        for(auto& socket:slow) socket->abort();
        QTest::qWait(100);
        QSslSocket recovered; start(recovered); QTRY_VERIFY(recovered.isEncrypted());
}

void PeerBinding::sessionGraph_data() {
        QTest::addColumn<QString>("scenario");
        for (const char* item : {"chain", "fanout-safe", "fanout-cycle", "fanout-unreachable", "reciprocal", "three-cycle", "simultaneous", "takeover-cycle", "unreachable", "old-desktop", "old-mobile", "reservation-lifetime"})
            QTest::newRow(item) << QString(item);
}

void PeerBinding::sessionGraph() {
        QFETCH(QString, scenario);
        QTemporaryDir dir;
        const QList<QByteArray> certs{credential("TEST_CERT_A"),credential("TEST_CERT_B"),credential("TEST_CERT_C")};
        const QList<QByteArray> keys{credential("TEST_KEY_A"),credential("TEST_KEY_B"),credential("TEST_KEY_C")};
        QStringList ids;
        for (const auto& cert : certs) ids << SessionGraph::identity(QSslCertificate(cert));
        std::vector<std::unique_ptr<HostManager>> hosts;
        std::vector<std::unique_ptr<PeerManager>> peers;
        QStringList tokens{"edge-a", "edge-b", "edge-c"};
        struct Cleanup {
            QStringList ids, tokens;
            ~Cleanup() { for (int i=0;i<ids.size();++i) { SessionGraph::release(ids[i],tokens[i]); SessionGraph::release(ids[i],"second-branch"); } }
        } cleanup{ids,tokens};
        for (int i=0;i<3;++i) {
            const auto base = dir.path()+QString("/%1").arg(i);
            QDir().mkpath(base+"/binding"); QJsonObject records;
            for (int j=0;j<3;++j) if (i!=j) {
                QJsonObject record{{"ready",true},{"granted",true}};
                if (scenario=="old-mobile" && j==0) record["role"]="client";
                records[ids[j]]=record;
            }
            QVERIFY(PeerStore::write(base+"/binding/peers.json",{{"version",1},{"peers",records}}));
            hosts.emplace_back(new HostManager(nullptr,base+"/host"));
            peers.emplace_back(new PeerManager(hosts.back().get(),certs[i],keys[i],base+"/binding",0,QHostAddress::LocalHost));
            hosts.back()->start(2560,1440);
            QTRY_VERIFY_WITH_TIMEOUT(hosts.back()->canPair() && QFile::exists(base+"/host/management-ready") && QFile::exists(base+"/host/test-sessions.json"),5000);
        }
        auto edge = [&](int from,int to) {
            return SessionGraph::Edge{tokens[from],"127.0.0.1",quint16(peers[to]->port()),QSslCertificate(certs[to]),certs[from],keys[from]};
        };
        auto reserve = [&](int from,int to) { return SessionGraph::reserve(ids[from],edge(from,to)); };
        auto receive = [&](QSslSocket& socket) {
            QElapsedTimer timer; timer.start();
            while (!socket.canReadLine() && timer.elapsed()<7000) QTest::qWait(5);
            return QJsonDocument::fromJson(socket.readLine()).object();
        };
        auto connectPeer = [&](QSslSocket& socket,int from,int to) {
            socket.setLocalCertificate(QSslCertificate(certs[from])); socket.setPrivateKey(QSslKey(keys[from],QSsl::Rsa));
            connect(&socket,qOverload<const QList<QSslError>&>(&QSslSocket::sslErrors),&socket,[&socket](const QList<QSslError>& errors){socket.ignoreSslErrors(errors);});
            socket.connectToHostEncrypted("127.0.0.1",peers[to]->port());
            QTRY_VERIFY_WITH_TIMEOUT(socket.isEncrypted(),5000);
            QCOMPARE(receive(socket)["meta"].toObject()["sessionTopology"].toInt(),1);
        };
        auto send = [](QSslSocket& socket,QJsonObject message) { socket.write(QJsonDocument(message).toJson(QJsonDocument::Compact)+'\n'); };
        const QJsonObject query{{"type","session-status"},{"sessionTakeover",1},{"sessionTopology",1}};
        auto state = [&](int i) { return PeerStore::read(dir.path()+QString("/%1/host/test-sessions.json").arg(i)); };
        if (scenario=="reservation-lifetime") {
            QVERIFY(!reserve(0,0)); QVERIFY(reserve(0,1)); QVERIFY(!reserve(0,2));
            SessionGraph::release(ids[0],"stale-token"); QCOMPARE(SessionGraph::snapshot(ids[0]).first.token,tokens[0]);
            SessionGraph::release(ids[0],tokens[0]); QVERIFY(reserve(0,2)); return;
        }
        if (scenario.startsWith("fanout-")) {
            QVERIFY(reserve(0,1));
            auto second=edge(0,2); second.token="second-branch";
            if(scenario=="fanout-unreachable") second.port=1;
            QVERIFY(SessionGraph::reserve(ids[0],second));
            if(scenario=="fanout-cycle") QVERIFY(reserve(2,0));
            bool complete=false; QString code;
            QObject probes;
            SessionGraph::check(ids[0],{QString(64,'f')},&probes,[&](QString result){code=result;complete=true;});
            QTRY_VERIFY_WITH_TIMEOUT(complete,7000);
            QCOMPARE(code,scenario=="fanout-safe" ? QString() : scenario=="fanout-cycle" ? QString("cycle") : QString("topology-unavailable"));
            QCOMPARE(SessionGraph::branches(ids[0]).first.size(),2);
            SessionGraph::release(ids[0],"second-branch");
            QCOMPARE(SessionGraph::branches(ids[0]).first.size(),1);
            return;
        }
        QSslSocket a,b,c;
        if (scenario=="old-desktop" || scenario=="old-mobile") {
            connectPeer(a,0,1); auto legacy=query; legacy.remove("sessionTopology"); send(a,legacy);
            const auto result=receive(a);
            if(scenario=="old-mobile") QVERIFY(result["admitted"].toBool());
            else { QCOMPARE(result["code"].toString(),QString("topology-unsupported")); QVERIFY(state(1)["lease"].toString().isEmpty()); }
            return;
        }
        QVERIFY(reserve(0,1)); connectPeer(a,0,1);
        if(scenario=="simultaneous") { QVERIFY(reserve(1,2)); QVERIFY(reserve(2,0)); }
        send(a,query); auto result=receive(a);
        if(scenario=="simultaneous") {
            QCOMPARE(result["code"].toString(),QString("cycle"));
            connectPeer(b,1,2); connectPeer(c,2,0); send(b,query); send(c,query);
            QCOMPARE(receive(b)["code"].toString(),QString("cycle")); QCOMPARE(receive(c)["code"].toString(),QString("cycle"));
            for(int i=0;i<3;++i) QVERIFY(state(i)["lease"].toString().isEmpty()); return;
        }
        QVERIFY(result["admitted"].toBool()); const auto oldB=state(1);
        if(scenario=="takeover-cycle") {
            QVERIFY(reserve(2,1)); connectPeer(c,2,1); send(c,query); const auto occupied=receive(c);
            QVERIFY(occupied["busy"].toBool()); QVERIFY(!occupied["challenge"].toString().isEmpty());
            QVERIFY(reserve(1,2));
            send(c,{{"type","session-takeover"},{"challenge",occupied["challenge"]}});
            QCOMPARE(receive(c)["code"].toString(),QString("cycle")); QCOMPARE(state(1),oldB); return;
        }
        if(scenario=="reciprocal") {
            QVERIFY(reserve(1,0)); connectPeer(b,1,0); send(b,query);
            QCOMPARE(receive(b)["code"].toString(),QString("cycle")); QCOMPARE(state(1),oldB);
            SessionGraph::release(ids[1],tokens[1]); SessionGraph::release(ids[0],tokens[0]);
            QVERIFY(reserve(1,0)); send(b,query); QVERIFY(receive(b)["admitted"].toBool()); return;
        }
        if(scenario=="unreachable") {
            auto broken=edge(1,2); broken.port=1; QVERIFY(SessionGraph::reserve(ids[1],broken));
            QVERIFY(reserve(2,0)); connectPeer(c,2,0); send(c,query);
            QCOMPARE(receive(c)["code"].toString(),QString("topology-unavailable")); QCOMPARE(state(1),oldB); return;
        }
        QVERIFY(reserve(1,2)); connectPeer(b,1,2); send(b,query); QVERIFY(receive(b)["admitted"].toBool());
        if(scenario=="three-cycle") {
            QVERIFY(reserve(2,0)); connectPeer(c,2,0); send(c,query);
            QCOMPARE(receive(c)["code"].toString(),QString("cycle")); QCOMPARE(state(1),oldB);
            QVERIFY(state(0)["lease"].toString().isEmpty());
        }
}

void PeerBinding::sessionAdmission_data() {
        QTest::addColumn<QString>("scenario");
        for (const char* name : {"host-capture-loss", "host-explicit-stop", "recover-owner", "recover-before-eof", "recover-wrong-token", "recover-wrong-identity", "release-explicit", "release-suspended-same-peer", "release-suspended-disconnect-before-resize", "release-suspended-other-peer", "release-suspended-policy-change", "release-suspended-revoked", "release-suspended-invalid", "client-window", "video-pause", "video-legacy", "video-stale", "video-intruder", "rate-live", "rate-recorded", "rate-legacy", "rate-intruder", "rate-invalid", "rate-saver-invalid", "rate-saver-conflict", "seamless-preflight-active-link"}) QTest::newRow(name) << QString(name);
        QFile fixtures(qEnvironmentVariable("TEST_CORE_SESSION_CASES"));
        QVERIFY(fixtures.open(QIODevice::ReadOnly));
        for (const auto& entry : QJsonDocument::fromJson(fixtures.readAll()).object()["scenarios"].toArray()) {
            const auto name = entry.toObject()["name"].toString();
            QTest::newRow(qPrintable(name)) << name;
        }
}

void PeerBinding::sessionAdmission() {
        QFETCH(QString, scenario);
        QTemporaryDir dir;
        auto fp = [](const QByteArray& cert) { return QString::fromLatin1(QSslCertificate(cert).digest(QCryptographicHash::Sha256).toHex()); };
        QJsonObject peers{{fp(credential("TEST_CERT_A")), QJsonObject{{"ready", true}, {"granted", true}}}};
        if (scenario != "unapproved") peers[fp(credential("TEST_CERT_C"))] = QJsonObject{{"ready", true}, {"granted", true}};
        QDir().mkpath(dir.path()+"/binding");
        QVERIFY(PeerStore::write(dir.path()+"/binding/peers.json", {{"version",1},{"peers",peers}}));
        HostManager host(nullptr,dir.path()+"/host");
        PeerManager manager(&host,credential("TEST_CERT_B"),credential("TEST_KEY_B"),dir.path()+"/binding",0,QHostAddress::LocalHost);
        host.start(2560,1440);
        const auto statePath = dir.path()+"/host/test-sessions.json";
        QTRY_VERIFY_WITH_TIMEOUT(host.adaptiveDisplayAvailable() && QFile::exists(statePath),5000);
        auto state = [&] { QFile file(statePath); (void)file.open(QIODevice::ReadOnly); return QJsonDocument::fromJson(file.readAll()).object(); };
        auto writeState = [&](QJsonObject object) { QFile file(statePath); QVERIFY(file.open(QIODevice::WriteOnly)); file.write(QJsonDocument(object).toJson()); };
        auto connectPeer = [&](QSslSocket& socket, const char* cert, const char* key) {
            socket.setLocalCertificate(QSslCertificate(credential(cert)));
            socket.setPrivateKey(QSslKey(credential(key),QSsl::Rsa));
            connect(&socket,qOverload<const QList<QSslError>&>(&QSslSocket::sslErrors),&socket,[&socket](const QList<QSslError>& errors){socket.ignoreSslErrors(errors);});
            socket.connectToHostEncrypted("127.0.0.1",quint16(manager.port()));
            QTRY_VERIFY_WITH_TIMEOUT(socket.isEncrypted(),5000);
            QTRY_VERIFY_WITH_TIMEOUT(socket.canReadLine(),5000);
            const auto hello = QJsonDocument::fromJson(socket.readLine()).object();
            QCOMPARE(hello["meta"].toObject()["sessionTakeover"].toInt(), 1);
        };
        auto send = [](QSslSocket& socket, QJsonObject object) { socket.write(QJsonDocument(object).toJson(QJsonDocument::Compact)+'\n'); };
        auto receive = [](QSslSocket& socket) {
            QElapsedTimer timer; timer.start();
            while (!socket.canReadLine() && timer.elapsed() < 6000) QTest::qWait(10);
            return QJsonDocument::fromJson(socket.readLine()).object();
        };
        const QJsonObject query{{"type","session-status"},{"sessionTakeover",1},{"sessionTopology",1}};
        const QJsonObject resize{{"type","display-resize"},{"seq",1},{"width",1920},{"height",1080},{"scale",1}};
        QSslSocket old, incoming, rival;
        if (scenario == "seamless-preflight-active-link") {
            connectPeer(old,"TEST_CERT_A","TEST_KEY_A");
            send(old,query); QVERIFY(receive(old)["admitted"].toBool());
            send(old,resize); QVERIFY(!receive(old).contains("error"));
            QSignalSpy restored(&host,&HostManager::displayResized);
            send(old,{{"type",DP_MESSAGE_SEAMLESS_NEGOTIATE},
                      {DP_SESSION_MODE_FIELD,DP_SESSION_MODE_SEAMLESS},
                      {DP_SEAMLESS_VERSION_FIELD,DP_SEAMLESS_PROTOCOL_VERSION}});
            QTRY_COMPARE_WITH_TIMEOUT(old.state(),QAbstractSocket::UnconnectedState,5000);
            QTRY_VERIFY_WITH_TIMEOUT(state()["lease"].toString().isEmpty(),5000);
            QTRY_VERIFY_WITH_TIMEOUT(!restored.isEmpty(),5000);
            // The rejected cross-mode preflight must leave no stale owner
            // pointer: a fresh approved connection can be admitted normally.
            connectPeer(incoming,"TEST_CERT_A","TEST_KEY_A");
            send(incoming,query); QVERIFY(receive(incoming)["admitted"].toBool());
            incoming.abort(); host.stop(); return;
        }
        if (scenario.startsWith("host-")) {
            auto lifecycleQuery = query; lifecycleQuery["sessionLifecycle"] = 1;
            connectPeer(old,"TEST_CERT_A","TEST_KEY_A"); send(old,lifecycleQuery);
            const auto admitted = receive(old); QVERIFY(admitted["admitted"].toBool());
            const auto token = admitted["resumeToken"].toString(); QVERIFY(!token.isEmpty());
            send(old,resize); QVERIFY(!receive(old).contains("error"));
            QSignalSpy stopping(&host, &HostManager::sessionHostStopping);
            if (scenario == "host-explicit-stop") host.stop();
            else {
                QFile pid(dir.path()+"/host/display-pid"); QVERIFY(pid.open(QIODevice::ReadOnly));
                QCOMPARE(QProcess::execute("kill", {"-TERM", QString::fromUtf8(pid.readAll()).trimmed()}), 0);
            }
            QTRY_VERIFY_WITH_TIMEOUT(!stopping.isEmpty(), 5000);
            QCOMPARE(stopping.first().first().toBool(), scenario == "host-capture-loss");
            QTRY_COMPARE_WITH_TIMEOUT(old.state(), QAbstractSocket::UnconnectedState, 5000);
            const auto final = QJsonDocument::fromJson(old.readAll().trimmed()).object();
            if (scenario == "host-explicit-stop") {
                QCOMPARE(final["type"].toString(), QString(DP_MESSAGE_SESSION_ENDED));
                QTest::qWait(5500); QVERIFY(!host.running());
            } else {
                QVERIFY(final.isEmpty());
                QTRY_VERIFY_WITH_TIMEOUT(host.adaptiveDisplayAvailable() && state()["lease"].toString().isEmpty(), 12000);
                connectPeer(incoming,"TEST_CERT_A","TEST_KEY_A");
                lifecycleQuery["resumeToken"] = token;
                send(incoming,lifecycleQuery); const auto recovered = receive(incoming);
                QVERIFY(recovered["admitted"].toBool());
                QVERIFY(recovered["resumeToken"].toString() != token);
                QCOMPARE(state()["takeovers"].toInt(), 0);
            }
            incoming.abort(); host.stop(); return;
        }
        if (scenario.startsWith("release-suspended-")) {
            auto lifecycleQuery = query; lifecycleQuery["sessionLifecycle"] = 1;
            connectPeer(old,"TEST_CERT_A","TEST_KEY_A"); send(old,lifecycleQuery);
            const auto admitted = receive(old); QVERIFY(admitted["admitted"].toBool());
            auto parkedResize = resize; parkedResize["width"] = 1332; parkedResize["height"] = 1600; parkedResize["scale"] = 2; parkedResize["displayPolicy"] = 0;
            send(old,parkedResize); QVERIFY(!receive(old).contains("error"));
            QSignalSpy resized(&host,&HostManager::displayResized);
            if (scenario == "release-suspended-invalid") {
                send(old,{{"type","session-release"},{"suspended","yes"}});
                QTRY_VERIFY(state()["lease"].toString().isEmpty());
                QVERIFY(!host.displayParked());
                QTRY_VERIFY_WITH_TIMEOUT(!resized.isEmpty() && resized.first().first().toInt() < 0, 25000);
                host.stop(); return;
            }
            send(old,{{"type","session-release"},{"suspended",true}});
            QTRY_COMPARE_WITH_TIMEOUT(old.state(),QAbstractSocket::UnconnectedState,5000);
            QTRY_VERIFY(state()["lease"].toString().isEmpty());
            QVERIFY(host.displayParked());
            QCOMPARE(host.parkedDisplayOwner(), fp(credential("TEST_CERT_A")));
            QCOMPARE(host.parkedDisplayPolicy(), 0);
#ifdef Q_OS_MACOS
            QTRY_VERIFY(QFile::exists(dir.path()+"/host/display-parked"));
#endif
            QTest::qWait(400);
            QCOMPARE(resized.size(), 0);
            if (scenario == "release-suspended-revoked") {
                manager.revoke(fp(credential("TEST_CERT_A")));
                QTRY_VERIFY(!manager.busy());
                QVERIFY(!host.displayParked());
                QTRY_VERIFY_WITH_TIMEOUT(!resized.isEmpty() && resized.first().first().toInt() < 0, 25000);
                host.stop(); return;
            }
            if (scenario == "release-suspended-other-peer") {
                connectPeer(incoming,"TEST_CERT_C","TEST_KEY_C"); send(incoming,lifecycleQuery);
                const auto next = receive(incoming);
                QVERIFY(next["admitted"].toBool());
                QVERIFY(!next["busy"].toBool());
                QCOMPARE(state()["takeovers"].toInt(), 0);
                QVERIFY(!host.displayParked());
                QCOMPARE(resized.size(), 1);
                QVERIFY(resized.first().first().toInt() < 0);
                incoming.abort(); host.stop(); return;
            }
            connectPeer(incoming,"TEST_CERT_A","TEST_KEY_A"); send(incoming,lifecycleQuery);
            const auto resumed = receive(incoming);
            QVERIFY(resumed["admitted"].toBool());
            QCOMPARE(state()["takeovers"].toInt(), 0);
            QCOMPARE(resized.size(), 0);
            if (scenario == "release-suspended-disconnect-before-resize") {
                send(incoming,{{"type","session-release"}});
                QTRY_VERIFY(state()["lease"].toString().isEmpty());
                QVERIFY(!host.displayParked());
                QTRY_VERIFY_WITH_TIMEOUT(!resized.isEmpty() && resized.first().first().toInt() < 0, 15000);
                host.stop(); return;
            }
            auto nextResize = parkedResize;
            if (scenario == "release-suspended-policy-change") nextResize["displayPolicy"] = 2;
            send(incoming,nextResize);
            const auto reply = receive(incoming);
            QVERIFY2(!reply.contains("error"), qPrintable(reply["error"].toString()));
            QVERIFY(!host.displayParked());
            if (scenario == "release-suspended-same-peer") {
                QCOMPARE(resized.size(), 1);
                QCOMPARE(resized.first().first().toInt(), 1);
            } else {
                QCOMPARE(resized.size(), 2);
                QVERIFY(resized.at(0).first().toInt() < 0);
                QCOMPARE(resized.at(1).first().toInt(), 1);
            }
            resized.clear();
            send(incoming,{{"type","session-release"}});
            QTRY_VERIFY(state()["lease"].toString().isEmpty());
            QVERIFY(!host.displayParked());
            QTRY_VERIFY(!resized.isEmpty() && resized.first().first().toInt() < 0);
            host.stop(); return;
        }
        if (scenario.startsWith("recover-") || scenario == "release-explicit") {
            auto lifecycleQuery = query; lifecycleQuery["sessionLifecycle"] = 1;
            connectPeer(old,"TEST_CERT_A","TEST_KEY_A"); send(old,lifecycleQuery);
            const auto admitted = receive(old); QVERIFY(admitted["admitted"].toBool());
            const auto token = admitted["resumeToken"].toString(); QVERIFY(!token.isEmpty());
            send(old,resize); QVERIFY(!receive(old).contains("error"));
            QSignalSpy restored(&host,&HostManager::displayResized);
            if (scenario == "release-explicit") {
                send(old,{{"type","session-release"}});
                QTRY_VERIFY(state()["lease"].toString().isEmpty());
                QTRY_VERIFY(!restored.isEmpty());
            } else {
                if (scenario != "recover-before-eof") old.abort();
                QTest::qWait(400);
                QCOMPARE(state()["lease"].toString(), token);
                QCOMPARE(restored.size(),0); // No display churn on transport loss.
                const bool same = scenario != "recover-wrong-identity";
                connectPeer(incoming,same ? "TEST_CERT_A" : "TEST_CERT_C",same ? "TEST_KEY_A" : "TEST_KEY_C");
                lifecycleQuery["resumeToken"] = scenario == "recover-wrong-token" ? "invalid" : token;
                send(incoming,lifecycleQuery); const auto recovered = receive(incoming);
                if (scenario == "recover-owner" || scenario == "recover-before-eof") {
                    QVERIFY(recovered["admitted"].toBool()); QCOMPARE(recovered["resumeToken"].toString(),token);
                    QCOMPARE(restored.size(),0);
                    send(incoming,{{"type","display-ping"}}); QCOMPARE(receive(incoming)["type"].toString(),QString("display-pong"));
                    send(incoming,{{"type","session-release"}}); QTRY_VERIFY(state()["lease"].toString().isEmpty());
                } else { QVERIFY(!recovered["admitted"].toBool()); QVERIFY(recovered["busy"].toBool()); }
                QCOMPARE(state()["takeovers"].toInt(),0);
            }
            incoming.abort(); host.stop(); return;
        }
        if (scenario.startsWith("video-")) {
            auto videoQuery = query;
            if (scenario != "video-legacy") videoQuery["videoPause"] = 1;
            connectPeer(old,"TEST_CERT_A","TEST_KEY_A"); send(old,videoQuery); QVERIFY(receive(old)["admitted"].toBool());
            auto active = state(); active["sessions"] = 1; writeState(active);
            QJsonObject pause{{"type","video-state"},{"seq",1},{"paused",true}};
            if (scenario == "video-intruder") {
                connectPeer(incoming,"TEST_CERT_C","TEST_KEY_C"); send(incoming,pause);
                QTest::qWait(150); QCOMPARE(state()["videoCommands"].toInt(),0);
                send(old,{{"type","display-ping"}}); QCOMPARE(receive(old)["type"].toString(),QString("display-pong"));
            } else if (scenario == "video-legacy") {
                send(old,pause); QTest::qWait(150); QCOMPARE(state()["videoCommands"].toInt(),0);
            } else {
                send(old,pause); const auto first = receive(old);
                QCOMPARE(first["type"].toString(),QString("video-result")); QVERIFY(!first.contains("error"));
                QVERIFY(state()["paused"].toBool());
                send(old,pause); QCOMPARE(receive(old),first); QCOMPARE(state()["videoCommands"].toInt(),1);
                pause["paused"] = false; pause["seq"] = scenario == "video-stale" ? 1 : 2;
                send(old,pause);
                if (scenario == "video-stale") { QTest::qWait(150); QCOMPARE(state()["videoCommands"].toInt(),1); }
                else { QVERIFY(!receive(old).contains("error")); QVERIFY(!state()["paused"].toBool()); QCOMPARE(state()["videoCommands"].toInt(),2); }
            }
            old.abort(); incoming.abort(); host.stop(); return;
        }
        if (scenario.startsWith("rate-")) {
            auto rateQuery = query;
            if (scenario != "rate-legacy") rateQuery["videoRate"] = 1;
            connectPeer(old,"TEST_CERT_A","TEST_KEY_A"); send(old,rateQuery); QVERIFY(receive(old)["admitted"].toBool());
            auto active = state(); active["sessions"] = 1; if (scenario == "rate-recorded") active["rateLive"] = false; writeState(active);
            QJsonObject rate{{"type","video-rate"},{"seq",1},{"ceilingKbps",12000},{"saver",true}};
            if (scenario == "rate-intruder") {
                connectPeer(incoming,"TEST_CERT_C","TEST_KEY_C"); send(incoming,rate);
                QTest::qWait(150); QCOMPARE(state()["rateCommands"].toInt(),0);
                send(old,{{"type","display-ping"}}); QCOMPARE(receive(old)["type"].toString(),QString("display-pong"));
            } else if (scenario == "rate-legacy") {
                send(old,rate); QTest::qWait(150); QCOMPARE(state()["rateCommands"].toInt(),0);
            } else if (scenario == "rate-invalid") {
                rate["ceilingKbps"] = 100; send(old,rate);
                QTRY_COMPARE(old.state(),QAbstractSocket::UnconnectedState); QCOMPARE(state()["rateCommands"].toInt(),0);
            } else if (scenario == "rate-saver-invalid") {
                rate["saver"] = 1; send(old,rate);
                QTRY_COMPARE(old.state(),QAbstractSocket::UnconnectedState); QCOMPARE(state()["rateCommands"].toInt(),0);
            } else if (scenario == "rate-saver-conflict") {
                send(old,rate); QVERIFY(!receive(old).contains("error"));
                // The same sequence with another saver state is not a duplicate.
                rate["saver"] = false; send(old,rate);
                QTRY_COMPARE(old.state(),QAbstractSocket::UnconnectedState); QCOMPARE(state()["rateCommands"].toInt(),1);
            } else {
                send(old,rate); const auto first = receive(old);
                QCOMPARE(first["type"].toString(),QString("video-rate-result")); QVERIFY(!first.contains("error"));
                QCOMPARE(first["ceilingKbps"].toInt(),12000);
                QCOMPARE(first["live"].toBool(), scenario == "rate-live");
                QCOMPARE(first["saver"].toBool(),true);
                QCOMPARE(state()["rateCeiling"].toInt(),12000); QCOMPARE(state()["rateSaver"].toBool(),true);
                send(old,rate); QCOMPARE(receive(old),first); QCOMPARE(state()["rateCommands"].toInt(),1);
                rate["seq"] = 2; rate["ceilingKbps"] = 56000; rate["saver"] = false; send(old,rate);
                const auto second = receive(old);
                QVERIFY(!second.contains("error")); QCOMPARE(second["saver"].toBool(),false);
                QCOMPARE(state()["rateCeiling"].toInt(),56000); QCOMPARE(state()["rateSaver"].toBool(),false);
                QCOMPARE(state()["rateCommands"].toInt(),2);
                // Without the optional field the host state is left alone and not echoed.
                rate.remove("saver"); rate["seq"] = 3; send(old,rate);
                const auto third = receive(old);
                QVERIFY(!third.contains("error")); QVERIFY(!third.contains("saver"));
                QCOMPARE(state()["rateSaver"].toBool(),false); QCOMPARE(state()["rateCommands"].toInt(),3);
            }
            old.abort(); incoming.abort(); host.stop(); return;
        }
        if (scenario == "client-window") {
            // The host offers "leave full screen" only while an opted-in client reports it.
            connectPeer(old,"TEST_CERT_A","TEST_KEY_A"); send(old,query); QVERIFY(receive(old)["admitted"].toBool());
            auto windowed = resize; windowed["clientWindow"] = 1; windowed["clientFullScreen"] = false;
            send(old,windowed); QVERIFY(!receive(old).contains("error"));
            QVERIFY(!manager.canReleaseClientFullscreen());
            auto full = windowed; full["seq"] = 2; full["width"] = 1280; full["height"] = 720; full["clientFullScreen"] = true;
            send(old,full); QVERIFY(!receive(old).contains("error"));
            QTRY_VERIFY(manager.canReleaseClientFullscreen());
            manager.releaseClientFullscreen();
            const auto request = receive(old);
            QCOMPARE(request["type"].toString(), QString("client-window"));
            QCOMPARE(request["action"].toString(), QString("leave-fullscreen"));
            // Clients that predate the state report keep the request available.
            auto legacy = resize; legacy["seq"] = 3; legacy["clientWindow"] = 1;
            send(old,legacy); QVERIFY(!receive(old).contains("error"));
            QVERIFY(manager.canReleaseClientFullscreen());
            old.abort(); host.stop(); return;
        }
        if (scenario == "unapproved") {
            connectPeer(incoming,"TEST_CERT_C","TEST_KEY_C"); send(incoming,query);
            QCOMPARE(receive(incoming)["code"].toString(), QString("unauthorized"));
            QVERIFY(state()["lease"].toString().isEmpty()); host.stop(); return;
        }
        if (scenario == "idle-repeat" || scenario == "same-identity" || scenario == "legacy-reservation") {
            connectPeer(incoming,"TEST_CERT_C","TEST_KEY_C"); send(incoming,query);
            const auto result=receive(incoming); QVERIFY(result["admitted"].toBool());
            QVERIFY(!state()["lease"].toString().isEmpty());
            if (scenario == "idle-repeat") {
                send(incoming,query); QVERIFY(receive(incoming)["admitted"].toBool());
            } else {
                connectPeer(rival,scenario == "same-identity" ? "TEST_CERT_C" : "TEST_CERT_A",
                            scenario == "same-identity" ? "TEST_KEY_C" : "TEST_KEY_A");
                send(rival,scenario == "same-identity" ? query : resize);
                if (scenario == "same-identity") QVERIFY(receive(rival)["busy"].toBool());
                else QTRY_COMPARE(rival.state(),QAbstractSocket::UnconnectedState);
            }
            incoming.abort(); rival.abort(); host.stop(); return;
        }
        connectPeer(old,"TEST_CERT_A","TEST_KEY_A"); send(old,resize);
        QVERIFY(!receive(old).contains("error"));
        auto initial=state(); initial["sessions"]=1; writeState(initial);
        connectPeer(incoming,"TEST_CERT_C","TEST_KEY_C"); send(incoming,query);
        const auto busy=receive(incoming); QVERIFY(busy["busy"].toBool()); QVERIFY(!busy["admitted"].toBool());
        const auto challenge=busy["challenge"].toString(); QVERIFY(!challenge.isEmpty());
        QCOMPARE(busy["expiresInMs"].toInt(),30000);
        if (scenario == "cancel") {
            incoming.abort(); QTest::qWait(100);
            QCOMPARE(state()["sessions"].toInt(),1);
            send(old,{{"type","display-ping"}}); QCOMPARE(receive(old)["type"].toString(),QString("display-pong"));
        } else {
            if (scenario == "changed-stream") { auto changed=state(); changed["generation"]=1; writeState(changed); }
            if (scenario == "backend-failure") { auto changed=state(); changed["fail"]=true; writeState(changed); }
            if (scenario == "expired") {
                for (int i=0;i<3;++i) { QTest::qWait(10200); send(old,{{"type","display-ping"}}); receive(old); }
            }
            QJsonObject takeover{{"type","session-takeover"},{"challenge",challenge}};
            if (scenario == "foreign-challenge" || scenario == "competing-confirmations") {
                connectPeer(rival,"TEST_CERT_A","TEST_KEY_A");
                if (scenario == "foreign-challenge") {
                    send(rival,takeover); QCOMPARE(receive(rival)["code"].toString(),QString("unauthorized"));
                    QCOMPARE(state()["sessions"].toInt(),1); incoming.abort(); rival.abort(); old.abort(); host.stop(); return;
                }
                send(rival,query); const auto rivalState=receive(rival); QVERIFY(rivalState["busy"].toBool());
                send(incoming,takeover); QVERIFY(receive(incoming)["admitted"].toBool());
                send(rival,{{"type","session-takeover"},{"challenge",rivalState["challenge"]}});
                QCOMPARE(receive(rival)["code"].toString(),QString("stale"));
                QCOMPARE(state()["takeovers"].toInt(),1); incoming.abort(); rival.abort(); old.abort(); host.stop(); return;
            }
            if (scenario == "invalid-confirmation") takeover["challenge"]="wrong";
            send(incoming,takeover); const auto result=receive(incoming);
            if (scenario == "takeover") {
                QVERIFY(result["admitted"].toBool()); QCOMPARE(state()["sessions"].toInt(),0);
                QCOMPARE(state()["takeovers"].toInt(),1);
                QTRY_COMPARE(old.state(),QAbstractSocket::UnconnectedState);
                send(incoming,resize); QVERIFY(!receive(incoming).contains("error"));
            } else {
                QCOMPARE(result["code"].toString(),scenario == "backend-failure" ? QString("unavailable") : QString("stale"));
                QVERIFY(!result["admitted"].toBool()); QCOMPARE(state()["sessions"].toInt(),1);
                send(old,{{"type","display-ping"}}); QCOMPARE(receive(old)["type"].toString(),QString("display-pong"));
            }
        }
        incoming.abort(); rival.abort(); old.abort(); host.stop();
}

QTEST_MAIN(PeerBinding)
