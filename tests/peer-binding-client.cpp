#include "peer-binding.h"

void PeerBinding::sharedDisplayContract_data() {
        QTest::addColumn<QJsonObject>("message");
        QTest::addColumn<bool>("accepted");
        QFile f(qEnvironmentVariable("TEST_CORE_DISPLAY_CASES"));
        QVERIFY(f.open(QIODevice::ReadOnly));
        const auto cases=QJsonDocument::fromJson(f.readAll()).object()["requests"].toArray();
        QVERIFY(!cases.isEmpty());
        for (const auto& value : cases) {
            const auto item=value.toObject();
            QTest::newRow(qPrintable(item["name"].toString())) << item["message"].toObject() << item["accepted"].toBool();
        }
}

void PeerBinding::sharedDisplayContract() {
        QFETCH(QJsonObject, message); QFETCH(bool, accepted);
        QTemporaryDir dir;
        const auto cert=credential("TEST_CERT_A");
        const auto fp=QString::fromLatin1(QSslCertificate(cert).digest(QCryptographicHash::Sha256).toHex());
        QDir().mkpath(dir.path()+"/binding");
        QVERIFY(PeerStore::write(dir.path()+"/binding/peers.json", {{"version",1},{"peers",QJsonObject{
            {fp,QJsonObject{{"ready",true},{"granted",true}}}}}}));
        HostManager host(nullptr,dir.path()+"/host");
        PeerManager server(&host,credential("TEST_CERT_B"),credential("TEST_KEY_B"),dir.path()+"/binding",0,QHostAddress::LocalHost);
        host.start(2560,1440);
        QTRY_VERIFY_WITH_TIMEOUT(host.adaptiveDisplayAvailable(),5000);
        QSslSocket socket;
        socket.setLocalCertificate(QSslCertificate(cert));
        socket.setPrivateKey(QSslKey(credential("TEST_KEY_A"),QSsl::Rsa));
        connect(&socket,qOverload<const QList<QSslError>&>(&QSslSocket::sslErrors),&socket,[&](const QList<QSslError>& errors){socket.ignoreSslErrors(errors);});
        socket.connectToHostEncrypted("127.0.0.1",quint16(server.port()));
        QTRY_VERIFY_WITH_TIMEOUT(socket.isEncrypted(),5000);
        QTRY_VERIFY_WITH_TIMEOUT(socket.canReadLine(),5000);
        QCOMPARE(QJsonDocument::fromJson(socket.readLine()).object()["type"].toString(),QString("hello"));
        socket.write(QJsonDocument(message).toJson(QJsonDocument::Compact)+'\n');
        QTRY_VERIFY_WITH_TIMEOUT(socket.canReadLine(),5000);
        const auto reply=QJsonDocument::fromJson(socket.readLine()).object();
        QCOMPARE(reply["type"].toString(),QString("display-result"));
        QCOMPARE(reply["seq"].toInt(),message["seq"].toInt());
        if ((!reply.contains("error")) != accepted)
            qWarning() << "Display contract response" << reply << "policies" << host.displayPoliciesAvailable();
        QCOMPARE(!reply.contains("error"),accepted);
        if (accepted) {
            QCOMPARE(reply["width"].toInt(),message["width"].toInt());
            QCOMPARE(reply["height"].toInt(),message["height"].toInt());
            socket.write("{\"type\":\"display-ping\"}\n");
            QTRY_VERIFY_WITH_TIMEOUT(socket.canReadLine(),5000);
            QCOMPARE(QJsonDocument::fromJson(socket.readLine()).object()["type"].toString(),QString("display-pong"));
            if (message["textCaret"].toBool()) {
                // Idle {"valid":false} samples before any valid caret are suppressed.
                emit host.caretChanged({{"valid",false}});
                emit host.caretChanged({{"valid",false}});
                socket.write("{\"type\":\"display-ping\"}\n");
                QTRY_VERIFY_WITH_TIMEOUT(socket.canReadLine(),5000);
                QCOMPARE(QJsonDocument::fromJson(socket.readLine()).object()["type"].toString(),QString("display-pong"));
                // Active carets are delivered and repeated for the client's 1 s expiry timer.
                emit host.caretChanged({{"valid",true},{"x",0.25},{"y",0.75}});
                QTRY_VERIFY_WITH_TIMEOUT(socket.canReadLine(),5000);
                const auto firstCaret=QJsonDocument::fromJson(socket.readLine()).object();
                QCOMPARE(firstCaret["type"].toString(),QString("text-caret"));
                QVERIFY(firstCaret["caret"].toObject()["valid"].toBool());
                emit host.caretChanged({{"valid",true},{"x",0.25},{"y",0.75}});
                QTRY_VERIFY_WITH_TIMEOUT(socket.canReadLine(),5000);
                QCOMPARE(QJsonDocument::fromJson(socket.readLine()).object()["type"].toString(),QString("text-caret"));
                // The first valid -> false transition is delivered; duplicate false samples are suppressed.
                emit host.caretChanged({{"valid",false}});
                QTRY_VERIFY_WITH_TIMEOUT(socket.canReadLine(),5000);
                const auto invalidCaret=QJsonDocument::fromJson(socket.readLine()).object();
                QCOMPARE(invalidCaret["type"].toString(),QString("text-caret"));
                QVERIFY(!invalidCaret["caret"].toObject()["valid"].toBool());
                emit host.caretChanged({{"valid",false}});
                socket.write("{\"type\":\"display-ping\"}\n");
                QTRY_VERIFY_WITH_TIMEOUT(socket.canReadLine(),5000);
                QCOMPARE(QJsonDocument::fromJson(socket.readLine()).object()["type"].toString(),QString("display-pong"));
            }
            auto changed=message;
            changed["seq"]=2;
            changed["displayPolicy"]=(message.value("displayPolicy").toInt()+1)%3;
            socket.write(QJsonDocument(changed).toJson(QJsonDocument::Compact)+'\n');
            QTRY_VERIFY_WITH_TIMEOUT(socket.canReadLine(),5000);
            QVERIFY(QJsonDocument::fromJson(socket.readLine()).object().contains("error"));
            message["seq"]=3;
            socket.write(QJsonDocument(message).toJson(QJsonDocument::Compact)+'\n');
            QTRY_VERIFY_WITH_TIMEOUT(socket.canReadLine(),5000);
            QVERIFY(!QJsonDocument::fromJson(socket.readLine()).object().contains("error"));
        }
        socket.abort(); host.stop();
}

void PeerBinding::clientOnlyBinding_data() {
        QTest::addColumn<int>("mode");
        QTest::newRow("approved") << 0;
        QTest::newRow("declined") << 1;
        QTest::newRow("disconnect-before-approval") << 2;
        QTest::newRow("invalid-host-claim") << 3;
        QTest::newRow("ack-before-approval") << 4;
}

void PeerBinding::clientOnlyBinding() {
        QFETCH(int, mode);
        QTemporaryDir dir;
        HostManager host(nullptr,dir.path()+"/host");
        PeerManager manager(&host,credential("TEST_CERT_B"),credential("TEST_KEY_B"),dir.path()+"/binding",0,QHostAddress::LocalHost);
        QSignalSpy imported(&manager,&PeerManager::peerBound);
        QSslSocket socket;
        socket.setLocalCertificate(QSslCertificate(credential("TEST_CERT_A")));
        socket.setPrivateKey(QSslKey(credential("TEST_KEY_A"),QSsl::Rsa));
        connect(&socket,qOverload<const QList<QSslError>&>(&QSslSocket::sslErrors),&socket,[&](const QList<QSslError>& e){socket.ignoreSslErrors(e);});
        socket.connectToHostEncrypted("127.0.0.1",quint16(manager.port()));
        QTRY_VERIFY_WITH_TIMEOUT(socket.isEncrypted(),5000);
        const auto tx=QUuid::createUuid().toString(QUuid::WithoutBraces);
        auto send=[&](QJsonObject msg){socket.write(QJsonDocument(msg).toJson(QJsonDocument::Compact)+'\n');};
        QJsonObject meta{{"version",1},{"clientBinding",1},{"role","client"},{"name","Test tablet"},{"ready",true},{"granted",true}};
        if(mode==3) meta["hostPort"]=48989;
        send({{"type","request"},{"tx",tx},{"meta",meta}});
        if(mode!=3) {
            QTRY_COMPARE(manager.requestId(),tx);
            QVERIFY(manager.pendingClientOnly());
            QVERIFY(manager.peers().isEmpty());
            if(mode==1) manager.reject(tx);
            else if(mode==2) socket.abort();
            else if(mode==4) send({{"type","client-ready"},{"tx",tx}});
            else {
                manager.approve(tx);
                QTRY_VERIFY(!manager.peers().isEmpty() && manager.peers().first().toMap()["granted"].toBool());
                QVERIFY(!manager.peers().first().toMap()["ready"].toBool());
                send({{"type","client-ready"},{"tx",tx}});
            }
        }
        QTRY_VERIFY_WITH_TIMEOUT(!manager.busy(),5000);
        QCOMPARE(imported.size(),0);
        const auto devices=PeerStore::read(dir.path()+"/host/state.json")["root"].toObject()["named_devices"].toArray();
        QCOMPARE(devices.size(),mode==0 ? 1 : 0);
        if(mode==0) {
            const auto peer=manager.peers().first().toMap();
            QVERIFY(peer["ready"].toBool()); QVERIFY(!peer.contains("hostPort"));
            manager.restoreHosts(); manager.refreshEndpoints();
            QCOMPARE(imported.size(),0); QVERIFY(!manager.busy());
            QVERIFY(!manager.editPeer(peer["fingerprint"].toString(),"Tablet","127.0.0.1",48989,48991));
            manager.revoke(peer["fingerprint"].toString());
            QTRY_VERIFY(!manager.busy()); QVERIFY(manager.peers().isEmpty());
            QCOMPARE(PeerStore::read(dir.path()+"/host/state.json")["root"].toObject()["named_devices"].toArray().size(),0);
        } else QVERIFY(manager.peers().isEmpty());
        host.stop();
}

void PeerBinding::outboundClientInitialization_data() {
        QTest::addColumn<int>("failure");
        QTest::newRow("valid-with-occupied-local-port") << 0;
        QTest::newRow("invalid-certificate") << 1;
        QTest::newRow("invalid-key") << 2;
        QTest::newRow("corrupt-store") << 3;
        QTest::newRow("unsupported-store") << 4;
}

void PeerBinding::outboundClientInitialization() {
        QFETCH(int, failure);
        QTemporaryDir dir;
        UnavailableHost host(nullptr, dir.path()+"/host");
        QVERIFY(!host.available());
        QTcpServer occupied; QVERIFY(occupied.listen(QHostAddress::LocalHost, 0));
        QDir().mkpath(dir.path()+"/binding");
        if (failure == 3) {
            QFile f(dir.path()+"/binding/peers.json"); QVERIFY(f.open(QIODevice::WriteOnly)); f.write("{broken");
        } else if (failure == 4) {
            QVERIFY(PeerStore::write(dir.path()+"/binding/peers.json", {{"version",2},{"peers",QJsonObject()}}));
        }
        PeerManager client(&host, failure == 1 ? QByteArray("invalid") : credential("TEST_CERT_A"),
            failure == 2 ? QByteArray("invalid") : credential("TEST_KEY_A"), dir.path()+"/binding",
            occupied.serverPort(), QHostAddress::LocalHost, PeerManager::Mode::ClientOnly);
        QVERIFY(client.clientOnly()); QCOMPARE(client.port(), 0);
        for (auto listener : client.findChildren<QTcpServer*>()) QVERIFY(!listener->isListening());
        QVERIFY(!client.setConnectionPort(occupied.serverPort()));
        QVERIFY(!QFile::exists(dir.path()+"/host/state.json"));
        QVERIFY(!QFile::exists(dir.path()+"/host/credentials/cert.pem"));
        QVERIFY(!host.running());
        QSignalSpy restored(&client, &PeerManager::peerBound);
        client.restoreHosts(); QCOMPARE(restored.size(), 0);
        // An invalid local identity/store must not even attempt an outbound socket.
        if (failure) {
            client.request(QString("127.0.0.1:%1").arg(occupied.serverPort()));
            QVERIFY(!client.busy()); QVERIFY(client.findChildren<QSslSocket*>().isEmpty());
        } else QVERIFY(client.status().contains("Ready to request"));
}

void PeerBinding::outboundClientBindsToProductionHost_data() {
        QTest::addColumn<int>("result");
        QTest::newRow("approved-persist-restore-control-forget") << 0;
        QTest::newRow("rejected") << 1;
        QTest::newRow("cancel-before-approval") << 2;
        QTest::newRow("host-grant-save-fails") << 3;
}

void PeerBinding::outboundClientBindsToProductionHost() {
        QFETCH(int, result);
        QTemporaryDir dir;
        UnavailableHost local(nullptr, dir.path()+"/local");
        HostManager remote(nullptr, dir.path()+"/remote");
        PeerManager server(&remote, credential("TEST_CERT_B"), credential("TEST_KEY_B"),
                           dir.path()+"/server", 0, QHostAddress::LocalHost);
        auto client = std::make_unique<PeerManager>(&local, credential("TEST_CERT_A"), credential("TEST_KEY_A"),
            dir.path()+"/client", 0, QHostAddress::LocalHost, PeerManager::Mode::ClientOnly);
        QSignalSpy imported(client.get(), &PeerManager::peerBound), inbound(&server, &PeerManager::incomingRequest);
        QSignalSpy localTrust(&local, &HostManager::trustUpdated), remoteImported(&server, &PeerManager::peerBound);
        client->request(QString("127.0.0.1:%1").arg(server.port()));
        QTRY_COMPARE_WITH_TIMEOUT(inbound.size(), 1, 5000);
        QTRY_VERIFY(client->status().contains("Request received"));
        QVERIFY(server.pendingClientOnly());
        QVERIFY(client->peers().isEmpty()); QVERIFY(server.peers().isEmpty());
        server.approve("stale-approval"); QTest::qWait(30);
        QVERIFY(client->peers().isEmpty()); QCOMPARE(imported.size(), 0);
        if (result == 1) server.reject(server.requestId());
        else if (result == 2) client->cancel();
        else {
            if (result == 3) {
                QFile f(dir.path()+"/remote/state.json"); QVERIFY(f.open(QIODevice::WriteOnly)); f.write("{broken");
            }
            server.approve(server.requestId());
        }
        QTRY_VERIFY_WITH_TIMEOUT(!client->busy() && !server.busy(), 7000);
        QCOMPARE(imported.size(), result == 0 ? 1 : 0);
        QCOMPARE(localTrust.size(), 0); QCOMPARE(remoteImported.size(), 0);
        QVERIFY(!local.running()); QVERIFY(!QFile::exists(dir.path()+"/local/state.json"));
        QVERIFY(!QFile::exists(dir.path()+"/local/credentials/cert.pem"));
        if (result != 0) { QVERIFY(client->peers().isEmpty()); remote.stop(); return; }
        const auto peer = imported.first().first().toMap();
        QVERIFY(peer["ready"].toBool()); QVERIFY(peer["granted"].toBool()); QVERIFY(peer["outboundOnly"].toBool());
        QCOMPARE(peer["address"].toString(), QString("127.0.0.1"));
        QCOMPARE(peer["hostId"].toString(), remote.identity()["hostId"].toString());
        QCOMPARE(QSslCertificate(peer["hostCert"].toString().toUtf8()), QSslCertificate(credential("TEST_CERT_B")));
        QCOMPARE(QSslCertificate(peer["clientCert"].toString().toUtf8()), QSslCertificate(credential("TEST_CERT_B")));
        QCOMPARE(peer["hostPort"].toInt(), remote.basePort()); QCOMPARE(peer["bindingPort"].toInt(), server.port());
        const auto remotePeer = server.peers().first().toMap();
        QCOMPARE(remotePeer["role"].toString(), QString("client"));
        QVERIFY(remotePeer["ready"].toBool()); QVERIFY(!remotePeer.contains("hostPort"));
        auto trust = PeerStore::read(dir.path()+"/remote/state.json")["root"].toObject()["named_devices"].toArray();
        QCOMPARE(trust.size(), 1);
        QCOMPARE(QSslCertificate(trust.first().toObject()["cert"].toString().toUtf8()), QSslCertificate(credential("TEST_CERT_A")));
        client.reset();
        PeerManager restored(&local, credential("TEST_CERT_A"), credential("TEST_KEY_A"),
            dir.path()+"/client", 0, QHostAddress::LocalHost, PeerManager::Mode::ClientOnly);
        QSignalSpy reimported(&restored, &PeerManager::peerBound); restored.restoreHosts();
        QCOMPARE(reimported.size(), 1);
        QVERIFY(!reimported.first().at(1).toBool());
        const auto restoredPeer = reimported.first().first().toMap();
        QCOMPARE(restoredPeer.keys(), peer.keys());
        for (const auto& key : peer.keys())
            QVERIFY2(restoredPeer[key] == peer[key], qPrintable("Restored binding field differs: " + key));
        // Exercise the same pinned, certificate-authenticated control path used
        // before streaming, against fake host/display children only.
        QTRY_VERIFY_WITH_TIMEOUT(remote.adaptiveDisplayAvailable() &&
            QFile::exists(dir.path()+"/remote/test-sessions.json"), 5000);
        {
            AdaptiveDisplay control(peer["address"].toString(), quint16(peer["bindingPort"].toInt()),
                QSslCertificate(peer["clientCert"].toString().toUtf8()), credential("TEST_CERT_A"), credential("TEST_KEY_A"));
            auto operation = std::async(std::launch::async, [&] { return control.resize(QSize(1280,720),1); });
            QTRY_VERIFY_WITH_TIMEOUT(operation.wait_for(std::chrono::milliseconds(0)) == std::future_status::ready, 11000);
            QVERIFY(operation.get()); QVERIFY(control.admissionRequired());
        }
        const auto fp = restored.peers().first().toMap()["fingerprint"].toString();
        restored.revoke(fp); QVERIFY(restored.peers().isEmpty());
        QCOMPARE(localTrust.size(), 0); QVERIFY(!local.running());
        QCOMPARE(PeerStore::read(dir.path()+"/remote/state.json")["root"].toObject()["named_devices"].toArray(), trust);
        remote.stop();
}

void PeerBinding::outboundClientWireValidation_data() {
        QTest::addColumn<QString>("scenario");
        for (const auto name : {"success", "missing-capability", "invalid-host-cert", "client-host-claim", "expired-tls",
             "accept-before-pending", "ready-before-accept", "bound-before-ready", "wrong-pending-tx", "wrong-accept-tx",
             "wrong-ready-tx", "wrong-bound-tx", "duplicate-pending", "duplicate-ready", "invalid-port",
             "disconnect-before-bound", "pending-save-failure", "completed-save-failure", "known-key-change"})
            QTest::newRow(name) << QString::fromLatin1(name);
}

void PeerBinding::outboundClientWireValidation() {
        QFETCH(QString, scenario);
        QTemporaryDir dir;
        UnavailableHost host(nullptr, dir.path()+"/host");
        PeerManager client(&host, credential("TEST_CERT_A"), credential("TEST_KEY_A"),
            dir.path()+"/binding", 0, QHostAddress::LocalHost, PeerManager::Mode::ClientOnly);
        auto remote = std::make_unique<ScriptedBindingHost>(
            credential(scenario == "expired-tls" ? "TEST_CERT_EXPIRED" : "TEST_CERT_B"), credential("TEST_KEY_B"));
        QVERIFY(remote->listen(QHostAddress::LocalHost, 0));
        const auto port = remote->serverPort();
        const auto endpoint = QString("127.0.0.1:%1").arg(port);
        QSignalSpy imported(&client, &PeerManager::peerBound);
        client.request(endpoint);
        if (scenario == "expired-tls") {
            QTRY_VERIFY_WITH_TIMEOUT(!client.busy(), 5000);
            QCOMPARE(imported.size(), 0); QVERIFY(client.peers().isEmpty()); return;
        }
        QTRY_VERIFY_WITH_TIMEOUT(remote->socket && remote->socket->isEncrypted(), 5000);
        // No request before the host hello/capability check.
        QTest::qWait(20); QCOMPARE(remote->messages.size(), 0);
        QJsonObject meta{{"version",1},{"clientBinding",1},{"name","Fixture host"},
            {"hostId", QUuid::createUuid().toString()}, {"hostCert",QString::fromUtf8(credential("TEST_CERT_B"))},
            {"hostPort",49089},{"bindingPort",int(port)}, {"ready",true},{"granted",true}};
        if (scenario == "missing-capability") meta.remove("clientBinding");
        if (scenario == "invalid-host-cert") meta["hostCert"] = "not a certificate";
        if (scenario == "client-host-claim") meta["role"] = "client";
        remote->send({{"type","hello"},{"meta",meta}});
        if (scenario == "missing-capability" || scenario == "invalid-host-cert" || scenario == "client-host-claim") {
            QTRY_VERIFY_WITH_TIMEOUT(!client.busy(), 5000);
            QCOMPARE(remote->messages.size(), 0); QVERIFY(client.peers().isEmpty()); return;
        }
        QTRY_COMPARE_WITH_TIMEOUT(remote->messages.size(), 1, 5000);
        const auto request = remote->messages.first();
        QCOMPARE(request["type"].toString(), QString("request"));
        const auto clientMeta = request["meta"].toObject();
        QCOMPARE(clientMeta.size(), 4); QCOMPARE(clientMeta["role"].toString(), QString("client"));
        QCOMPARE(clientMeta["clientBinding"].toInt(), 1); QCOMPARE(clientMeta["version"].toInt(), 1);
        QVERIFY(!clientMeta["name"].toString().isEmpty());
        const auto tx = request["tx"].toString(); QVERIFY(!QUuid(tx).isNull());
        auto send = [&](const char* type, bool wrong = false) {
            QJsonObject frame{{"type",QString::fromLatin1(type)},{"tx",wrong ? QString("wrong") : tx}};
            if (QString::fromLatin1(type) == "ready") frame["hostPort"] = scenario == "invalid-port" ? 1 : 49189;
            remote->send(frame);
        };
        if (scenario == "accept-before-pending") send("accept");
        else {
            send("pending", scenario == "wrong-pending-tx");
            if (scenario == "duplicate-pending") send("pending");
            else if (scenario == "ready-before-accept") send("ready");
            else if (scenario != "wrong-pending-tx") {
                send("accept", scenario == "wrong-accept-tx");
                if (scenario == "bound-before-ready") send("bound");
                else if (scenario != "wrong-accept-tx") {
                    if (scenario == "pending-save-failure") QVERIFY(QDir().mkdir(dir.path()+"/binding/peers.json"));
                    send("ready", scenario == "wrong-ready-tx");
                    if (scenario != "wrong-ready-tx" && scenario != "pending-save-failure" && scenario != "invalid-port") {
                        QTRY_COMPARE_WITH_TIMEOUT(remote->messages.size(), 2, 5000);
                        const auto commit = remote->messages.last();
                        QCOMPARE(commit["type"].toString(), QString("client-ready")); QCOMPARE(commit["tx"].toString(), tx);
                        QCOMPARE(imported.size(), 0);
                        const auto storedPeers = PeerStore::read(dir.path()+"/binding/peers.json")["peers"].toObject();
                        const auto saved = storedPeers.begin().value().toObject();
                        QVERIFY(!saved["ready"].toBool()); QVERIFY(saved["granted"].toBool());
                        QSignalSpy premature(&client, &PeerManager::peerBound); client.restoreHosts(); QCOMPARE(premature.size(), 0);
                        if (scenario == "duplicate-ready") send("ready");
                        else if (scenario == "disconnect-before-bound") remote->socket->disconnectFromHost();
                        else {
                            if (scenario == "completed-save-failure") {
                                QVERIFY(QFile::rename(dir.path()+"/binding/peers.json",dir.path()+"/binding/pending.json"));
                                QVERIFY(QDir().mkdir(dir.path()+"/binding/peers.json"));
                            }
                            send("bound", scenario == "wrong-bound-tx");
                        }
                    }
                }
            }
        }
        QTRY_VERIFY_WITH_TIMEOUT(!client.busy(), 5000);
        const bool success = scenario == "success" || scenario == "known-key-change";
        QCOMPARE(imported.size(), success ? 1 : 0);
        QVERIFY(!host.running()); QVERIFY(!QFile::exists(dir.path()+"/host/state.json"));
        if (success) {
            QCOMPARE(imported.first().first().toMap()["hostPort"].toInt(), 49189);
            QVERIFY(client.peers().first().toMap()["ready"].toBool());
        } else {
            for (const auto& p : client.peers()) QVERIFY(!p.toMap()["ready"].toBool());
            client.restoreHosts(); QCOMPARE(imported.size(), 0);
            UnavailableHost restartedHost(nullptr, dir.path()+"/restarted-host");
            PeerManager restarted(&restartedHost, credential("TEST_CERT_A"), credential("TEST_KEY_A"),
                dir.path()+"/binding", 0, QHostAddress::LocalHost, PeerManager::Mode::ClientOnly);
            QSignalSpy restored(&restarted, &PeerManager::peerBound);
            restarted.restoreHosts(); QCOMPARE(restored.size(), 0);
        }
        if (scenario == "known-key-change") {
            const auto saved = PeerStore::read(dir.path()+"/binding/peers.json");
            remote.reset();
            remote = std::make_unique<ScriptedBindingHost>(credential("TEST_CERT_C"), credential("TEST_KEY_C"));
            QVERIFY(remote->listen(QHostAddress::LocalHost, port));
            client.request(endpoint);
            QTRY_VERIFY_WITH_TIMEOUT(!client.busy(), 5000);
            QVERIFY(client.status().contains("different device key"));
            QCOMPARE(remote->messages.size(), 0); QCOMPARE(imported.size(), 1);
            QCOMPARE(PeerStore::read(dir.path()+"/binding/peers.json"), saved);
        }
}

void PeerBinding::automaticEndpointRefresh_data() {
        QTest::addColumn<int>("failure");
        QTest::addColumn<bool>("outboundOnly");
        const QStringList scenarios {"changed-port", "wrong-stream-identity", "wrong-tls-pin", "revoked-at-server",
                                     "wrong-stream-certificate", "concurrent-local-edit", "retain-reachable-old-entry"};
        for (bool client : {false, true}) for (int i = 0; i < scenarios.size(); ++i)
            QTest::newRow(qPrintable((client ? QString("client-only-") : QString("mutual-")) + scenarios[i])) << i << client;
}

void PeerBinding::automaticEndpointRefresh() {
        QFETCH(int, failure);
        QFETCH(bool, outboundOnly);
        QTemporaryDir dir;
        const auto aCert = credential("TEST_CERT_A"), bCert = credential("TEST_CERT_B");
        auto digest = [](const QByteArray& cert) {
            return QString::fromLatin1(QSslCertificate(cert).digest(QCryptographicHash::Sha256).toHex());
        };
        QDir().mkpath(dir.path()+"/bb"); QDir().mkpath(dir.path()+"/ab");
        QVERIFY(PeerStore::write(dir.path()+"/bb/peers.json", {{"version",1}, {"peers",QJsonObject{
            {digest(aCert),QJsonObject{{"ready",true},{"granted",failure != 3}}}}}}));
        HostManager bh(nullptr,dir.path()+"/bh");
        PeerManager b(&bh,bCert,credential("TEST_KEY_B"),dir.path()+"/bb",0,QHostAddress::LocalHost);
        auto peer=bh.identity();
        const int actualPort=bh.basePort();
        peer["hostPort"]=actualPort+100;
        peer["bindingPort"]=b.port(); peer["address"]="127.0.0.1";
        peer["name"]="My saved desktop"; peer["customName"]=true;
        peer["ready"]=true; peer["granted"]=true;
        peer["requestedAddress"]=QString("127.0.0.1:%1").arg(b.port());
        peer["clientCert"]=QString::fromUtf8(bCert);
        if (failure==1) peer["hostId"]=QUuid::createUuid().toString();
        if (failure==4) peer["hostCert"]=QString::fromUtf8(credential("TEST_CERT_C"));
        const auto fp=digest(failure==2 ? credential("TEST_CERT_C") : bCert);
        const QJsonObject before{{"version",1},{"peers",QJsonObject{{fp,peer}}}};
        QVERIFY(PeerStore::write(dir.path()+"/ab/peers.json",before));
        HostManager ah(nullptr,dir.path()+"/ah");
        PeerManager a(&ah,aCert,credential("TEST_KEY_A"),dir.path()+"/ab",0,QHostAddress::LocalHost,
                      outboundOnly ? PeerManager::Mode::ClientOnly : PeerManager::Mode::PlatformDefault);
        QSignalSpy updated(&a,&PeerManager::peerBound), approval(&b,&PeerManager::incomingRequest);
        const auto status=a.status();
        if (failure==6) {
            QTcpServer reservation; QVERIFY(reservation.listen(QHostAddress::LocalHost,0));
            const int next=reservation.serverPort(); reservation.close();
            QVERIFY(b.setConnectionPort(next));
        }
        bool observedBusy = false;
        connect(&b, &PeerManager::changed, this, [&] { observedBusy = b.busy(); });
        a.refreshEndpoints();
        QVERIFY(!a.busy());
        QJsonObject edited;
        if (failure==5) {
            QVERIFY(a.editPeer(fp,"Updated locally","127.0.0.1",actualPort+200,b.port()));
            updated.clear();
            edited=PeerStore::read(dir.path()+"/ab/peers.json");
        }
        if (!failure || failure==6) {
            QTRY_COMPARE_WITH_TIMEOUT(updated.size(),1,5000);
            const auto after=PeerStore::read(dir.path()+"/ab/peers.json")["peers"].toObject()[fp].toObject();
            auto expected=peer; expected["hostPort"]=actualPort;
            expected["resolvedAddress"]="127.0.0.1";
            QCOMPARE(after,expected);
            QTest::qWait(100); a.refreshEndpoints(); QTest::qWait(200);
            QCOMPARE(updated.size(),1);
        } else {
            QTest::qWait(600);
            QCOMPARE(updated.size(),0);
            QCOMPARE(PeerStore::read(dir.path()+"/ab/peers.json"),failure==5 ? edited : before);
        }
        QCOMPARE(approval.size(),0);
        if (failure!=5) QCOMPARE(a.status(),status);
        QTRY_VERIFY(!b.busy());
        QVERIFY(!observedBusy); // QML must observe the idle transition too.
        QVERIFY(!ah.running()); QVERIFY(!bh.running());
}

void PeerBinding::connectionPortKeepsOldListenerAndRejectsOccupiedPort() {
        QTemporaryDir dir;
        HostManager host(nullptr,dir.path()+"/host");
        PeerManager manager(&host,credential("TEST_CERT_A"),credential("TEST_KEY_A"),dir.path()+"/binding",0,QHostAddress::LocalHost);
        const int original=manager.port();
        QTcpServer occupied; QVERIFY(occupied.listen(QHostAddress::LocalHost,0));
        QVERIFY(!manager.setConnectionPort(occupied.serverPort()));
        QVERIFY(!manager.setConnectionPort(0)); QCOMPARE(manager.port(),original);
        const int next=occupied.serverPort(); occupied.close();
        QVERIFY(manager.setConnectionPort(next)); QCOMPARE(manager.port(),next);
        QTcpServer oldProbe; QVERIFY(!oldProbe.listen(QHostAddress::LocalHost,original));
        QVERIFY(manager.setConnectionPort(original)); QCOMPARE(manager.port(),original);
        QTcpServer newProbe; QVERIFY(!newProbe.listen(QHostAddress::LocalHost,next));
}

void PeerBinding::editedEndpointSurvivesRestartAndRejectsInvalidInput() {
        QTemporaryDir dir;
        const QString path = dir.path()+"/binding";
        QVERIFY(QDir().mkpath(path));
        const auto cert = credential("TEST_CERT_A"), key = credential("TEST_KEY_A");
        QVERIFY(PeerStore::write(path+"/peers.json", {{"version", 1}, {"peers", QJsonObject{
            {"saved", QJsonObject{{"address", "192.0.2.1"}, {"name", "old"}, {"ready", true},
                {"hostCert", "pinned"}, {"clientCert", "client"}, {"hostId", "stable"}}}}}}));
        {
            HostManager host(nullptr, dir.path()+"/host");
            PeerManager manager(&host,cert,key,path,0,QHostAddress::LocalHost);
            QSignalSpy updated(&manager,&PeerManager::peerBound);
            QVERIFY(manager.editPeer("saved", "My desktop", "desktop.example", 48989, 48991));
            QCOMPARE(updated.size(), 1);
            const auto saved = PeerStore::read(path+"/peers.json");
            QVERIFY(!manager.editPeer("saved", "bad", "https://host/path", 48989, 48991));
            QVERIFY(!manager.editPeer("saved", "bad", "host", 65535, 48991));
            QVERIFY(!manager.editPeer("missing", "bad", "host", 48989, 48991));
            QCOMPARE(PeerStore::read(path+"/peers.json"), saved);
        }
        HostManager host(nullptr, dir.path()+"/host");
        PeerManager manager(&host,cert,key,path,0,QHostAddress::LocalHost);
        const auto peer = manager.peers().first().toMap();
        QCOMPARE(peer["address"].toString(), QString("desktop.example"));
        QCOMPARE(peer["name"].toString(), QString("My desktop"));
        QCOMPARE(peer["hostCert"].toString(), QString("pinned"));
        QVERIFY(manager.editPeer("saved", "IPv6 desktop", "2001:db8::1", 48989, 48991));
        QCOMPARE(manager.peers().first().toMap()["requestedAddress"].toString(), QString("[2001:db8::1]:48991"));
        QVERIFY(!manager.peers().first().toMap().contains("addresses"));
}

void PeerBinding::fallbackAddressesKeepOrderAndCompatibility() {
        QTemporaryDir dir;
        const QString path = dir.path()+"/binding";
        QVERIFY(QDir().mkpath(path));
        const auto cert = credential("TEST_CERT_A"), key = credential("TEST_KEY_A");
        // An older version changed only "address"; the list follows it on load.
        QVERIFY(PeerStore::write(path+"/peers.json", {{"version", 1}, {"peers", QJsonObject{
            {"saved", QJsonObject{{"address", "192.0.2.9"}, {"addresses", QJsonArray{"192.0.2.1", "desktop.example"}},
                {"name", "old"}, {"ready", true}, {"granted", true}, {"hostPort", 48989},
                {"hostCert", "pinned"}, {"clientCert", "client"}, {"hostId", "stable"}}}}}}));
        {
            HostManager host(nullptr, dir.path()+"/host");
            PeerManager manager(&host,cert,key,path,0,QHostAddress::LocalHost);
            QCOMPARE(manager.peers().first().toMap()["addresses"].toStringList(),
                     QStringList({"192.0.2.9", "192.0.2.1", "desktop.example"}));
            QSignalSpy updated(&manager,&PeerManager::peerBound);
            QVERIFY(manager.editPeer("saved", "Desktop", " 192.0.2.1\n[2001:db8::1]\n\nDesktop.example, desktop.EXAMPLE ", 48989, 48991));
            QCOMPARE(updated.size(), 1);
            const auto bound = updated.first().first().toMap();
            QCOMPARE(bound["address"].toString(), QString("192.0.2.1"));
            QCOMPARE(bound["addresses"].toStringList(), QStringList({"192.0.2.1", "2001:db8::1", "Desktop.example"}));
            QCOMPARE(bound["requestedAddress"].toString(), QString("192.0.2.1:48991"));
            const auto saved = PeerStore::read(path+"/peers.json");
            QVERIFY(!manager.editPeer("saved", "Desktop", "192.0.2.1\nhttps://host/path", 48989, 48991));
            QVERIFY(!manager.editPeer("saved", "Desktop", " \n ", 48989, 48991));
            QVERIFY(!manager.editPeer("saved", "Desktop", "a1 a2 a3 a4 a5 a6 a7 a8 a9", 48989, 48991));
            QCOMPARE(PeerStore::read(path+"/peers.json"), saved);
        }
        HostManager host(nullptr, dir.path()+"/host");
        PeerManager manager(&host,cert,key,path,0,QHostAddress::LocalHost);
        QCOMPARE(manager.peers().first().toMap()["addresses"].toStringList(),
                 QStringList({"192.0.2.1", "2001:db8::1", "Desktop.example"}));
        QVERIFY(manager.editPeer("saved", "Desktop", "desktop.example", 48989, 48991));
        QVERIFY(!manager.peers().first().toMap().contains("addresses"));
}

void PeerBinding::fractionalOutputScale() {
        QCOMPARE(DeskPortDisplay::scaleForOutput({2880, 1620}, {1920, 1080}, 2.0), 1.5);
        QCOMPARE(DeskPortDisplay::scaleForOutput({3840, 2160}, {1920, 1080}, 1.0), 2.0);
        QCOMPARE(DeskPortDisplay::scaleForOutput({1920, 1080}, {1920, 1080}, 2.0), 1.0);
        QCOMPARE(DeskPortDisplay::scaleForOutput({}, {1920, 1080}, 1.5), 1.5);
        QCOMPARE(DeskPortDisplay::scaleForOutput({1080, 1920}, {1920, 1080}, 1.5), 1.5);
}
