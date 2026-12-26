#include "ui-pages.h"

void UiPages::browserPairingRemovalKeepsOtherBrowsersAndReportsFailure() {
        QTemporaryDir dir;
        HostManager host(nullptr, dir.path()+"/host");
        PeerManager peers(&host, credential("TEST_CERT_A"), credential("TEST_KEY_A"), dir.path()+"/peers", 0, QHostAddress::LocalHost);
        QQmlEngine engine;
        const QString gui = qEnvironmentVariable("TEST_GUI_DIR");
        QQmlComponent themeComponent(&engine, QUrl::fromLocalFile(gui+"/UiTheme.qml"));
        QScopedPointer<QObject> theme(themeComponent.create()); QVERIFY(theme);
        QQmlComponent fixture(&engine);
        fixture.setData(R"(import QtQuick 2.9
QtObject {
 property string accessCode: "123456"
 property real accessCodeExpiresAt: Date.now() + 17500
 property real codeLockedUntil: 0
 property int qrRequests: 0
 property int resets: 0
 function authenticatorQr() { qrRequests += 1; return "data:image/svg+xml;base64,PHN2ZyB4bWxucz0naHR0cDovL3d3dy53My5vcmcvMjAwMC9zdmcnIHZpZXdCb3g9JzAgMCAxIDEnLz4=" }
 function resetAuthenticator() { resets += 1; return true }
 property bool listening: true
 property bool tailnetListening: true
 property bool tailnetIdentity: true
 property string qrSource: ""
 property string qrSelected: ""
 property string copied: ""
 property string errorString: ""
 property var urls: []
 function qrForUrl(url) { qrSelected = url; return "data:image/svg+xml;base64,PHN2ZyB4bWxucz0naHR0cDovL3d3dy53My5vcmcvMjAwMC9zdmcnIHZpZXdCb3g9JzAgMCAxIDEnLz4=" }
 function copyText(text) { copied = text; return true }
 property var pairedBrowsers: [{id: "one", name: "Chrome fixture"}, {id: "two", name: "Safari fixture"}]
 property string removed: ""
 property bool writable: false
 function revokeBrowser(id) {
   removed = id
   if (!writable) return false
   pairedBrowsers = pairedBrowsers.filter(function(browser) { return browser.id !== id })
   return true
 }
})", QUrl());
        QScopedPointer<QObject> browser(fixture.create()); QVERIFY2(browser, qPrintable(fixture.errorString()));
        browser->setProperty("urls", QStringList{"https://example.invalid:48992/", "https://tailnet.invalid:48992/"});
        engine.rootContext()->setContextProperty("ui", theme.data());
        engine.rootContext()->setContextProperty("hostManager", &host);
        engine.rootContext()->setContextProperty("peerManager", &peers);
        engine.rootContext()->setContextProperty("browserHost", browser.data());
        engine.rootContext()->setContextProperty("diagnostics", &Diagnostics::instance());
        QStringList warnings;
        connect(&engine, &QQmlEngine::warnings, this, [&](const QList<QQmlError>& errors) {
            for (const auto& error : errors) warnings << error.toString();
        });
        QQmlComponent component(&engine, QUrl::fromLocalFile(gui+"/HostView.qml"));
        QScopedPointer<QObject> page(component.create()); QVERIFY2(page, qPrintable(component.errorString()));
        auto item = qobject_cast<QQuickItem*>(page.data()); QVERIFY(item);
        QQuickWindow window; window.resize(820, 1100);
        item->setParentItem(window.contentItem()); item->setSize(QSizeF(820, 1100));
        auto details = findVisual(item, "browserAccessDetails"); QVERIFY(details);
        details->setProperty("checked", true); window.show(); QTest::qWait(80);
        // The access code stays hidden until the operator asks to see it.
        auto code = findVisual(item, "browserAccessCode"); QVERIFY(code);
        QVERIFY(!code->property("text").toString().contains("123456"));
        auto showCode = findVisual(item, "browserAccessShowCode"); QVERIFY(showCode);
        showCode->setProperty("checked", true);
        QTRY_COMPARE(code->property("text").toString(), QString("123456"));
        showCode->setProperty("checked", false);
        QTRY_VERIFY(!code->property("text").toString().contains("123456"));
        // The 30-second code shows its remaining time; lockout is announced.
        auto countdown = findVisual(item, "browserAccessCodeCountdown"); QVERIFY(countdown);
        QTRY_VERIFY(QRegularExpression("\\b1[5-8]\\b").match(countdown->property("text").toString()).hasMatch());
        auto locked = findVisual(item, "browserAccessCodeLocked"); QVERIFY(locked);
        QVERIFY(!locked->property("visible").toBool());
        browser->setProperty("codeLockedUntil", double(QDateTime::currentMSecsSinceEpoch() + 600000));
        QTRY_VERIFY(locked->property("visible").toBool());
        // The authenticator QR carries the secret, so it is generated only on request.
        auto authenticator = findVisual(item, "browserAuthenticatorToggle"); QVERIFY(authenticator);
        auto qr = findVisual(item, "browserAuthenticatorQr"); QVERIFY(qr);
        QCOMPARE(browser->property("qrRequests").toInt(), 0); QVERIFY(!qr->property("visible").toBool());
        authenticator->setProperty("checked", true);
        QTRY_VERIFY(qr->property("visible").toBool()); QCOMPARE(browser->property("qrRequests").toInt(), 1);
        auto reset = findVisual(item, "browserAuthenticatorReset"); QVERIFY(reset);
        QVERIFY(QMetaObject::invokeMethod(reset, "clicked"));
        QCOMPARE(browser->property("resets").toInt(), 1); QCOMPARE(browser->property("qrRequests").toInt(), 2);
        authenticator->setProperty("checked", false);
        QTRY_VERIFY(!qr->property("visible").toBool());
        auto state = findVisual(item, "browserAccessState"); QVERIFY(state);
        QVERIFY(state->property("text").toString().contains("Tailscale"));
        auto copyUrl = findVisual(item, "copyBrowserUrl-1"); QVERIFY(copyUrl);
        QVERIFY(QMetaObject::invokeMethod(copyUrl, "clicked"));
        QCOMPARE(browser->property("copied").toString(), QString("https://tailnet.invalid:48992/"));
        auto switchQr = findVisual(item, "qrBrowserUrl-1"); QVERIFY(switchQr);
        QVERIFY(QMetaObject::invokeMethod(switchQr, "clicked"));
        QTRY_COMPARE(browser->property("qrSelected").toString(), QString("https://tailnet.invalid:48992/"));
        auto first = findVisual(item, "revokeBrowserPairing-one"); QVERIFY(first);
        QVERIFY(findVisual(item, "revokeBrowserPairing-two"));
        const auto screenshot = qEnvironmentVariable("DESKPORT_PAIRING_UI_SHOT");
        if (!screenshot.isEmpty()) QVERIFY(window.grabWindow().save(screenshot));
        QVERIFY(QMetaObject::invokeMethod(first, "clicked"));
        QCOMPARE(browser->property("removed").toString(), QString("one"));
        QVERIFY(!page->property("browserPairingError").toString().isEmpty());
        QVERIFY(findVisual(item, "revokeBrowserPairing-one"));
        browser->setProperty("writable", true);
        QVERIFY(QMetaObject::invokeMethod(first, "clicked"));
        QTRY_VERIFY(!findVisual(item, "revokeBrowserPairing-one"));
        QVERIFY(findVisual(item, "revokeBrowserPairing-two"));
        QVERIFY(page->property("browserPairingError").toString().isEmpty());
        QVERIFY(!host.running()); QVERIFY(peers.peers().isEmpty());
        const auto bad = warnings.filter(QRegularExpression("ReferenceError|TypeError|binding loop|Binding loop|Cannot assign|Unable to assign"));
        QVERIFY2(bad.isEmpty(), qPrintable(bad.join('\n')));
}

void UiPages::pagesLoadWithoutChangingAccessOrSettings() {
        QTemporaryDir dir;
        HostManager host(nullptr,dir.path()+"/host");
        PeerManager peers(&host,credential("TEST_CERT_A"),credential("TEST_KEY_A"),dir.path()+"/peers",0,QHostAddress::LocalHost);
        QQmlEngine engine;
        const QString gui=qEnvironmentVariable("TEST_GUI_DIR");
        QQmlComponent themeComponent(&engine,QUrl::fromLocalFile(gui+"/UiTheme.qml"));
        QScopedPointer<QObject> theme(themeComponent.create()); QVERIFY(theme);
        engine.rootContext()->setContextProperty("ui",theme.data());
        engine.rootContext()->setContextProperty("diagnostics", &Diagnostics::instance());
        engine.rootContext()->setContextProperty("hostManager",&host);
        engine.rootContext()->setContextProperty("peerManager",&peers);
        QQuickWindow window;
        QStringList warnings;
        connect(&engine,&QQmlEngine::warnings,this,[&](const QList<QQmlError>& errors){for(const auto& e:errors) warnings<<e.toString();});
        QQmlComponent prefsAccess(&engine);
        prefsAccess.setData("import QtQuick 2.9; import StreamingPreferences 1.0; QtObject { property var prefs: StreamingPreferences }",QUrl());
        QScopedPointer<QObject> access(prefsAccess.create()); QVERIFY(access);
        auto prefs=access->property("prefs").value<QObject*>(); QVERIFY(prefs);
        for(const auto& name: {"SetupView","BindView","HostView","SettingsHome"}) {
            QQmlComponent component(&engine,QUrl::fromLocalFile(gui+"/"+name+".qml"));
            QVERIFY2(component.isReady(),qPrintable(component.errorString()));
            QScopedPointer<QObject> page(component.create()); QVERIFY2(page,qPrintable(component.errorString()));
            auto item=qobject_cast<QQuickItem*>(page.data()); QVERIFY(item);
            item->setParentItem(window.contentItem()); item->setWidth(780); item->setHeight(620);
            QTest::qWait(30);
            QVERIFY(page->property("contentHeight").toReal() > 0);
            QVERIFY(peers.peers().isEmpty()); QVERIFY(!peers.busy()); QVERIFY(!host.running());
            QCOMPARE(prefs->property("width").toInt(),2048);
            QCOMPARE(prefs->property("fps").toInt(),75);
            QCOMPARE(prefs->property("bitrateKbps").toInt(),125000);
            QCOMPARE(prefs->property("saves").toInt(),0);
            if(QString(name)=="SettingsHome") {
                QVERIFY(!page->findChild<QObject*>("resolutionChoice"));
                QVERIFY(!page->findChild<QObject*>("settingsSections"));
                auto themeChoice=page->findChild<QObject*>("themeChoice"); QVERIFY(themeChoice);
                QVERIFY(QMetaObject::invokeMethod(themeChoice,"activated",Q_ARG(int,2)));
                QCOMPARE(prefs->property("uiTheme").toInt(),2);
                auto accent=page->findChild<QObject*>("accentChoice"); QVERIFY(accent);
                QVERIFY(QMetaObject::invokeMethod(accent,"activated",Q_ARG(int,3)));
                QCOMPARE(prefs->property("uiAccent").toInt(),3);
                auto traffic=page->findChild<QObject*>("showTrafficSwitch"); QVERIFY(traffic);
                QVERIFY(QMetaObject::invokeMethod(traffic,"switched",Q_ARG(bool,false)));
                QVERIFY(!prefs->property("showTraffic").toBool());
                // Off by default; the information button explains it without toggling it.
                auto titleBar=page->findChild<QObject*>("hideStreamTitleBarSwitch"); QVERIFY(titleBar);
                QVERIFY(!titleBar->property("on").toBool());
                auto titleBarInfo=page->findChild<QObject*>("hideStreamTitleBarSwitchInfo"); QVERIFY(titleBarInfo);
                QVERIFY(titleBarInfo->property("visible").toBool());
                auto titleBarPanel=page->findChild<QObject*>("titleBarPanel"); QVERIFY(titleBarPanel);
                QVERIFY(QMetaObject::invokeMethod(titleBarInfo,"clicked"));
                QTRY_VERIFY(titleBarPanel->property("visible").toBool());
                QCOMPARE(titleBarPanel->property("paragraphs").toList().size(),3);
                QVERIFY(!titleBar->property("detail").toString().isEmpty());
                QCOMPARE(titleBarPanel->property("paragraphs").toList().at(1).toString(),
                         titleBar->property("detail").toString());
                QVERIFY(!prefs->property("hideStreamTitleBar").toBool());
                QVERIFY(QMetaObject::invokeMethod(titleBarPanel,"close"));
                QVERIFY(QMetaObject::invokeMethod(titleBar,"switched",Q_ARG(bool,true)));
                QVERIFY(prefs->property("hideStreamTitleBar").toBool());
                QTRY_VERIFY(titleBar->property("on").toBool());
                auto autoMax=page->findChild<QObject*>("autoMaximizeRemoteWindowsSwitch"); QVERIFY(autoMax);
                QVERIFY(!autoMax->property("on").toBool());
                QVERIFY(QMetaObject::invokeMethod(autoMax,"switched",Q_ARG(bool,true)));
                QVERIFY(prefs->property("autoMaximizeRemoteWindows").toBool());
                QTRY_VERIFY(autoMax->property("on").toBool());
                QVERIFY(QMetaObject::invokeMethod(autoMax,"switched",Q_ARG(bool,false)));
                QVERIFY(!prefs->property("autoMaximizeRemoteWindows").toBool());
                QCOMPARE(prefs->property("bitrateKbps").toInt(),125000);
                QObject* languages=page->findChild<QObject*>("languageChoice"); QVERIFY(languages);
                QVERIFY(QMetaObject::invokeMethod(languages,"activated",Q_ARG(int,2)));
                QCOMPARE(prefs->property("language").toInt(),3);
                QCOMPARE(prefs->property("retranslations").toInt(),1);

            }
        }
        const auto bad=warnings.filter(QRegularExpression("ReferenceError|TypeError|binding loop|Binding loop|Cannot assign|Unable to assign|Missing parent|Component is not ready"));
        QVERIFY2(bad.isEmpty(),qPrintable(bad.join('\n')));
}

void UiPages::clientOnlyBindingPageDoesNotAdvertiseSharing() {
        QTemporaryDir dir;
        HostManager host(nullptr,dir.path()+"/host");
        PeerManager peers(&host,credential("TEST_CERT_A"),credential("TEST_KEY_A"),
            dir.path()+"/peers",0,QHostAddress::LocalHost,PeerManager::Mode::ClientOnly);
        QQmlEngine engine;
        const QString gui=qEnvironmentVariable("TEST_GUI_DIR");
        QQmlComponent themeComponent(&engine,QUrl::fromLocalFile(gui+"/UiTheme.qml"));
        QScopedPointer<QObject> theme(themeComponent.create()); QVERIFY(theme);
        engine.rootContext()->setContextProperty("ui",theme.data());
        engine.rootContext()->setContextProperty("hostManager",&host);
        engine.rootContext()->setContextProperty("peerManager",&peers);
        QQmlComponent component(&engine,QUrl::fromLocalFile(gui+"/BindView.qml"));
        QVERIFY2(component.isReady(),qPrintable(component.errorString()));
        QScopedPointer<QObject> page(component.create()); QVERIFY2(page,qPrintable(component.errorString()));
        QCOMPARE(page->property("heading").toString(),QString("Request access to a computer"));
        auto text=page->findChild<QObject*>("bindingScope"); QVERIFY(text);
        QVERIFY(text->property("text").toString().contains("does not share its own desktop"));
        QCOMPARE(peers.port(),0); QVERIFY(!host.running()); QVERIFY(peers.peers().isEmpty());
}

void UiPages::themeFollowsSystemAndAllowsIndependentOverrides() {
        QQmlEngine engine;
        QQmlComponent component(&engine,QUrl::fromLocalFile(qEnvironmentVariable("TEST_GUI_DIR")+"/UiTheme.qml"));
        QScopedPointer<QObject> theme(component.create()); QVERIFY(theme);
        theme->setProperty("systemDark",true); QVERIFY(theme->property("dark").toBool());
        theme->setProperty("mode",1); QVERIFY(!theme->property("dark").toBool());
        theme->setProperty("mode",2); theme->setProperty("systemDark",false); QVERIFY(theme->property("dark").toBool());
        theme->setProperty("mode",0); QVERIFY(!theme->property("dark").toBool());
        theme->setProperty("systemAccent",QColor("#8055bf"));
        QCOMPARE(theme->property("baseAccent").value<QColor>(),QColor("#8055bf"));
        theme->setProperty("accentMode",1);
        auto fixed=theme->property("baseAccent");
        theme->setProperty("systemAccent",QColor("#23754f")); QCOMPARE(theme->property("baseAccent"),fixed);
        for(int mode=1;mode<=2;++mode) for(int accent=0;accent<=4;++accent) {
            theme->setProperty("mode",mode); theme->setProperty("accentMode",accent);
            auto color=theme->property("accent").value<QColor>();
            auto text=theme->property("accentText").value<QColor>();
            auto luminance=[](QColor c) {
                auto f=[](double v){ return v<=0.04045 ? v/12.92 : std::pow((v+0.055)/1.055,2.4); };
                return 0.2126*f(c.redF())+0.7152*f(c.greenF())+0.0722*f(c.blueF());
            };
            double a=luminance(color),b=luminance(text);
            QVERIFY((qMax(a,b)+0.05)/(qMin(a,b)+0.05)>=4.5);
        }
}

void UiPages::deviceSettingsDoNotDuplicateAddressEditing() {
        QQmlEngine engine;
        const auto gui = qEnvironmentVariable("TEST_GUI_DIR");
        QQmlComponent themeComponent(&engine, QUrl::fromLocalFile(gui + "/UiTheme.qml"));
        QScopedPointer<QObject> theme(themeComponent.create()); QVERIFY(theme);
        engine.rootContext()->setContextProperty("ui", theme.data());
        QQmlComponent component(&engine);
        component.setData("import QtQuick 2.9; import StreamingPreferences 1.0; DeviceSettings { preferences: StreamingPreferences; deviceName: \"Studio\"; deviceId: \"device-a\" }", QUrl::fromLocalFile(gui + "/address-test.qml"));
        QScopedPointer<QObject> page(component.create()); QVERIFY2(page, qPrintable(component.errorString()));
        QVERIFY(!page->findChild<QObject*>("changeDeviceAddress"));
        QVERIFY(!page->findChild<QObject*>("savedDeviceAddress"));
        QVERIFY(!page->findChild<QObject*>("editPeerAddress"));
}

void UiPages::deviceSettingsAreSeparate() {
        QTemporaryDir directory;
        PreviewHost host(nullptr,directory.path()+"/host");
        PeerManager manager(&host,credential("TEST_CERT_A"),credential("TEST_KEY_A"),directory.path()+"/binding",0,QHostAddress::LocalHost);
        QQmlEngine engine;
        engine.rootContext()->setContextProperty("peerManager",&manager);
        const QString gui=qEnvironmentVariable("TEST_GUI_DIR");
        QQmlComponent themeComponent(&engine,QUrl::fromLocalFile(gui+"/UiTheme.qml"));
        QScopedPointer<QObject> theme(themeComponent.create()); QVERIFY(theme);
        engine.rootContext()->setContextProperty("ui",theme.data());
        QQmlComponent accessComponent(&engine);
        accessComponent.setData("import QtQuick 2.9; import StreamingPreferences 1.0; QtObject { property var prefs: StreamingPreferences }",QUrl());
        QScopedPointer<QObject> access(accessComponent.create());
        auto prefs=access->property("prefs").value<QObject*>(); QVERIFY(prefs);
        prefs->setProperty("deviceId","synthetic-device");
        engine.rootContext()->setContextProperty("testPrefs",prefs);
        QQmlComponent component(&engine);
        component.setData("import QtQuick 2.9; DeviceSettings { preferences: testPrefs; deviceName: \"Studio\" }",QUrl::fromLocalFile(gui+"/device-test.qml"));
        QScopedPointer<QObject> page(component.create()); QVERIFY2(page,qPrintable(component.errorString()));
        QVERIFY(!page->findChild<QObject*>("themeChoice"));
        auto mode=page->findChild<QObject*>("devicePictureMode"); QVERIFY(mode);
        QCOMPARE(prefs->property("saves").toInt(),0);
        QVERIFY(QMetaObject::invokeMethod(mode,"activated",Q_ARG(int,3)));
        QCOMPARE(prefs->property("fps").toInt(),30);
        QCOMPARE(prefs->property("bitrateKbps").toInt(),5000);
        QVERIFY(!prefs->property("smartStreaming").toBool());
        QVERIFY(QMetaObject::invokeMethod(mode,"activated",Q_ARG(int,0)));
        QVERIFY(prefs->property("smartStreaming").toBool());
        QCOMPARE(prefs->property("uiTheme").toInt(),0);
        auto policy=page->findChild<QObject*>("deviceDisplayPolicy"); QVERIFY(policy);
        QCOMPARE(policy->property("currentIndex").toInt(),0);
        policy->setProperty("currentIndex",2);
        QVERIFY(QMetaObject::invokeMethod(policy,"activated",Q_ARG(int,2)));
        QCOMPARE(prefs->property("displayPolicy").toInt(),2);
        auto adjustment=page->findChild<QObject*>("deviceDesktopAdjustment"); QVERIFY(adjustment);
        QCOMPARE(adjustment->property("currentIndex").toInt(),5);
        QVERIFY(QMetaObject::invokeMethod(adjustment,"activated",Q_ARG(int,0)));
        QCOMPARE(prefs->property("desktopAdjustment").toDouble(),0.5);
        QVERIFY(QMetaObject::invokeMethod(adjustment,"activated",Q_ARG(int,9)));
        QCOMPARE(prefs->property("desktopAdjustment").toDouble(),1.5);
        auto windowChoice=page->findChild<QObject*>("windowModeChoice"); QVERIFY(windowChoice);
        QVERIFY(QMetaObject::invokeMethod(windowChoice,"activated",Q_ARG(int,1)));
        QCOMPARE(prefs->property("windowMode").toInt(),1);
        QVERIFY(QMetaObject::invokeMethod(windowChoice,"activated",Q_ARG(int,2)));
        QCOMPARE(prefs->property("windowMode").toInt(),2);
        // Basic switches: fit to window, sound and input.
        auto fit=page->findChild<QObject*>("deviceFitWindow"); QVERIFY(fit);
        const bool adaptive=prefs->property("adaptiveResolution").toBool();
        QVERIFY(QMetaObject::invokeMethod(fit,"clicked"));
        QCOMPARE(prefs->property("adaptiveResolution").toBool(),!adaptive);
        // Advanced streaming settings expand in place; nothing is pushed.
        auto advanced=page->findChild<QObject*>("deviceAdvancedButton"); QVERIFY(advanced);
        auto section=page->findChild<QObject*>("deviceAdvanced"); QVERIFY(section);
        QVERIFY(!section->property("visible").toBool());
        QVERIFY(QMetaObject::invokeMethod(advanced,"clicked"));
        QVERIFY(page->property("advancedOpen").toBool());
        auto ime = page->findChild<QObject*>("localTextInputSwitch"); QVERIFY(ime);
        auto systemKeys = page->findChild<QObject*>("systemKeysChoice"); QVERIFY(systemKeys);
        const int savedKeysMode = prefs->property("captureSysKeysMode").toInt();
        QVERIFY(QMetaObject::invokeMethod(ime, "switched", Q_ARG(bool, true)));
        QVERIFY(prefs->property("localTextInput").toBool());
        QVERIFY(!systemKeys->property("enabled").toBool());
        QCOMPARE(prefs->property("captureSysKeysMode").toInt(), savedKeysMode);
        QVERIFY(QMetaObject::invokeMethod(ime, "switched", Q_ARG(bool, false)));
        QVERIFY(systemKeys->property("enabled").toBool());
}

void UiPages::managedSessionNavigation() {
        TestComputers::resetLayout();
        QTemporaryDir directory;
        SessionPreviewHost host(nullptr,directory.path()+"/host");
        PeerManager peers(&host,credential("TEST_CERT_A"),credential("TEST_KEY_A"),directory.path()+"/peers",0,QHostAddress::LocalHost);
        QQmlEngine engine;
        QQmlComponent fixture(&engine);
        fixture.setData(R"(import QtQuick 2.9
QtObject {
 property bool busy: true
 property bool canvasEnabled: true
 property var frameWindow: null
 function trackCanvasWindowFrame(window) { frameWindow = window }
 function setCanvasWindowFrameless(hidden) {
   if (frameWindow) frameWindow.flags = hidden ? (Qt.Window | Qt.FramelessWindowHint) : Qt.Window
 }
 property bool canvasVisible: false
 property var canvas: ({})
 property var presentation: null
 property int answer: -1
 function updateCanvas(state) {}
 function canvasInput(event) {}
 function answerCanvasQuestion(choice) { answer=choice }
 property string selectedId: "device-a"
 property var selectedTraffic: ({received:100, sent:20})
 property int listRequests: 0
 property string disconnected: ""
 property string reconnected: ""
 property string fullscreenId: ""
 property var states: ({"device-a":"connected", "device-b":"connected"})
 function open(id, name, address) { select(id) }
 function reconnect(id) { reconnected=id }
 function fullscreen(id) { fullscreenId=id }
 function setSecondState(state) { states={"device-a":"connected", "device-b":state} }
 property var sessions: [ {id:"device-a", name:"First desktop", state:"connected", selected:true, error:""}, {id:"device-b", name:"Second desktop", state:"connected", selected:false, error:""} ]
 function setFirstError(message) {
   states={"device-a":"error", "device-b":"connected"}
   sessions=[{id:"device-a", name:"First desktop", state:"error", selected:true, error:message}, {id:"device-b", name:"Second desktop", state:"connected", selected:false, error:""}]
 }
 function restoreFirst() { states={"device-a":"connected", "device-b":"connected"} }
 function select(id) { selectedId=id }
 property int recalls: 0
 function recall() { recalls++; select(selectedId); return true }
 function showDevices() { listRequests++ }
 function disconnectSession(id) { disconnected=id }
})",QUrl());
        QScopedPointer<QObject> manager(fixture.create()); QVERIFY(manager);
        engine.rootContext()->setContextProperty("sessionManager",manager.data());
        engine.rootContext()->setContextProperty("diagnostics", &Diagnostics::instance());
        engine.rootContext()->setContextProperty("hostManager", &host);
        engine.rootContext()->setContextProperty("peerManager", &peers);
        engine.rootContext()->setContextProperty("initialView", QString("qrc:/gui/PcView.qml"));
        engine.rootContext()->setContextProperty("startInBackground", true);
        engine.rootContext()->setContextProperty("startSharingPage", false);
        QStringList warnings;
        connect(&engine,&QQmlEngine::warnings,this,[&](const QList<QQmlError>& errors){for(const auto& e:errors) warnings<<e.toString();});
        QQmlComponent component(&engine,QUrl("qrc:/gui/main.qml"));
        QScopedPointer<QObject> root(component.create()); QVERIFY2(root,qPrintable(component.errorString()));
        auto window=qobject_cast<QQuickWindow*>(root.data()); QVERIFY(window);
        manager->setProperty("frameWindow", QVariant::fromValue<QObject*>(window));
        window->resize(800,620); window->show(); QTest::qWait(100);
        QVERIFY(!findVisual(window->contentItem(),"sessionStrip"));
        QVERIFY(!findVisual(window->contentItem(),"sessionSelect-b"));
        QVERIFY(QMetaObject::invokeMethod(root.data(),"recallRemoteSession"));
        QCOMPARE(manager->property("recalls").toInt(),1);
        QCOMPARE(manager->property("selectedId").toString(),QString("device-a"));
        QVERIFY(QMetaObject::invokeMethod(root.data(),"showDevices"));
        QCOMPARE(manager->property("listRequests").toInt(),1);
        QCOMPARE(manager->property("sessions").value<QJSValue>().toVariant().toList().size(),2);
        QVERIFY(!findVisual(window->contentItem(),"sessionDisconnect-a"));
        QCOMPARE(manager->property("disconnected").toString(),QString());
        auto first=findVisual(window->contentItem(),"device-device-a",true); QVERIFY(first);
        auto second=findVisual(window->contentItem(),"device-device-b",true); QVERIFY(second);
        auto firstCard=first->property("contentItem").value<QObject*>(); QVERIFY(firstCard);
        auto secondCard=second->property("contentItem").value<QObject*>(); QVERIFY(secondCard);
        QCOMPARE(firstCard->property("actionText").toString(),QString("Return to desktop"));
        QCOMPARE(secondCard->property("actionText").toString(),QString("Return to desktop"));
        for (auto card : {secondCard,firstCard,secondCard}) {
            QVERIFY(QMetaObject::invokeMethod(card,"activateRequested"));
            QCOMPARE(manager->property("selectedId").toString(), card == firstCard ? QString("device-a") : QString("device-b"));
        }
        auto firstPanel=first->findChild<QObject*>("devicePanel-device-a"); QVERIFY(firstPanel);
        QVERIFY(QMetaObject::invokeMethod(manager.data(),"setFirstError",Q_ARG(QVariant,QString("Canvas fixture failed"))));
        QTRY_COMPARE(firstPanel->property("sessionError").toString(),QString("Canvas fixture failed"));
        auto failureLabel=firstPanel->findChild<QObject*>("panelSessionError"); QVERIFY(failureLabel);
        QCOMPARE(failureLabel->property("text").toString(),QString("Canvas fixture failed"));
        QVERIFY(QMetaObject::invokeMethod(manager.data(),"restoreFirst"));
        // A background card's actions must never affect the selected B session.
        QVERIFY(QMetaObject::invokeMethod(firstPanel,"reconnectRequested"));
        QCOMPARE(manager->property("reconnected").toString(),QString("device-a"));
        QVERIFY(QMetaObject::invokeMethod(firstPanel,"fullscreenRequested"));
        QCOMPARE(manager->property("fullscreenId").toString(),QString("device-a"));
        QVERIFY(QMetaObject::invokeMethod(firstPanel,"disconnectRequested"));
        QCOMPARE(manager->property("disconnected").toString(),QString("device-a"));
        QCOMPARE(manager->property("selectedId").toString(),QString("device-b"));
        for (const auto& state : {"starting", "stopping", "error", "connected"}) {
            QVERIFY(QMetaObject::invokeMethod(manager.data(),"setSecondState",Q_ARG(QVariant,QString(state))));
            QCOMPARE(secondCard->property("activeSession").toBool(),QString(state)=="connected");
            QCOMPARE(root->property("activeHostId").toString(),QString(state)=="connected" ? QString("device-b") : QString());
            QVERIFY(firstCard->property("activeSession").toBool());
            QVERIFY(!secondCard->property("statusText").toString().isEmpty());
        }
        const QString shots=qEnvironmentVariable("DESKPORT_UI_SCREENSHOTS");
        if (!shots.isEmpty()) { QTest::qWait(250); QDir().mkpath(shots); QVERIFY(window->grabWindow().save(shots+"/multiple-sessions.png")); }
#ifdef Q_OS_LINUX
        QQmlComponent settingsAccess(&engine);
        settingsAccess.setData(R"(import QtQuick 2.9
import StreamingPreferences 1.0
import SystemProperties 1.0
QtObject {
 property var prefs: StreamingPreferences
 property var system: SystemProperties
})", QUrl());
        QScopedPointer<QObject> settings(settingsAccess.create()); QVERIFY(settings);
        auto preferences = settings->property("prefs").value<QObject*>(); QVERIFY(preferences);
        auto system = settings->property("system").value<QObject*>(); QVERIFY(system);
        system->setProperty("isRunningWayland", true);
        preferences->setProperty("hideStreamTitleBar", true);
        QTRY_VERIFY(window->flags().testFlag(Qt::FramelessWindowHint));
        const auto framelessRoot = window->winId();
        for (int i = 0; i < 10; ++i) {
            manager->setProperty("canvasVisible", i % 2 == 0);
            QTRY_VERIFY(window->flags().testFlag(Qt::FramelessWindowHint));
            QCOMPARE(window->winId(), framelessRoot);
        }
        // XWayland keeps the X11 behavior: only the remote canvas is frameless.
        system->setProperty("isRunningXWayland", true);
        QTRY_VERIFY(!window->flags().testFlag(Qt::FramelessWindowHint));
        manager->setProperty("canvasVisible", true);
        QTRY_VERIFY(window->flags().testFlag(Qt::FramelessWindowHint));
        preferences->setProperty("hideStreamTitleBar", false);
        QTRY_VERIFY(!window->flags().testFlag(Qt::FramelessWindowHint));
        manager->setProperty("canvasVisible", false);
        system->setProperty("isRunningWayland", false);
        system->setProperty("isRunningXWayland", false);
#endif
        // Connection progress and confirmation replace content in this same root.
        const auto nativeRoot = window->winId();
        auto topBar = findVisual(window->contentItem(), "topBar", true); QVERIFY(topBar);
        TestPresentation retainedPresentation;
        retainedPresentation.backdrop = QStringLiteral("data:image/png;base64,iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAYAAAAfFcSJAAAADUlEQVR4nGP4z8DwHwAFAAH/iZk9HQAAAABJRU5ErkJggg==");
        manager->setProperty("presentation", QVariant::fromValue(&retainedPresentation));
        manager->setProperty("canvasVisible", true);
        QTRY_VERIFY(findVisual(window->contentItem(), "sessionCanvas", true));
        QTRY_VERIFY(!topBar->isVisible());
        auto canvasPage = findVisual(window->contentItem(), "sessionCanvasPage", true); QVERIFY(canvasPage);
        auto verifyCanvasBounds = [&] {
            QCOMPARE(canvasPage->mapToScene(QPointF()), QPointF());
            QCOMPARE(canvasPage->size(), window->contentItem()->size());
            QVERIFY(!topBar->isVisible());
            QCOMPARE(window->winId(), nativeRoot);
        };
        verifyCanvasBounds();
        window->resize(1040,740);
        QTRY_COMPARE(canvasPage->width(), qreal(1040));
        verifyCanvasBounds();
        QVERIFY(findVisual(window->contentItem(), "canvasCancelConnection", true));
        QVariantMap question{{"id",1},{"title","Fixture host in use"},{"text","Continue?"},{"cancel","Cancel"},{"accept","Continue"}};
        manager->setProperty("canvas", QVariantMap{{"question",question}});
        QTRY_VERIFY(findVisual(window->contentItem(), "canvasConfirmConnection", true));
        verifyCanvasBounds();
        auto confirm = findVisual(window->contentItem(), "canvasConfirmConnection", true);
        QVERIFY(QMetaObject::invokeMethod(confirm, "clicked"));
        QCOMPARE(manager->property("answer").toInt(),1);
        manager->setProperty("canvas", QVariantMap{});
        if (!shots.isEmpty()) { QTest::qWait(250); QVERIFY(window->grabWindow().save(shots+"/edge-to-edge-connecting.png")); }
        QPointer<QQuickItem> retainedCanvas = findVisual(window->contentItem(), "sessionCanvas", true);
        QVERIFY(retainedCanvas);
        retainedCanvas->setProperty("frameReady", true);
        QTRY_VERIFY(!findVisual(window->contentItem(), "canvasCancelConnection", true));
        auto backdrop = findVisual(window->contentItem(), "canvasTransitionBackdrop");
        QVERIFY(backdrop);
        QVERIFY(!backdrop->isVisible());
        // Prepare the picture while live video is still visible, so showing
        // the reconnect overlay does not wait for PNG decode on the UI path.
        QTRY_COMPARE(backdrop->property("status").toInt(), 1); // Image.Ready
        manager->setProperty("canvas", QVariantMap{{"waiting",true}});
        QTRY_VERIFY(backdrop->isVisible());
        QTRY_VERIFY(findVisual(window->contentItem(), "canvasCancelConnection", true));
        QVERIFY(backdrop->property("source").toUrl().toString().startsWith("data:image/png;base64,"));
        QTRY_COMPARE(backdrop->property("status").toInt(), 1); // Image.Ready: the in-memory PNG decoded.
        manager->setProperty("canvas", QVariantMap{});
        QTRY_VERIFY(!backdrop->isVisible());
        manager->setProperty("canvasVisible", false);
        QTRY_VERIFY(!findVisual(window->contentItem(), "sessionCanvas", true));
        QVERIFY(retainedCanvas); // Hidden, not destroyed with its decoder.
        QTRY_VERIFY(topBar->isVisible());
        window->setProperty("pollingActive", true);
        manager->setProperty("canvasVisible", true);
        QTRY_VERIFY(!window->property("pollingActive").toBool());
        QTRY_COMPARE(findVisual(window->contentItem(), "sessionCanvas", true), retainedCanvas.data());
        QVERIFY(retainedCanvas->property("frameReady").toBool());
        QVERIFY(!findVisual(window->contentItem(), "canvasCancelConnection", true));
        QVERIFY(!topBar->isVisible());
        manager->setProperty("canvasVisible", false);
        if (window->isActive()) QTRY_VERIFY(window->property("pollingActive").toBool());
        manager->setProperty("presentation", QVariant::fromValue<QObject*>(nullptr));
        QTRY_VERIFY(!retainedCanvas); // Ending a session releases its canvas.
        QCOMPARE(window->winId(),nativeRoot);
        QVERIFY2(warnings.isEmpty(),qPrintable(warnings.join('\n')));
}

void UiPages::tailscaleDialogRendersAndValidatesWithoutWarnings() {
        QQmlEngine engine;
        const QString gui = qEnvironmentVariable("TEST_GUI_DIR");
        QQmlComponent themeComponent(&engine, QUrl::fromLocalFile(gui + "/UiTheme.qml"));
        QScopedPointer<QObject> theme(themeComponent.create()); QVERIFY(theme);
        QQmlComponent tsFixture(&engine);
        tsFixture.setData(R"(import QtQuick 2.12
QtObject {
    property bool available: true
    property bool configured: true
    property bool enabled: true
    property string state: "running"
    property string summaryText: "100.64.0.10"
    property string systemStatusText: "Not detected"
    property bool systemActive: false
    property string selfIp: "100.64.0.10"
    property string selfName: "deskport-mac"
    property string tailnet: "example.ts.net"
    property string controlUrl: ""
    property string hostname: "deskport-mac"
    property string authUrl: "https://login.example.invalid/a/1234"
    property string lastError: ""
    property var peers: [
        {name: "studio-pc", ip: "100.64.0.20", os: "linux", online: true, direct: true, relay: "", routeLabel: "Online · Direct"}
    ]
    property string copied: ""
    property string savedUrl: ""
    property string savedHost: ""
    property string signedKey: ""
    property int refreshes: 0
    property int logouts: 0
    property int interactiveSignIns: 0
    property string pingedTarget: ""
    signal pingFinished(string target, bool ok, string summary)
    function setEnabled(on) { if (!on || configured) enabled = on }
    function startInteractiveSignIn() { interactiveSignIns++; enabled = true }
    function saveConfig(url, host) { savedUrl = url; savedHost = host; controlUrl = url; hostname = host }
    function signInWithAuthKey(key) { signedKey = key }
    function logout() { logouts++ }
    function refresh() { refreshes++ }
    function pingPeer(target) { pingedTarget = target; pingFinished(target, true, "Direct P2P (203.0.113.2:41641) · RTT: 4.2 ms") }
    function peerRouteLabel(host) { return "Tailscale Direct" }
    function isRouteRelayed(host) { return false }
    function copyText(text) { copied = text; return true }
})", QUrl());
        QScopedPointer<QObject> ts(tsFixture.create()); QVERIFY2(ts, qPrintable(tsFixture.errorString()));
        engine.rootContext()->setContextProperty("ui", theme.data());
        engine.rootContext()->setContextProperty("diagnostics", &Diagnostics::instance());
        engine.rootContext()->setContextProperty("tailscaleManager", ts.data());
        QStringList warnings;
        connect(&engine, &QQmlEngine::warnings, this, [&](const QList<QQmlError>& errors) {
            for (const auto& error : errors) warnings << error.toString();
        });
        QQmlComponent component(&engine, QUrl::fromLocalFile(gui + "/SettingsHome.qml"));
        QVERIFY2(component.isReady(), qPrintable(component.errorString()));
        QScopedPointer<QObject> page(component.create()); QVERIFY2(page, qPrintable(component.errorString()));
        auto item = qobject_cast<QQuickItem*>(page.data()); QVERIFY(item);
        QQuickWindow window; window.resize(820, 900);
        item->setParentItem(window.contentItem()); item->setSize(QSizeF(820, 900));
        window.show(); QTest::qWait(80);
        auto row = page->findChild<QObject*>("tailscaleRow"); QVERIFY(row);
        QVERIFY(row->property("visible").toBool());
        QCOMPARE(row->property("value").toString(), QString("100.64.0.10"));
        QVERIFY(QMetaObject::invokeMethod(row, "clicked"));
        auto dialog = page->findChild<QObject*>("tailscaleDialog"); QVERIFY(dialog);
        QTRY_VERIFY(dialog->property("visible").toBool());
        QVERIFY(ts->property("refreshes").toInt() >= 1);
        auto copySelf = dialog->findChild<QObject*>("tailscaleCopySelfIp"); QVERIFY(copySelf);
        QVERIFY(QMetaObject::invokeMethod(copySelf, "clicked"));
        QCOMPARE(ts->property("copied").toString(), QString("100.64.0.10"));
        auto controlField = dialog->findChild<QObject*>("tailscaleControlField"); QVERIFY(controlField);
        auto saveBtn = dialog->findChild<QObject*>("tailscaleSaveButton"); QVERIFY(saveBtn);
        controlField->setProperty("text", QString("ftp://invalid"));
        QVERIFY(QMetaObject::invokeMethod(saveBtn, "clicked"));
        auto formErr = dialog->findChild<QObject*>("tailscaleFormError"); QVERIFY(formErr);
        QVERIFY(!formErr->property("text").toString().isEmpty());
        controlField->setProperty("text", QString("https://hs.example.invalid"));
        QVERIFY(QMetaObject::invokeMethod(saveBtn, "clicked"));
        QCOMPARE(ts->property("savedUrl").toString(), QString("https://hs.example.invalid"));
        auto dialogContent = dialog->property("contentItem").value<QQuickItem*>(); QVERIFY(dialogContent);
        auto peerPing = findVisual(dialogContent, "tailscalePeerPing-0"); QVERIFY(peerPing);
        QVERIFY(QMetaObject::invokeMethod(peerPing, "clicked"));
        QCOMPARE(ts->property("pingedTarget").toString(), QString("100.64.0.20"));
        auto pingNotice = findVisual(dialogContent, "tailscalePingNotice"); QVERIFY(pingNotice);
        QVERIFY(pingNotice->property("text").toString().contains("Direct P2P"));
        auto enableSwitch = dialog->findChild<QObject*>("tailscaleEnableSwitch"); QVERIFY(enableSwitch);
        auto signInBtn = dialog->findChild<QObject*>("tailscaleSignInButton"); QVERIFY(signInBtn);
        auto logoutRow = dialog->findChild<QObject*>("tailscaleLogoutRow"); QVERIFY(logoutRow);
        QVERIFY(enableSwitch->property("visible").toBool());
        QVERIFY(!signInBtn->property("visible").toBool());
        QVERIFY(logoutRow->property("visible").toBool());
        ts->setProperty("configured", false);
        ts->setProperty("enabled", false);
        ts->setProperty("selfIp", QString());
        ts->setProperty("authUrl", QString());
        ts->setProperty("state", QString("disabled"));
        QVERIFY(!enableSwitch->property("visible").toBool());
        QVERIFY(signInBtn->property("visible").toBool());
        QVERIFY(!logoutRow->property("visible").toBool());
        QVERIFY(QMetaObject::invokeMethod(signInBtn, "clicked"));
        QCOMPARE(ts->property("interactiveSignIns").toInt(), 1);
        QVERIFY(ts->property("enabled").toBool());
        QVERIFY(!enableSwitch->property("visible").toBool());
        QVERIFY(logoutRow->property("visible").toBool());
        ts->setProperty("configured", true);
        ts->setProperty("enabled", false);
        QVERIFY(enableSwitch->property("visible").toBool());
        QVERIFY(!signInBtn->property("visible").toBool());
        QVERIFY(logoutRow->property("visible").toBool());
        const auto bad = warnings.filter(QRegularExpression("ReferenceError|TypeError|binding loop|Binding loop|Cannot assign|Unable to assign|Missing parent|Component is not ready"));
        QVERIFY2(bad.isEmpty(), qPrintable(bad.join('\n')));
}
