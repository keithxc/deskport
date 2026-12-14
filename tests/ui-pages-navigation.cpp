#include "ui-pages.h"

void UiPages::navigationAndDeviceIdentity_data() {
        QTest::addColumn<QString>("outcome");
        for (auto name : {"streaming", "failure", "cancel"}) QTest::newRow(name) << QString(name);
}

void UiPages::navigationAndDeviceIdentity() {
        QFETCH(QString, outcome);
        TestComputers::resetLayout();
        QTemporaryDir directory;
        PreviewHost host(nullptr,directory.path()+"/host");
        PeerManager peers(&host,credential("TEST_CERT_A"),credential("TEST_KEY_A"),directory.path()+"/peers",0,QHostAddress::LocalHost);
        TestSession session;
        QQmlEngine::setObjectOwnership(&session,QQmlEngine::CppOwnership);
        QQmlEngine engine;
        engine.rootContext()->setContextProperty("diagnostics", &Diagnostics::instance());
        engine.rootContext()->setContextProperty("hostManager", &host);
        engine.rootContext()->setContextProperty("peerManager", &peers);
        engine.rootContext()->setContextProperty("initialView", QString("qrc:/gui/PcView.qml"));
        engine.rootContext()->setContextProperty("startInBackground", true);
        engine.rootContext()->setContextProperty("startSharingPage", false);
        engine.rootContext()->setContextProperty("testSession", &session);
        TrafficBudget budget(nullptr, false);
        budget.today = [] { return QStringLiteral("2026-10-15"); };
        engine.rootContext()->setContextProperty("trafficBudget", &budget);
        QFile source(qEnvironmentVariable("TEST_GUI_DIR")+"/main.qml"); QVERIFY(source.open(QIODevice::ReadOnly));
        auto qml=source.readAll();
        qml.insert(qml.lastIndexOf('}'), R"(
 function testStart() { stackView.push("qrc:/gui/StreamSegue.qml", {session:testSession, appName:"Desktop"}, StackView.Immediate) }
 function testSettings() { showDevices(); navigateTo("qrc:/gui/SettingsHome.qml", "SettingsHome") }
 function testSharing() { showDevices(); navigateTo("qrc:/gui/HostView.qml", "HostView") }
 function testBinding() { showDevices(); navigateTo("qrc:/gui/BindView.qml", "BindView") }
 function testRemove() { var p=stackView.currentItem; p.confirmRemove(p.computerModel,1,"Offline fixture") }
 function testGrid() { return stackView.currentItem }
 function testCards() { StreamingPreferences.compactDevices = false }
 function testSameSettings() { navigateTo("qrc:/gui/SettingsHome.qml", "SettingsHome") }
 function testTheme(mode) { StreamingPreferences.uiTheme = mode }
 property alias testDepth: stackView.depth
 property alias testCurrentPage: stackView.currentItem
)");
        QStringList warnings;
        connect(&engine,&QQmlEngine::warnings,this,[&](const QList<QQmlError>& errors){for(const auto& e:errors) warnings<<e.toString();});
        QQmlComponent component(&engine); component.setData(qml,QUrl("qrc:/gui/main.qml"));
        QScopedPointer<QObject> root(component.create()); QVERIFY2(root,qPrintable(component.errorString()));
        auto window=qobject_cast<QQuickWindow*>(root.data()); QVERIFY(window);
        window->resize(1120,620); window->show(); QTest::qWait(100);
#ifdef Q_OS_MACOS
        if (outcome == "cancel") {
            struct RestoreDirection {
                Qt::LayoutDirection value;
                ~RestoreDirection() { QGuiApplication::setLayoutDirection(value); }
            } restore{QGuiApplication::layoutDirection()};
            auto bar = findVisual(window->contentItem(), "titlebarContent"); QVERIFY(bar);
            const double originalInset = root->property("windowButtonsEnd").toDouble();
            for (double inset : {originalInset, 129.0}) {
                root->setProperty("windowButtonsEnd", inset);
                for (auto direction : {Qt::LeftToRight, Qt::RightToLeft}) {
                    QGuiApplication::setLayoutDirection(direction);
                    QTRY_VERIFY2(std::abs(bar->x() - inset - 16) < 0.5,
                        qPrintable(QString("Physical left titlebar clearance: %1, expected %2").arg(bar->x()).arg(inset + 16)));
                }
            }
            root->setProperty("windowButtonsEnd", originalInset);
        }
#endif
        auto memoryButton = findVisual(window->contentItem(), "memorySummary"); QVERIFY(memoryButton);
        QVERIFY(memoryButton->property("text").toString().contains("10 MiB"));
        QVERIFY(QMetaObject::invokeMethod(memoryButton, "clicked"));
        auto memoryPopup = root->findChild<QObject*>("memoryDetails"); QVERIFY(memoryPopup);
        QVERIFY(memoryPopup->property("visible").toBool());
        QVERIFY(QMetaObject::invokeMethod(memoryPopup, "close"));
        window->resize(800,620); QTest::qWait(100);
        auto updateButton = findVisual(window->contentItem(), "versionUpdateButton"); QVERIFY(updateButton);
        QVERIFY(updateButton->property("highlighted").toBool());
        QVERIFY(QMetaObject::invokeMethod(updateButton, "clicked"));
        auto updatePopup = root->findChild<QObject*>("updateDialog"); QVERIFY(updatePopup);
        QVERIFY(updatePopup->property("visible").toBool());
        QVERIFY(QMetaObject::invokeMethod(updatePopup, "close"));
        QCOMPARE(root->property("testDepth").toInt(),2);
        // Discard only initial setup navigation, which is scheduled once.
        QVERIFY(QMetaObject::invokeMethod(root.data(),"showDevices"));
        QVERIFY(QMetaObject::invokeMethod(root.data(),"testBinding")); QTest::qWait(100);
        auto addDevicePopup=root->findChild<QObject*>("addDeviceDialog"); QVERIFY(addDevicePopup);
        QTRY_VERIFY(addDevicePopup->property("visible").toBool());
        QCOMPARE(root->property("testDepth").toInt(),1);
        QCOMPARE(root->property("testCurrentPage").value<QObject*>()->objectName(),QString("Devices"));
        QVERIFY(addDevicePopup->property("modal").toBool());
        QVERIFY(addDevicePopup->property("width").toReal() <= 460);
        QTest::qWait(200);
        if(!qEnvironmentVariable("DESKPORT_UI_SCREENSHOTS").isEmpty())
            QVERIFY(window->grabWindow().save(qEnvironmentVariable("DESKPORT_UI_SCREENSHOTS")+"/add-device-popup.png"));
        QTest::mouseClick(window,Qt::LeftButton,Qt::NoModifier,QPoint(5,window->height()/2));
        QTRY_VERIFY(!addDevicePopup->property("visible").toBool());
        QCOMPARE(root->property("testDepth").toInt(),1);
        QVERIFY(QMetaObject::invokeMethod(root.data(),"testBinding"));
        QTRY_VERIFY(addDevicePopup->property("visible").toBool());
        const QVariantMap newlyBound{{"name","New computer"}};
        QVERIFY(QMetaObject::invokeMethod(&peers,"peerBound",Q_ARG(QVariantMap,newlyBound),Q_ARG(bool,true)));
        QTRY_VERIFY(!addDevicePopup->property("visible").toBool());
        QTRY_COMPARE(root->property("testDepth").toInt(),1);
        QCOMPARE(root->property("testCurrentPage").value<QObject*>()->objectName(),QString("Devices"));
        QCOMPARE(session.executions, 0); // Binding never starts a stream.
        QSignalSpy deleted(&peers,&PeerManager::deviceRemovalFinished);
        QVERIFY(QMetaObject::invokeMethod(root.data(),"testRemove"));
        auto removalPopup=root->property("testCurrentPage").value<QObject*>()->findChild<QObject*>("removeDeviceDialog");
        QVERIFY(removalPopup); QTRY_VERIFY(removalPopup->property("visible").toBool());
        QTest::qWait(250);
        auto deleteButton=findVisual(window->contentItem(),"dialogAcceptButton"); QVERIFY(deleteButton);
        QTest::mouseClick(window,Qt::LeftButton,Qt::NoModifier,deleteButton->mapToScene(QPointF(deleteButton->width()/2,deleteButton->height()/2)).toPoint());
        QTRY_COMPARE_WITH_TIMEOUT(deleted.size(),1,1000);
        QCOMPARE(deleted.first().first().toString(),QString("device-b"));
        QVERIFY(deleted.first().at(1).toBool());
        QVERIFY(QMetaObject::invokeMethod(root.data(),"showOperation",Q_ARG(QVariant,QString("Disconnecting…"))));
        auto progress=root->findChild<QObject*>("operationProgress"); QVERIFY(progress);
        QTRY_VERIFY(progress->property("visible").toBool());
        QVERIFY(window->isVisible());
        QVERIFY(QMetaObject::invokeMethod(root.data(),"finishOperation"));
        QTRY_VERIFY(!progress->property("visible").toBool());
        QVERIFY(QMetaObject::invokeMethod(root.data(),"testStart"));
        QTRY_COMPARE(session.executions,1);
        QCOMPARE(root->property("activeHostId").toString(),QString("device-a"));
        QVERIFY(QMetaObject::invokeMethod(&peers,"peerBound",Q_ARG(QVariantMap,newlyBound),Q_ARG(bool,true)));
        QTest::qWait(100);
        QCOMPARE(session.executions, 1); // An incoming binding cannot replace it.
        QCOMPARE(root->property("activeHostId").toString(),QString("device-a"));
        // Hold transport/window creation pending: returning must keep progress
        // visible even after the connection callback (which is not window-ready).
        QVERIFY(QMetaObject::invokeMethod(root.data(),"showDevicesDuringSession"));
        QVERIFY(!session.viewerRequested);
        QVERIFY(QMetaObject::invokeMethod(root.data(),"prepareViewerRecall"));
        QVERIFY(window->isVisible());
        QVERIFY(session.viewerRequested);
        emit session.connectionStarted();
        QVERIFY(window->isVisible());
        QTest::qWait(250);
        QVERIFY(window->isVisible());
        QVERIFY(QMetaObject::invokeMethod(root.data(),"showDevicesDuringSession"));
        if (outcome != "streaming") {
            if (outcome == "cancel") {
                QVERIFY(QMetaObject::invokeMethod(root.data(),"prepareViewerRecall"));
                auto cancel = root->findChild<QObject*>("cancelReconnect"); QVERIFY(cancel);
                QVERIFY(QMetaObject::invokeMethod(cancel,"clicked"));
                QVERIFY(session.cancelled);
            } else emit session.stageFailed("Synthetic delayed host", -1, "");
            emit session.sessionFinished(0);
            QTRY_COMPARE(root->property("testDepth").toInt(),1);
            QVERIFY(window->isVisible());
            emit session.readyForDeletion();
            QTest::qWait(50);
            session.makeViewerReady(); // Late callback cannot hide Devices.
            QVERIFY(window->isVisible());
            QCOMPARE(session.executions,1);
            QVERIFY2(warnings.isEmpty(),qPrintable(warnings.join('\n')));
            return;
        }
        session.makeViewerReady();
        QVERIFY(window->isVisible()); // Late readiness must not steal Devices.
        QVERIFY(QMetaObject::invokeMethod(root.data(),"prepareViewerRecall"));
        QVERIFY(!window->isVisible());
        QPointer<QObject> retainedDevices;
        int recalls=0;
        connect(&host,&HostManager::viewerRecallRequested,this,[&]{recalls++;});
        for(int i=0;i<50;++i) {
            QVERIFY(QMetaObject::invokeMethod(root.data(),"showDevicesDuringSession"));
            QCOMPARE(root->property("testDepth").toInt(),3);
            auto currentDevices = root->property("testCurrentPage").value<QObject*>();
            if (i == 0) retainedDevices = currentDevices;
            else QCOMPARE(currentDevices, retainedDevices.data());
            QVERIFY(QMetaObject::invokeMethod(root.data(),"testSettings"));
            QCOMPARE(root->property("testDepth").toInt(),4);
            QVERIFY(QMetaObject::invokeMethod(root.data(),"testSameSettings"));
            QCOMPARE(root->property("testDepth").toInt(),4);
            QVERIFY(QMetaObject::invokeMethod(root.data(),"testSharing"));
            QCOMPARE(root->property("testDepth").toInt(),4);
            QVERIFY(QMetaObject::invokeMethod(root.data(),"prepareViewerRecall"));
            QCOMPARE(root->property("testDepth").toInt(),2);
            QVERIFY(!window->isVisible());
            QTest::qWait(20);
        }
        QCOMPARE(session.executions,1);
        QVERIFY(QMetaObject::invokeMethod(root.data(),"showDevicesDuringSession"));
        QTest::qWait(150);
        auto grid=root->property("testCurrentPage").value<QObject*>(); QVERIFY(grid);
        QCOMPARE(grid->property("count").toInt(),2);
        auto gridItem=qobject_cast<QQuickItem*>(grid); QVERIFY(gridItem);
        auto a=findVisual(gridItem,"device-device-a");
        auto b=findVisual(gridItem,"device-device-b");
        QVERIFY(a); QVERIFY(b);
        auto cardB=b->property("contentItem").value<QObject*>(); QVERIFY(cardB);
        auto cardA=a->property("contentItem").value<QObject*>(); QVERIFY(cardA);
        const int devicePageDepth = root->property("testDepth").toInt();
        QVERIFY(QMetaObject::invokeMethod(cardA,"detailsRequested"));
        auto devicePanel = a->findChild<QObject*>("devicePanel-device-a"); QVERIFY(devicePanel);
        QTRY_VERIFY(devicePanel->property("visible").toBool());
        QCOMPARE(root->property("testDepth").toInt(),devicePageDepth);
        if(!qEnvironmentVariable("DESKPORT_UI_SCREENSHOTS").isEmpty()) {
            QTest::qWait(200);
            QVERIFY(window->grabWindow().save(qEnvironmentVariable("DESKPORT_UI_SCREENSHOTS")+"/device-panel.png"));
        }
        auto panelAlias = findVisual(window->contentItem(),"panel-setAlias-device-a");
        QVERIFY(panelAlias); QVERIFY(panelAlias->isVisible()); QVERIFY(panelAlias->isEnabled());
        QVERIFY(QMetaObject::invokeMethod(panelAlias,"clicked"));
        auto renameDialog = grid->findChild<QObject*>("renameDeviceDialog"); QVERIFY(renameDialog);
        QTRY_VERIFY(renameDialog->property("visible").toBool());
        QTRY_VERIFY(!devicePanel->property("visible").toBool());
        QVERIFY(QMetaObject::invokeMethod(renameDialog,"reject"));
        QVERIFY(QMetaObject::invokeMethod(cardA,"detailsRequested"));
        QTRY_VERIFY(devicePanel->property("visible").toBool());
        auto panelGear = devicePanel->findChild<QObject*>("panelDeviceSettings"); QVERIFY(panelGear);
        QVERIFY(QMetaObject::invokeMethod(panelGear,"clicked"));
        QTRY_VERIFY(!devicePanel->property("visible").toBool());
        auto deviceSettingsDialog = grid->findChild<QObject*>("deviceSettingsDialog"); QVERIFY(deviceSettingsDialog);
        QTRY_VERIFY(deviceSettingsDialog->property("visible").toBool());
        QCOMPARE(root->property("testDepth").toInt(),devicePageDepth);
        QVERIFY(!deviceSettingsDialog->findChild<QObject*>("changeDeviceAddress"));
        if(!qEnvironmentVariable("DESKPORT_UI_SCREENSHOTS").isEmpty()) {
            QTest::qWait(200);
            QVERIFY(window->grabWindow().save(qEnvironmentVariable("DESKPORT_UI_SCREENSHOTS")+"/device-settings-popup.png"));
        }
        auto closeDeviceSettings = deviceSettingsDialog->findChild<QObject*>("panelClose"); QVERIFY(closeDeviceSettings);
        QVERIFY(QMetaObject::invokeMethod(closeDeviceSettings,"clicked"));
        QTRY_VERIFY(!deviceSettingsDialog->property("visible").toBool());
        QVERIFY(QMetaObject::invokeMethod(cardB,"activateRequested"));
        QCOMPARE(recalls,0);
        QVERIFY(QMetaObject::invokeMethod(cardA,"activateRequested"));
        QCOMPARE(recalls,1);
        auto header=findVisual(gridItem,"deviceHeader"); QVERIFY(header);
        auto first=qobject_cast<QQuickItem*>(a); QVERIFY(first);
        QVERIFY(first->mapToScene(QPointF()).y() >= header->mapToScene(QPointF(0,header->height())).y());
        // Arrange mode: dragging the second card over the first swaps them in the model.
        auto openDetails=grid->findChild<QObject*>("deviceDetails"); QVERIFY(openDetails);
        QVERIFY(QMetaObject::invokeMethod(openDetails,"close")); QTest::qWait(300);
        // Manual, then device controls, sharing and settings sit in the top bar.
        auto arrange=findVisual(window->contentItem(),"arrangeDevices"); QVERIFY(arrange);
        auto manual=findVisual(window->contentItem(),"manualButton"); QVERIFY(manual);
        auto devices=findVisual(window->contentItem(),"devicesButton"); QVERIFY(devices);
        auto refresh=findVisual(window->contentItem(),"refreshDevices"); QVERIFY(refresh);
        auto sharing=findVisual(window->contentItem(),"sharingButton"); QVERIFY(sharing);
        auto settings=findVisual(window->contentItem(),"settingsButton"); QVERIFY(settings);
        QVERIFY(manual->mapToScene(QPointF()).x() < devices->mapToScene(QPointF()).x());
        QVERIFY(devices->mapToScene(QPointF()).x() < arrange->mapToScene(QPointF()).x());
        QVERIFY(arrange->mapToScene(QPointF()).x() < refresh->mapToScene(QPointF()).x());
        QVERIFY(refresh->mapToScene(QPointF()).x() < sharing->mapToScene(QPointF()).x());
        QVERIFY(sharing->mapToScene(QPointF()).x() < settings->mapToScene(QPointF()).x());
        QVERIFY(QMetaObject::invokeMethod(refresh,"clicked"));
        QTest::qWait(80);
        QVERIFY(std::abs(refresh->property("rotation").toReal()) > 1.0);
        QVERIFY(findVisual(window->contentItem(),"settingsButton"));
        QVERIFY(findVisual(window->contentItem(),"sharingButton")); QVERIFY(findVisual(window->contentItem(),"trafficSummary"));
        // The global three-mode streaming selector sits beside the traffic chip and defaults to Standard (0).
        auto modeButton=findVisual(window->contentItem(),"streamingModeButton"); QVERIFY(modeButton);
        auto traffic=findVisual(window->contentItem(),"trafficSummary");
        QCOMPARE(modeButton->property("currentMode").toInt(), 0);
        QVERIFY(!modeButton->property("modeHighlighted").toBool());
        QVERIFY(traffic->mapToScene(QPointF()).x() < modeButton->mapToScene(QPointF()).x());
        QVERIFY(modeButton->mapToScene(QPointF()).x() < arrange->mapToScene(QPointF()).x());
        // Selecting Game (1), Data saver (2), and back to Standard (0) updates mode highlight cleanly.
        auto modePanel=window->findChild<QObject*>("streamingModePanel"); QVERIFY(modePanel);
        // Opening the mode switcher anchors the Silex-style popover beside the clicked button, not centred.
        QVERIFY(QMetaObject::invokeMethod(modeButton,"clicked"));
        QTRY_VERIFY(modePanel->property("opened").toBool());
        const auto btnTopLeft = modeButton->mapToScene(QPointF(0, 0));
        const auto btnBottomRight = modeButton->mapToScene(QPointF(modeButton->width(), modeButton->height()));
        const qreal panelX = modePanel->property("x").toReal();
        const qreal panelY = modePanel->property("y").toReal();
        const qreal panelW = modePanel->property("width").toReal();
        const qreal expectedX = std::max(10.0, std::min(window->width() - 10.0 - panelW, btnTopLeft.x()));
        QVERIFY2(std::abs(panelX - expectedX) <= 4.0,
                 qPrintable(QString("Expected mode popover x near %1, got %2").arg(expectedX).arg(panelX)));
        QVERIFY2(panelY >= btnBottomRight.y() && panelY <= btnBottomRight.y() + 16.0,
                 qPrintable(QString("Expected mode popover y below %1, got %2").arg(btnBottomRight.y()).arg(panelY)));
        if(!qEnvironmentVariable("DESKPORT_UI_SCREENSHOTS").isEmpty()) {
            QTest::qWait(120);
            QVERIFY(window->grabWindow().save(qEnvironmentVariable("DESKPORT_UI_SCREENSHOTS")+"/mode-popover.png"));
        }
        QVERIFY(QMetaObject::invokeMethod(modePanel,"close"));
        QTRY_VERIFY(!modePanel->property("visible").toBool());
        QVERIFY(QMetaObject::invokeMethod(modePanel,"choose",Q_ARG(QVariant,1)));
        QTRY_COMPARE(modeButton->property("currentMode").toInt(), 1);
        QVERIFY(modeButton->property("modeHighlighted").toBool());
        QVERIFY(QMetaObject::invokeMethod(modePanel,"choose",Q_ARG(QVariant,2)));
        QTRY_COMPARE(modeButton->property("currentMode").toInt(), 2);
        QVERIFY(modeButton->property("modeHighlighted").toBool());
        QVERIFY(QMetaObject::invokeMethod(modePanel,"choose",Q_ARG(QVariant,0)));
        QTRY_COMPARE(modeButton->property("currentMode").toInt(), 0);
        QVERIFY(!modeButton->property("modeHighlighted").toBool());
        // Daily budget: the chip turns amber at 70% and red at 85% of the limit.
        auto budgetChip = findVisual(window->contentItem(),"trafficBudgetChip"); QVERIFY(budgetChip);
        QVERIFY(!budgetChip->isVisible());
        budget.setEnabled(true); budget.setLimitGb(1.0);
        QTRY_VERIFY(budgetChip->isVisible());
        const auto normalColor = budgetChip->property("labelColor").value<QColor>();
        budget.account("test-session", 750000000);
        QCOMPARE(budget.level(), 1);
        QTRY_VERIFY(budgetChip->property("text").toString().contains("75%"));
        const auto warningColor = budgetChip->property("labelColor").value<QColor>();
        if(!qEnvironmentVariable("DESKPORT_UI_SCREENSHOTS").isEmpty()) {
            QVERIFY(QMetaObject::invokeMethod(modePanel,"choose",Q_ARG(QVariant,2)));
            QTest::qWait(200);
            QVERIFY(window->grabWindow().save(qEnvironmentVariable("DESKPORT_UI_SCREENSHOTS")+"/topbar-budget.png"));
            QVERIFY(QMetaObject::invokeMethod(modePanel,"choose",Q_ARG(QVariant,0)));
        }
        budget.account("test-session", 900000000);
        QCOMPARE(budget.level(), 2);
        const auto criticalColor = budgetChip->property("labelColor").value<QColor>();
        // The budget chip sits between the traffic chip and the streaming mode selector.
        QTRY_VERIFY(traffic->mapToScene(QPointF()).x() < budgetChip->mapToScene(QPointF()).x());
        QTRY_VERIFY(budgetChip->mapToScene(QPointF()).x() < modeButton->mapToScene(QPointF()).x());
        QVERIFY(normalColor != warningColor && warningColor != criticalColor && normalColor != criticalColor);
        auto budgetSection = window->findChild<QObject*>("trafficBudgetSection");
        QVERIFY(budgetSection);
        QVERIFY(window->findChild<QObject*>("trafficBudgetReset"));
        QVERIFY(window->findChild<QObject*>("trafficBudgetLimit"));
        budget.reset(); QCOMPARE(budget.usedBytes(), 0.0); QCOMPARE(budget.level(), 0);
        QTRY_COMPARE(budgetChip->property("labelColor").value<QColor>(), normalColor);
        budget.setEnabled(false);
        // Exceeding an enabled budget is reported once per day; a reset re-arms it.
        TrafficBudget detached(nullptr, false);
        detached.today = [] { return QStringLiteral("2026-10-15"); };
        QSignalSpy exceeded(&detached, &TrafficBudget::exceeded);
        detached.setLimitGb(0.5);
        detached.account("s", 600000000); QCOMPARE(exceeded.count(), 0); // disabled
        detached.setEnabled(true); QCOMPARE(exceeded.count(), 1);
        detached.account("s", 700000000); QCOMPARE(exceeded.count(), 1);
        detached.reset(); detached.account("s", 1300000000); QCOMPARE(exceeded.count(), 2);
        detached.today = [] { return QStringLiteral("2026-10-16"); };
        detached.account("s", 1400000000); QCOMPARE(detached.usedBytes(), 100000000.0); QCOMPARE(detached.level(), 0);
        // The right-hand buttons stay inside the window at every width.
        for (int width : {1120, 800, 640}) {
            window->resize(width, 620); QTest::qWait(10);
            QVERIFY(grid->property("resizing").toBool());
            const int gridWidth=int(grid->property("width").toReal());
            const int columns=grid->property("columns").toInt();
            QCOMPARE(grid->property("cellWidth").toInt(),
                     std::min(204, (std::max(1,gridWidth-32)-(columns-1)*12)/columns+12));
            QTRY_VERIFY_WITH_TIMEOUT(!grid->property("resizing").toBool(),250);
            const int cell=grid->property("cellWidth").toInt();
            const int side=grid->property("cardSide").toInt();
            QCOMPARE(grid->property("visualMargin").toInt(),
                     std::max(0, (gridWidth-(columns-1)*cell-side)/2));
            QCOMPARE(grid->property("leftMargin").toReal(),0.0);
            QCOMPARE(grid->property("rightMargin").toReal(),0.0);
            auto settingsButton=findVisual(window->contentItem(),"settingsButton");
            QVERIFY(settingsButton->mapToScene(QPointF(settingsButton->width(),0)).x() <= width);
            auto streamingModeBtn=findVisual(window->contentItem(),"streamingModeButton");
            QVERIFY(streamingModeBtn->isVisible());
            QVERIFY(streamingModeBtn->mapToScene(QPointF(streamingModeBtn->width(),0)).x() <= width);
        }
        // Exercise full rows across fractional widths and every column boundary.
        auto resizeModel=qobject_cast<TestComputers*>(grid->property("model").value<QObject*>());
        QVERIFY(resizeModel); resizeModel->setDeviceCount(12);
        for (int width : {940, 941, 1021, 1174, 1175, 1176, 1410, 1409, 939, 705, 704}) {
            window->resize(width,620); QTest::qWait(25);
            const int columns=grid->property("columns").toInt();
            const qreal cell=grid->property("cellWidth").toReal();
            const qreal row=grid->property("cellHeight").toReal();
            const qreal margin=grid->property("visualMargin").toReal();
            for(int i=0; i<columns+1; ++i) {
                auto item=findVisual(gridItem,"device-"+resizeModel->devices[i]); QVERIFY(item);
                QVERIFY2(std::abs(item->x()-(i%columns)*cell)<1.0,"card must occupy its expected column during resize");
                QVERIFY2(std::abs(item->mapToItem(qobject_cast<QQuickItem*>(grid),QPointF(0,0)).x()-margin-(i%columns)*cell)<1.0,
                         "card must stay centered inside the grid viewport");
                QVERIFY2(std::abs(item->y()-(i/columns)*row)<1.0,"card must occupy its expected row during resize");
                QCOMPARE(item->width(), item->height());
                QVERIFY(item->width() <= 192);
                auto surface=qobject_cast<QQuickItem*>(item->property("contentItem").value<QObject*>()); QVERIFY(surface);
                QCOMPARE(surface->width(), surface->height());
                QCOMPARE(surface->width(), item->width());
                QVERIFY(item->isVisible());
            }
            auto firstRow=qobject_cast<QQuickItem*>(findVisual(gridItem,"device-"+resizeModel->devices[0]));
            auto lastRow=qobject_cast<QQuickItem*>(findVisual(gridItem,"device-"+resizeModel->devices[columns-1]));
            QVERIFY(firstRow && lastRow);
            auto viewport=qobject_cast<QQuickItem*>(grid); QVERIFY(viewport);
            const qreal left=firstRow->mapToItem(viewport,QPointF()).x();
            const qreal right=grid->property("width").toReal()-lastRow->mapToItem(viewport,QPointF(lastRow->width(),0)).x();
            QVERIFY2(std::abs(left-right)<=1.0,"visible card row must have equal side margins");
        }
        if(!qEnvironmentVariable("DESKPORT_UI_SCREENSHOTS").isEmpty()) {
            window->resize(1021,800); QTest::qWait(100);
            QVERIFY(window->grabWindow().save(qEnvironmentVariable("DESKPORT_UI_SCREENSHOTS")+"/devices-resize.png"));
        }
        resizeModel->setDeviceCount(2);
        resizeModel->setShowAdd(true);
        for (int width : {560, 640, 720, 800}) {
            window->resize(width,620); QTest::qWait(100);
            auto add=findVisual(gridItem,"addCard"); QVERIFY(add);
            auto plus=findVisual(add,"addPlus"); QVERIFY(plus);
            auto addDevice=findVisual(add,"addDevice"); QVERIFY(addDevice);
            auto addGroup=findVisual(add,"addGroup"); QVERIFY(addGroup);
            const auto top=[add](QQuickItem* item) { return item->mapToItem(add,QPointF(0,0)).y(); };
            QVERIFY(plus->height()>0);
            QVERIFY(top(plus)>=0);
            QVERIFY(top(plus)+plus->height()<=top(addDevice)+0.5);
            QVERIFY(top(addDevice)+addDevice->height()<=top(addGroup)+0.5);
            QVERIFY(top(addGroup)+addGroup->height()<=add->height()+0.5);
            if (width==720 && !qEnvironmentVariable("DESKPORT_UI_SCREENSHOTS").isEmpty())
                QVERIFY(window->grabWindow().save(qEnvironmentVariable("DESKPORT_UI_SCREENSHOTS")+"/add-card-narrow.png"));
        }
        resizeModel->setShowAdd(false);
        window->resize(800,620); QTest::qWait(100);
        a=findVisual(gridItem,"device-device-a"); b=findVisual(gridItem,"device-device-b");
        first=qobject_cast<QQuickItem*>(a); QVERIFY(first && b);
        QVERIFY(arrange->isVisible());
        QVERIFY(QMetaObject::invokeMethod(arrange,"clicked"));
        QVERIFY(grid->property("arranging").toBool());
        QVERIFY(arrange->property("editing").toBool());
        auto computers=qobject_cast<QAbstractListModel*>(grid->property("model").value<QObject*>()); QVERIFY(computers);
        QTest::qWait(100);
        auto second=qobject_cast<QQuickItem*>(b); QVERIFY(second);
        const QPoint from=second->mapToScene(QPointF(second->width()/2,second->height()/2)).toPoint();
        const QPoint to=first->mapToScene(QPointF(first->width()*0.1,first->height()/2)).toPoint();
        QTest::mousePress(window,Qt::LeftButton,Qt::NoModifier,from);
        for(int step=1;step<=10;++step) {
            QMouseEvent move(QEvent::MouseMove,QPointF(from+(to-from)*step/10),QPointF(from+(to-from)*step/10),Qt::NoButton,Qt::LeftButton,Qt::NoModifier);
            QCoreApplication::sendEvent(window,&move); QTest::qWait(20);
        }
        QCOMPARE(computers->data(computers->index(0),Qt::UserRole+1).toString(),QString("device-b"));
        if(!qEnvironmentVariable("DESKPORT_UI_SCREENSHOTS").isEmpty()) {
            QTest::qWait(250); QVERIFY(window->grabWindow().save(qEnvironmentVariable("DESKPORT_UI_SCREENSHOTS")+"/devices-arrange.png"));
        }
        QTest::mouseRelease(window,Qt::LeftButton,Qt::NoModifier,to);
        QCOMPARE(recalls,1);
        QVERIFY(QMetaObject::invokeMethod(arrange,"clicked"));
        QVERIFY(!grid->property("arranging").toBool());
        QVERIFY(QMetaObject::invokeMethod(computers,"refreshFavorites"));
        QCOMPARE(computers->data(computers->index(0),Qt::UserRole+1).toString(),QString("device-b"));
        QVERIFY(QMetaObject::invokeMethod(computers,"moveComputer",Q_ARG(int,1),Q_ARG(int,0)));
        QCOMPARE(computers->data(computers->index(0),Qt::UserRole+1).toString(),QString("device-a"));
        // Groups: holding a device over the middle of another device groups them.
        QVERIFY(QMetaObject::invokeMethod(arrange,"clicked"));
        QTest::qWait(150);
        a=findVisual(gridItem,"device-device-a"); b=findVisual(gridItem,"device-device-b"); QVERIFY(a && b);
        {
            auto target=qobject_cast<QQuickItem*>(a), held=qobject_cast<QQuickItem*>(b);
            const QPoint start=held->mapToScene(QPointF(held->width()/2,held->height()/2)).toPoint();
            const QPoint end=target->mapToScene(QPointF(target->width()/2,target->height()/2)).toPoint();
            QTest::mousePress(window,Qt::LeftButton,Qt::NoModifier,start);
            for(int step=1;step<=10;++step) {
                const QPointF at=QPointF(start+(end-start)*step/10);
                QMouseEvent move(QEvent::MouseMove,at,at,Qt::NoButton,Qt::LeftButton,Qt::NoModifier);
                QCoreApplication::sendEvent(window,&move); QTest::qWait(20);
            }
            QCOMPARE(grid->property("combineIndex").toInt(),0);
            QCOMPARE(computers->data(computers->index(0),Qt::UserRole+1).toString(),QString("device-a"));
            if(!qEnvironmentVariable("DESKPORT_UI_SCREENSHOTS").isEmpty()) {
                QTest::qWait(200); QVERIFY(window->grabWindow().save(qEnvironmentVariable("DESKPORT_UI_SCREENSHOTS")+"/devices-group-drop.png"));
            }
            QTest::mouseRelease(window,Qt::LeftButton,Qt::NoModifier,end);
        }
        QTRY_COMPARE(computers->rowCount(),1);
        QVERIFY(computers->data(computers->index(0),Qt::UserRole+12).toBool());
        QCOMPARE(computers->data(computers->index(0),Qt::UserRole+14).toInt(),2);
        const QString groupId=computers->data(computers->index(0),Qt::UserRole+13).toString();
        QCOMPARE(grid->property("combineIndex").toInt(),-1);
        QVERIFY(QMetaObject::invokeMethod(arrange,"clicked"));
        QTest::qWait(150);
        auto groupCard=findVisual(gridItem,"group-"+groupId); QVERIFY(groupCard);
        if(!qEnvironmentVariable("DESKPORT_UI_SCREENSHOTS").isEmpty())
            QVERIFY(window->grabWindow().save(qEnvironmentVariable("DESKPORT_UI_SCREENSHOTS")+"/devices-group-card.png"));
        QVERIFY(QMetaObject::invokeMethod(groupCard,"clicked"));
        auto folderDialog=grid->findChild<QObject*>("groupFolderDialog"); QVERIFY(folderDialog);
        QTRY_VERIFY(folderDialog->property("visible").toBool());
        QCOMPARE(folderDialog->property("groupId").toString(),groupId);
        auto folderModel=qobject_cast<QAbstractListModel*>(grid->findChild<QObject*>("groupFolderModel")); QVERIFY(folderModel);
        auto editFolder=findVisual(window->contentItem(),"editGroupFolder"); QVERIFY(editFolder);
        QVERIFY(QMetaObject::invokeMethod(editFolder,"clicked"));
        QVERIFY(folderDialog->property("editing").toBool());
        QTest::qWait(150);
        if(!qEnvironmentVariable("DESKPORT_UI_SCREENSHOTS").isEmpty())
            QVERIFY(window->grabWindow().save(qEnvironmentVariable("DESKPORT_UI_SCREENSHOTS")+"/devices-group-open.png"));
        QVERIFY(QMetaObject::invokeMethod(folderDialog,"close"));
        QTRY_VERIFY(!folderDialog->property("visible").toBool());
        // Deleting a group keeps its devices: they return where the group was.
        auto groupPanel=grid->findChild<QObject*>("groupPanel"); QVERIFY(groupPanel);
        QVERIFY(QMetaObject::invokeMethod(groupPanel,"openFor",Q_ARG(QVariant,groupId)));
        QTRY_VERIFY(groupPanel->property("visible").toBool());
        if(!qEnvironmentVariable("DESKPORT_UI_SCREENSHOTS").isEmpty()) {
            QTest::qWait(200); QVERIFY(window->grabWindow().save(qEnvironmentVariable("DESKPORT_UI_SCREENSHOTS")+"/group-panel.png"));
        }
        auto deleteGroup=groupPanel->findChild<QObject*>("deleteGroup"); QVERIFY(deleteGroup);
        QVERIFY(QMetaObject::invokeMethod(deleteGroup,"clicked"));
        QTRY_COMPARE(computers->rowCount(),2);
        QCOMPARE(computers->data(computers->index(0),Qt::UserRole+1).toString(),QString("device-a"));
        QCOMPARE(computers->data(computers->index(1),Qt::UserRole+1).toString(),QString("device-b"));
        QTest::qWait(150);
        a=findVisual(gridItem,"device-device-a"); b=findVisual(gridItem,"device-device-b"); QVERIFY(a && b);
        // Capture only synthetic pages, never the user's running application.
        const QString shots=qEnvironmentVariable("DESKPORT_UI_SCREENSHOTS");
        if(!shots.isEmpty()) {
            QDir().mkpath(shots);
            // Dismiss the synthetic details dialog before screenshots.
            auto details=grid->findChild<QObject*>("deviceDetails"); QVERIFY(details);
            QVERIFY(QMetaObject::invokeMethod(details,"close"));
            window->resize(800,620); QTest::qWait(400);
            QVERIFY(window->grabWindow().save(shots+"/devices.png"));
            QVERIFY(QMetaObject::invokeMethod(computers,"setShowAdd",Q_ARG(bool,true)));
            QTest::qWait(200); QVERIFY(window->grabWindow().save(shots+"/devices-add.png"));
            QVERIFY(QMetaObject::invokeMethod(computers,"setShowAdd",Q_ARG(bool,false))); QTest::qWait(100);
            // setShowAdd resets the model and destroys its old delegates.
            a=findVisual(gridItem,"device-device-a"); QVERIFY(a);
            auto buttons=a->findChildren<QObject*>();
            for(auto button : buttons) if(button->property("text").toString()=="Return to desktop" && button->property("highlighted").isValid()) {
                auto content=button->property("contentItem").value<QObject*>(); QVERIFY(content);
                QCOMPARE(content->property("color").value<QColor>(), QColor("#ffffff"));
            }
            QVERIFY(QMetaObject::invokeMethod(root.data(),"testSharing"));
            window->resize(640,620); QTest::qWait(400);
            QVERIFY(window->grabWindow().save(shots+"/sharing-narrow.png"));
            QVERIFY(QMetaObject::invokeMethod(root.data(),"testSettings"));
            QTest::qWait(400); QVERIFY(window->grabWindow().save(shots+"/settings-narrow.png"));
            auto settings=root->property("testCurrentPage").value<QObject*>(); QVERIFY(settings);
            auto choice=settings->findChild<QObject*>("themeChoice"); QVERIFY(choice);
            QVERIFY(QMetaObject::invokeMethod(choice,"activated",Q_ARG(int,2)));
            QTest::qWait(100); QVERIFY(window->grabWindow().save(shots+"/settings-dark.png"));
            auto accent=settings->findChild<QObject*>("accentChoice"); QVERIFY(accent);
            QVERIFY(QMetaObject::invokeMethod(accent,"activated",Q_ARG(int,3)));
            QTest::qWait(100); QVERIFY(window->grabWindow().save(shots+"/appearance-dark.png"));
            QVERIFY(QMetaObject::invokeMethod(root.data(),"showDevicesDuringSession"));
            window->resize(1120,760); QTest::qWait(100);
            QVERIFY(window->grabWindow().save(shots+"/devices-dark.png"));
            {
                auto page=root->property("testCurrentPage").value<QObject*>(); QVERIFY(page);
                auto shown=page->property("model").value<QObject*>(); QVERIFY(shown);
                QVERIFY(QMetaObject::invokeMethod(shown,"setShowAdd",Q_ARG(bool,true)));
                QTest::qWait(200); QVERIFY(window->grabWindow().save(shots+"/devices-dark-add.png"));
                QVERIFY(QMetaObject::invokeMethod(shown,"setShowAdd",Q_ARG(bool,false)));
            }
            {
                // The bundled manual: first chapter open, the rest collapsed.
                auto manual=findVisual(window->contentItem(),"manualButton"); QVERIFY(manual);
                QVERIFY(QMetaObject::invokeMethod(manual,"clicked")); QTest::qWait(300);
                auto page=root->property("testCurrentPage").value<QObject*>(); QVERIFY(page);
                QCOMPARE(page->objectName(),QString("Manual"));
                QVERIFY(findVisual(qobject_cast<QQuickItem*>(page),"chapter0"));
                QVERIFY(window->grabWindow().save(shots+"/manual-dark.png"));
                // The page name sits right beside the section buttons and follows them.
                auto name=findVisual(window->contentItem(),"pageName"); QVERIFY(name);
                QVERIFY(name->isVisible());
                QCOMPARE(name->property("text").toString(),QString("Manual"));
                const QPointF nameEnd=name->mapToScene(QPointF(name->width(),0));
                const QPointF buttonsStart=qobject_cast<QQuickItem*>(manual)->mapToScene(QPointF(0,0));
                QVERIFY(nameEnd.x() <= buttonsStart.x());
                QVERIFY(buttonsStart.x()-nameEnd.x() < 24);
                QVERIFY(QMetaObject::invokeMethod(root.data(),"showDevicesDuringSession")); QTest::qWait(150);
                QCOMPARE(name->property("text").toString(),QString("Devices"));
            }
            QVERIFY(QMetaObject::invokeMethod(root.data(),"testCards"));
            QTest::qWait(100);
            auto current=root->property("testCurrentPage").value<QObject*>(); QVERIFY(current);
            QVERIFY(!current->property("compact").toBool());
            QVERIFY(window->grabWindow().save(shots+"/cards-dark.png"));
            window->resize(640,620); QTest::qWait(100);
            QVERIFY(!current->property("compact").toBool());
            QTranslator chinese;
            const auto catalogs=qEnvironmentVariable("DESKPORT_TRANSLATIONS_DIR",qEnvironmentVariable("TEST_GUI_DIR")+"/../languages");
            QVERIFY(chinese.load(catalogs+"/qml_zh_CN.qm"));
            QVERIFY(QCoreApplication::installTranslator(&chinese)); engine.retranslate();
            QTest::qWait(100); QVERIFY(window->grabWindow().save(shots+"/devices-chinese-narrow.png"));
            {
                // Device settings open as a panel over Devices, in Chinese.
                const int depth=root->property("testDepth").toInt();
                auto device=findVisual(qobject_cast<QQuickItem*>(current),"device-device-a"); QVERIFY(device);
                auto panel=device->findChild<QObject*>("devicePanel-device-a"); QVERIFY(panel);
                QVERIFY(QMetaObject::invokeMethod(panel,"settingsRequested"));
                auto settingsPanel=current->findChild<QObject*>("deviceSettingsDialog"); QVERIFY(settingsPanel);
                QTRY_VERIFY(settingsPanel->property("visible").toBool());
                QTest::qWait(250); QVERIFY(window->grabWindow().save(shots+"/device-settings-chinese.png"));
                auto advanced=findVisual(window->contentItem(),"deviceAdvancedButton"); QVERIFY(advanced);
                QVERIFY(QMetaObject::invokeMethod(advanced,"clicked"));
                QTest::qWait(250); QVERIFY(window->grabWindow().save(shots+"/device-advanced-chinese.png"));
                QCOMPARE(root->property("testDepth").toInt(),depth);
                QVERIFY(QMetaObject::invokeMethod(settingsPanel,"close")); QTest::qWait(250);
            }

            QCoreApplication::removeTranslator(&chinese); engine.retranslate();
            // Every redesigned surface in both themes, from synthetic data only.
            for (int mode : {1, 2}) {
                const QString suffix = mode == 1 ? "-light" : "-dark";
                auto capture=[&](const QString& name) { QTest::qWait(250); QVERIFY(window->grabWindow().save(shots+"/"+name+suffix+".png")); };
                QVERIFY(QMetaObject::invokeMethod(root.data(),"testTheme",Q_ARG(QVariant,mode)));
                window->resize(1120,760);
                QVERIFY(QMetaObject::invokeMethod(root.data(),"showDevicesDuringSession")); QTest::qWait(200);
                auto page=root->property("testCurrentPage").value<QObject*>(); QVERIFY(page);
                auto shown=page->property("model").value<QObject*>(); QVERIFY(shown);
                QVERIFY(QMetaObject::invokeMethod(shown,"setShowAdd",Q_ARG(bool,true)));
                capture("final-devices");
                QVERIFY(QMetaObject::invokeMethod(shown,"setSecondState",Q_ARG(int,2)));
                capture("final-devices-offline");
                QVERIFY(QMetaObject::invokeMethod(shown,"setSecondState",Q_ARG(int,1)));
                capture("final-devices-checking");
                QVERIFY(QMetaObject::invokeMethod(shown,"setSecondState",Q_ARG(int,2)));
                QTest::qWait(100);
                {
                    auto offline=findVisual(qobject_cast<QQuickItem*>(page),"device-device-b"); QVERIFY(offline);
                    auto card=offline->property("contentItem").value<QObject*>(); QVERIFY(card);
                    QCOMPARE(card->property("actionText").toString(),QString("Troubleshoot"));
                    QVERIFY(QMetaObject::invokeMethod(card,"activateRequested"));
                    auto panel=offline->findChild<QObject*>("devicePanel-device-b"); QVERIFY(panel);
                    QTRY_VERIFY(panel->property("visible").toBool());
                    capture("final-panel-offline");
                    QVERIFY(QMetaObject::invokeMethod(panel,"close")); QTest::qWait(250);
                }
                QVERIFY(QMetaObject::invokeMethod(shown,"setSecondState",Q_ARG(int,0)));
                QVERIFY(QMetaObject::invokeMethod(shown,"setShowAdd",Q_ARG(bool,false))); QTest::qWait(150);
                auto device=findVisual(qobject_cast<QQuickItem*>(page),"device-device-a"); QVERIFY(device);
                auto card=device->property("contentItem").value<QObject*>(); QVERIFY(card);
                QVERIFY(QMetaObject::invokeMethod(card,"detailsRequested"));
                auto panel=device->findChild<QObject*>("devicePanel-device-a"); QVERIFY(panel);
                QTRY_VERIFY(panel->property("visible").toBool());
                capture("final-panel");
                auto gear=panel->findChild<QObject*>("panelDeviceSettings"); QVERIFY(gear);
                QVERIFY(QMetaObject::invokeMethod(gear,"clicked"));
                auto settingsPanel=page->findChild<QObject*>("deviceSettingsDialog"); QVERIFY(settingsPanel);
                QTRY_VERIFY(settingsPanel->property("visible").toBool());
                const QSizeF panelSize(settingsPanel->property("width").toReal(),settingsPanel->property("height").toReal());
                QVERIFY(panelSize.width() <= 460); QVERIFY(panelSize.height() <= 760*0.82+1);
                capture("final-device-settings");
                auto policy=findVisual(window->contentItem(),"deviceDisplayPolicy"); QVERIFY(policy);
                QCOMPARE(policy->property("value").toString(),QString("Main + mirror"));
                QVERIFY(QMetaObject::invokeMethod(policy,"clicked"));
                auto options=policy->findChild<QObject*>("deviceDisplayPolicyPanel"); QVERIFY(options);
                QTRY_VERIFY(options->property("visible").toBool());
                capture("final-option-panel");
                QVERIFY(QMetaObject::invokeMethod(options,"close")); QTest::qWait(250);
                auto advanced=findVisual(window->contentItem(),"deviceAdvancedButton"); QVERIFY(advanced);
                QVERIFY(QMetaObject::invokeMethod(advanced,"clicked"));
                capture("final-device-advanced");
                QCOMPARE(root->property("testDepth").toInt(),3);
                QVERIFY(QMetaObject::invokeMethod(settingsPanel,"close")); QTest::qWait(250);
                auto remove=page->findChild<QObject*>("removeDeviceDialog"); QVERIFY(remove);
                remove->setProperty("pcName","Studio");
                QVERIFY(QMetaObject::invokeMethod(remove,"open"));
                capture("final-remove");
                QVERIFY(QMetaObject::invokeMethod(remove,"close")); QTest::qWait(250);
                // Pages below replace this device list; do not use it afterwards.
                auto manualButton=findVisual(window->contentItem(),"manualButton"); QVERIFY(manualButton);
                QVERIFY(QMetaObject::invokeMethod(manualButton,"clicked"));
                capture("final-manual");
                {
                    auto manualPage=qobject_cast<QQuickItem*>(root->property("testCurrentPage").value<QObject*>());
                    auto second=findVisual(manualPage,"chapterHeader1"); QVERIFY(second);
                    QVERIFY(QMetaObject::invokeMethod(second,"clicked"));
                    QCOMPARE(manualPage->property("openChapter").toInt(),1);
                    capture("final-manual-second");
                    QVERIFY(QMetaObject::invokeMethod(second,"clicked"));
                    QCOMPARE(manualPage->property("openChapter").toInt(),-1);
                    QVERIFY(QMetaObject::invokeMethod(findVisual(manualPage,"chapterHeader0"),"clicked"));
                }
                auto settingsButton=findVisual(window->contentItem(),"settingsButton"); QVERIFY(settingsButton);
                QVERIFY(QMetaObject::invokeMethod(settingsButton,"clicked"));
                capture("final-settings");
                auto settingsPage=root->property("testCurrentPage").value<QObject*>(); QVERIFY(settingsPage);
                auto privacy=settingsPage->findChild<QObject*>("privacyPanel"); QVERIFY(privacy);
                QVERIFY(QMetaObject::invokeMethod(privacy,"open"));
                capture("final-privacy");
                QVERIFY(QMetaObject::invokeMethod(privacy,"close")); QTest::qWait(250);
            }
            QVERIFY(QMetaObject::invokeMethod(root.data(),"showDevicesDuringSession")); QTest::qWait(250);
        }
        {
            // The selection slides to the section the current page belongs to.
            auto selection=findVisual(window->contentItem(),"sectionSelection"); QVERIFY(selection);
            QVERIFY(findVisual(window->contentItem(),"devicesButton"));
            const double devicesX=selection->property("x").toDouble();
            QVERIFY(devicesX > 0.0);
            auto manual=findVisual(window->contentItem(),"manualButton"); QVERIFY(manual);
            QVERIFY(QMetaObject::invokeMethod(manual,"clicked")); QTest::qWait(250);
            auto manualPage=root->property("testCurrentPage").value<QObject*>(); QVERIFY(manualPage);
            QCOMPARE(manualPage->objectName(),QString("Manual"));
            const double manualX=selection->property("x").toDouble();
            QVERIFY(manualX < devicesX);
            auto settings=findVisual(window->contentItem(),"settingsButton"); QVERIFY(settings);
            QVERIFY(QMetaObject::invokeMethod(settings,"clicked")); QTest::qWait(250);
            QVERIFY(selection->property("x").toDouble() > manualX);
            auto devices=findVisual(window->contentItem(),"devicesButton");
            QVERIFY(QMetaObject::invokeMethod(devices,"clicked")); QTest::qWait(250);
            QTRY_COMPARE(selection->property("x").toDouble(),devicesX);
            QVERIFY(!findVisual(window->contentItem(),"backButton"));
        }
        emit session.sessionFinished(0);
        QTRY_COMPARE(root->property("testDepth").toInt(),1);
        QVERIFY(root->property("activeHostId").toString().isEmpty());
        emit session.readyForDeletion(); QTest::qWait(50);
        const auto bad=warnings.filter(QRegularExpression("ReferenceError|TypeError|binding loop|Binding loop|Cannot assign|Unable to assign|Missing parent|Component is not ready"));
        QVERIFY2(bad.isEmpty(),qPrintable(bad.join('\n')));
}
