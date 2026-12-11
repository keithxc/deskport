#include <QtTest>
#include <QTemporaryDir>
#include <QJSEngine>
#include <QPointer>
#include "streaming/sessionlifetime.h"
#include "streaming/resizesettler.h"
#include "streaming/streamsnapshot.h"
#include "backend/sessionwindowstate.h"
#include "settings/streamingpreferences.h"
namespace WMUtils { bool isRunningWayland() { return false; } }
class DesktopState : public QObject {
    Q_OBJECT
private slots:
    void sessionSurvivesPageCollectionUntilCleanup_data() {
        QTest::addColumn<bool>("cleanupFirst");
        QTest::newRow("cleanup-during-exec") << true;
        QTest::newRow("cleanup-after-exec") << false;
    }
    void sessionSurvivesPageCollectionUntilCleanup() {
        QFETCH(bool, cleanupFirst);
        QJSEngine engine;
        QPointer<QObject> session = new QObject;
        QQmlEngine::setObjectOwnership(session, QQmlEngine::JavaScriptOwnership);
        engine.globalObject().setProperty("session", engine.newQObject(session));
        SessionLifetime lifetime(session);
        lifetime.beginExec();
        engine.evaluate("session = null");
        engine.collectGarbage();
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        QVERIFY(session);
        if (cleanupFirst) lifetime.cleanupFinished();
        else lifetime.endExec();
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        QVERIFY(session);
        if (cleanupFirst) lifetime.endExec();
        else lifetime.cleanupFinished();
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        QVERIFY(session.isNull());
    }

    void sessionExcludesReentryUntilBothOwnersFinish() {
        QPointer<QObject> first = new QObject, second = new QObject;
        SessionLifetime a(first), b(second);
        QVERIFY(a.beginExec());
        QVERIFY(!a.beginExec());
        QVERIFY(!b.beginExec());
        a.endExec();
        QVERIFY(SessionLifetime::busy());
        QVERIFY(!b.beginExec());
        a.cleanupFinished();
        QVERIFY(!SessionLifetime::busy());
        QVERIFY(b.beginExec());
        b.cleanupFinished();
        QVERIFY(SessionLifetime::busy());
        b.endExec();
        QVERIFY(!SessionLifetime::busy());
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        QVERIFY(first.isNull()); QVERIFY(second.isNull());
    }

    void resizeWaitsForFinalSizeAndDragRelease() {
        ResizeSettler settle;
        QVERIFY(!settle.update({1280, 720}, 1, 0, false));
        QVERIFY(!settle.update({1400, 800}, 1, 450, false));
        QVERIFY(!settle.update({1600, 900}, 1, 900, false));
        QVERIFY(!settle.update({1600, 900}, 1, 1399, false));
        QVERIFY(settle.update({1600, 900}, 1, 1400, false));
        QVERIFY(!settle.update({1600, 900}, 1, 1500, true));
        QVERIFY(!settle.update({1600, 900}, 1, 1999, false));
        QVERIFY(settle.update({1600, 900}, 1, 2000, false));
        QVERIFY(!settle.update({1600, 900}, 2, 2100, false));
        QVERIFY(!settle.update({}, 2, 2600, false));
        QVERIFY(!settle.update({1600, 900}, 2, 2700, false));
        QVERIFY(settle.update({1600, 900}, 2, 3200, false));
        ResizeSettler wrap;
        QVERIFY(!wrap.update({1280, 720}, 1, 0xffffff00u, false));
        QVERIFY(!wrap.update({1280, 720}, 1, 243, false));
        QVERIFY(wrap.update({1280, 720}, 1, 244, false));
    }

    void resumeCommitsAnAlreadySettledSizeImmediately() {
        ResizeSettler settle;
        settle.settled({2868, 1568}, 2, 1000);
        QVERIFY(settle.update({2868, 1568}, 2, 1000, false));
        settle.settled({2868, 1568}, 2, 1000);
        QVERIFY(!settle.update({2868, 1568}, 2, 1010, true)); // Dragging again.
        QVERIFY(!settle.update({2868, 1568}, 2, 1509, false));
        QVERIFY(settle.update({2868, 1568}, 2, 1510, false));
        settle.settled({2868, 1568}, 2, 2000);
        QVERIFY(!settle.update({3000, 1568}, 2, 2010, false)); // Resized during stop.
        QVERIFY(settle.update({3000, 1568}, 2, 2510, false));
        settle.settled({2868, 1568}, 2, 3000);
        QVERIFY(!settle.update({2868, 1568}, 1, 3010, false)); // Scale changed.
        settle.settled({}, 2, 100); // An invalid size never commits.
        QVERIFY(!settle.update({2868, 1568}, 2, 100, false));
    }

    void streamSnapshotIsPeriodicRequestableAndBlurred() {
        StreamSnapshot::clear();
        QVERIFY(StreamSnapshot::due(5000)); // The first rendered frame is captured.
        StreamSnapshot::captured(5000);
        QVERIFY(!StreamSnapshot::due(5000 + StreamSnapshot::IntervalMs - 1));
        QVERIFY(StreamSnapshot::due(5000 + StreamSnapshot::IntervalMs));
        QVERIFY(!StreamSnapshot::due(5000 + StreamSnapshot::IntervalMs, nullptr, StreamSnapshot::HighResIntervalMs));
        QVERIFY(StreamSnapshot::due(5000 + StreamSnapshot::HighResIntervalMs, nullptr, StreamSnapshot::HighResIntervalMs));
        StreamSnapshot::captured(9000);
        StreamSnapshot::request(); // A resize asks for a newer picture.
        QVERIFY(StreamSnapshot::due(9001));
        QVERIFY(!StreamSnapshot::due(9002));
        QVERIFY(!StreamSnapshot::takeRequest());
        StreamSnapshot::request();
        QVERIFY(StreamSnapshot::takeRequest());
        QVERIFY(!StreamSnapshot::takeRequest());

        QImage edge(96, 54, QImage::Format_RGB32);
        edge.fill(Qt::black);
        for (int y = 0; y < edge.height(); ++y)
            for (int x = edge.width() / 2; x < edge.width(); ++x) edge.setPixel(x, y, qRgb(255, 255, 255));
        StreamSnapshot::store(edge);
        const QImage blurred = StreamSnapshot::take();
        QCOMPARE(blurred.size(), edge.size());
        const int middle = qRed(blurred.pixel(edge.width() / 2, 20));
        QVERIFY(middle > 40 && middle < 215); // The hard edge is softened.
        QCOMPARE(qRed(blurred.pixel(0, 20)), 0);
        QCOMPARE(qRed(blurred.pixel(edge.width() - 1, 20)), 255);
        QVERIFY(StreamSnapshot::take().isNull()); // A picture is used once.
        StreamSnapshot::store(QImage());
        QVERIFY(StreamSnapshot::take().isNull());
    }

    void hiddenTimeDoesNotSettleARecalledWindow() {
        ResizeSettler settle;
        QVERIFY(!settle.update({2420, 1200}, 1, 0, false));
        settle.reset(); // Switch to another connected desktop.
        QVERIFY(!settle.update({2420, 1200}, 1, 5000, false));
        QVERIFY(!settle.update({2436, 1200}, 1, 5050, false));
        QVERIFY(!settle.update({2436, 1200}, 1, 5549, false));
        QVERIFY(settle.update({2436, 1200}, 1, 5550, false));
        settle.reset(); // Another fast hide/show must start a fresh interval.
        QVERIFY(!settle.update({2436, 1200}, 1, 6000, false));
    }

    void defaultsAndExplicitInputChoicesPersist() {
        QTemporaryDir directory;
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, directory.path());
        QCoreApplication::setOrganizationName("DeskPortTest");
        QCoreApplication::setApplicationName("DesktopState");
        QSettings legacy;
        legacy.setValue("defaultver", 2);
        legacy.setValue("capturesyskeys", StreamingPreferences::CSK_OFF);
        legacy.setValue("sharedClipboard", false);
        auto prefs = StreamingPreferences::get();
        QVERIFY(prefs->sharedClipboard);
        QCOMPARE(prefs->captureSysKeysMode, StreamingPreferences::CSK_ALWAYS);
        QCOMPARE(QSettings().value("defaultver").toInt(), 3);
        QVERIFY(QSettings().value("sharedClipboard").toBool());
        QCOMPARE(QSettings().value("capturesyskeys").toInt(), int(StreamingPreferences::CSK_ALWAYS));
        QVERIFY(prefs->playAudioOnHost);
        prefs->playAudioOnHost = false;
        prefs->save(); prefs->reload();
        QVERIFY(!prefs->playAudioOnHost);
        QVERIFY(prefs->absoluteMouseMode);
        QVERIFY(prefs->showLocalCursor);
        QCOMPARE(prefs->captureSysKeysMode, StreamingPreferences::CSK_ALWAYS);
        prefs->captureSysKeysMode = StreamingPreferences::CSK_OFF;
        prefs->showLocalCursor = false;
        prefs->save(); prefs->reload();
        QCOMPARE(prefs->captureSysKeysMode, StreamingPreferences::CSK_OFF);
        QVERIFY(!prefs->showLocalCursor);
        prefs->captureSysKeysMode = StreamingPreferences::CSK_ALWAYS;
        prefs->showLocalCursor = true;
        prefs->save(); prefs->reload();
        QCOMPARE(prefs->captureSysKeysMode, StreamingPreferences::CSK_ALWAYS);
        QVERIFY(prefs->showLocalCursor);
    }
    void deviceProfilesAndSnapshotsAreIsolated() {
        QTemporaryDir directory;
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, directory.path());
        QSettings().clear();
        auto defaults = StreamingPreferences::get(); defaults->reload();
        defaults->width = 1920; defaults->language = StreamingPreferences::LANG_EN;
        defaults->uiAccent = 3; defaults->showTraffic = true; defaults->uiTheme = 2;
        defaults->save();
        QScopedPointer<StreamingPreferences> a(defaults->forDevice("device-a"));
        QScopedPointer<StreamingPreferences> b(defaults->forDevice("device-b"));
        QCOMPARE(a->displayPolicy, 0); QCOMPARE(b->displayPolicy, 0);
        a->displayPolicy = 2; a->save(); a->reload(); b->reload();
        QCOMPARE(a->displayPolicy, 2); QCOMPARE(b->displayPolicy, 0);
        QScopedPointer<StreamingPreferences> snapshot(a->snapshot("device-a", nullptr));
        QCOMPARE(snapshot->displayPolicy, 2);
        a->displayPolicy = 99; a->save(); a->reload(); QCOMPARE(a->displayPolicy, 0);
        QCOMPARE(a->width, 1920); QCOMPARE(b->width, 1920);
        a->width = 2560; a->remoteAudio = false; a->remoteInput = false;
        a->captureSysKeysMode = StreamingPreferences::CSK_OFF;
        a->language = StreamingPreferences::LANG_ZH_CN;
        a->uiAccent = 1; a->showTraffic = false; a->uiTheme = 1; a->save();
        b->reload(); QCOMPARE(b->width, 1920); QVERIFY(b->remoteAudio); QVERIFY(b->remoteInput);
        defaults->reload(); QCOMPARE(defaults->width, 1920);
        QCOMPARE(defaults->language, StreamingPreferences::LANG_EN);
        QCOMPARE(defaults->uiAccent, 3); QVERIFY(defaults->showTraffic); QCOMPARE(defaults->uiTheme, 2);
        QScopedPointer<StreamingPreferences> active(defaults->snapshot("DEVICE-A", nullptr));
        QCOMPARE(active->width, 2560); QVERIFY(!active->remoteAudio); QVERIFY(!active->remoteInput);
        QCOMPARE(active->captureSysKeysMode, StreamingPreferences::CSK_OFF);
        a->width = 3840; a->remoteAudio = true; a->save();
        QCOMPARE(active->width, 2560); QVERIFY(!active->remoteAudio);
        QScopedPointer<StreamingPreferences> resized(active->snapshot("device-a", nullptr));
        QCOMPARE(resized->width, 2560); QVERIFY(!resized->remoteAudio);
        QScopedPointer<StreamingPreferences> reconnected(defaults->snapshot("device-a", nullptr));
        QCOMPARE(reconnected->width, 3840); QVERIFY(reconnected->remoteAudio);
        QCOMPARE(reconnected->language, StreamingPreferences::LANG_EN);
        defaults->width = 1280; defaults->save(); a->reload();
        QCOMPARE(a->width, 3840);
        defaults->width = 1600; // CLI overrides are intentionally not persisted.
        QScopedPointer<StreamingPreferences> cli(defaults->snapshot("device-a", nullptr, true));
        QCOMPARE(cli->width, 1600);
        defaults->reload();
    }

    void savedWorkspaceIsHostAndDisplaySpecific() {
        QTemporaryDir dir;
        const auto path = dir.path() + "/window.ini";
        const DeskPortDisplay::SessionWindowState state {QRect(50, 70, 1536, 864), QSize(1536, 864), 1, true, false};
        {
            QSettings settings(path, QSettings::IniFormat);
            DeskPortDisplay::writeSessionWindow(settings, "host-a", "outputs-150", 0, state);
            settings.sync();
        }
        QSettings settings(path, QSettings::IniFormat);
        auto restored = DeskPortDisplay::readSessionWindow(settings, "host-a", "outputs-150", 0);
        QVERIFY(restored.valid()); QCOMPARE(restored.geometry, state.geometry);
        QCOMPARE(restored.streamSize, state.streamSize); QVERIFY(restored.maximized);
        QVERIFY(!DeskPortDisplay::readSessionWindow(settings, "host-b", "outputs-150", 0).valid());
        QVERIFY(!DeskPortDisplay::readSessionWindow(settings, "host-a", "outputs-200", 0).valid());
        QVERIFY(!DeskPortDisplay::readSessionWindow(settings, "host-a", "outputs-150", 1).valid());
        auto invalid = state; invalid.streamSize = QSize(999999, 864);
        DeskPortDisplay::writeSessionWindow(settings, "host-a", "outputs-150", 0, invalid);
        QCOMPARE(DeskPortDisplay::readSessionWindow(settings, "host-a", "outputs-150", 0).streamSize, state.streamSize);
        settings.setValue(DeskPortDisplay::sessionWindowKey("host-a") + "/scale", 2);
        QCOMPARE(DeskPortDisplay::readSessionWindow(settings, "host-a", "outputs-150", 0).scale, 2);
        settings.setValue(DeskPortDisplay::sessionWindowKey("host-a") + "/scale", 3);
        QVERIFY(!DeskPortDisplay::readSessionWindow(settings, "host-a", "outputs-150", 0).valid());
        // Records from the 1x workspace policy no longer match the stream.
        settings.setValue(DeskPortDisplay::sessionWindowKey("host-a") + "/scale", 1);
        settings.setValue(DeskPortDisplay::sessionWindowKey("host-a") + "/version", 1);
        QVERIFY(!DeskPortDisplay::readSessionWindow(settings, "host-a", "outputs-150", 0).valid());
    }

};
QTEST_GUILESS_MAIN(DesktopState)
#include "desktop-state.moc"
