#include "gui/sessioncanvas.h"
#include "gui/canvaspointer.h"
#include "streaming/canvasbridge.h"
#include <QGuiApplication>
#include <QCursor>
#include <QInputMethodEvent>
#include <QInputMethodQueryEvent>
#include <QQuickWindow>
#include <QTouchEvent>
#include <QTabletEvent>
#include <QPointingDevice>
#include <cmath>
#include <QtGui/private/qeventpoint_p.h>
#include <QSignalSpy>
#include <QTest>
#include <SDL.h>
#include <initializer_list>

// Exercise the production Qt item and event routing without a renderer, host,
// user settings, compositor shortcut registration or native input injection.
struct SessionPresentation::Impl {};
SessionPresentation::SessionPresentation(QObject* p) : QObject(p) {}
SessionPresentation::~SessionPresentation() = default;
bool SessionPresentation::ready() const { return property("readyForTest").toBool(); }
bool SessionPresentation::active() const { return false; }
bool SessionPresentation::hasFrames() const { return property("framesForTest").toBool(); }
QString SessionPresentation::backdrop() const { return {}; }
QImage SessionPresentation::backdropImage() const { return {}; }
void SessionPresentation::attach(QWindow*) {}
void SessionPresentation::detach() {}
void SessionPresentation::resized(bool) {}
void SessionPresentation::setLowLatency(bool) {}
void SessionPresentation::preedit(const QString&) {}
static int pointerMoveReleases = 0;
static bool pointerEnabled = false;
static QRect pointerConfined;
class TestCanvasPointer final : public CanvasPointer {
public:
    using CanvasPointer::CanvasPointer;
    void update(QWindow*, bool enabled) override { pointerEnabled = enabled; }
    void confine(QWindow*, const QRect& region, bool enabled) override { pointerConfined = enabled ? region : QRect(); }
    void releaseForWindowMove() override { ++pointerMoveReleases; pointerEnabled = false; }
};
std::unique_ptr<CanvasPointer> createCanvasPointer(CanvasPointer::Motion motion) {
    return std::make_unique<TestCanvasPointer>(std::move(motion));
}

class CanvasFocusTest : public QObject {
    Q_OBJECT
private slots:
#ifdef Q_OS_LINUX
    void transitionCoverWaitsForTheFirstSubmittedFrame() {
        QQuickWindow window;
        SessionPresentation presentation;
        SessionCanvas canvas(window.contentItem());
        canvas.setProperty("transitionLabel", "Connecting to desktop…");
        canvas.setProperty("transitionCancelLabel", "Cancel connection");
        canvas.setSize({640, 480}); canvas.setPresentation(&presentation);
        window.show(); window.requestActivate(); canvas.forceActiveFocus();
        auto surface = window.findChild<QWindow*>("canvasVideoSurface");
        auto cover = window.findChild<QWindow*>("canvasTransitionCover");
        QVERIFY(surface); QVERIFY(cover);
        QVERIFY(cover->flags().testFlag(Qt::WindowDoesNotAcceptFocus));
        presentation.setProperty("framesForTest", true);
        QVERIFY(QMetaObject::invokeMethod(&presentation, "activeChanged"));
        QTRY_VERIFY(cover->isVisible());
        QTRY_VERIFY(surface->isVisible());
        QCOMPARE(cover->geometry(), surface->geometry());
        canvas.setSize({500, 360});
        QTRY_COMPARE(cover->size(), QSize(500, 360));
        QCOMPARE(cover->geometry(), surface->geometry());
        QSignalSpy cancel(&canvas, &SessionCanvas::transitionCancelRequested);
        QTest::mouseClick(cover, Qt::LeftButton, Qt::NoModifier, QPoint(250, 220));
        QCOMPARE(cancel.size(), 1);
        QTest::keyClick(&window, Qt::Key_Escape);
        QCOMPARE(cancel.size(), 2);
        canvas.setSize({0, 0});
        QTRY_VERIFY(!surface->isVisible() && !cover->isVisible());
        canvas.setSize({500, 360});
        QTRY_VERIFY(surface->isVisible() && cover->isVisible());
        canvas.setVisible(false);
        QTRY_VERIFY(!surface->isVisible() && !cover->isVisible());
        canvas.setVisible(true);
        QTRY_VERIFY(surface->isVisible() && cover->isVisible());
        // The cover remains until the new decoder reports its first submission.
        presentation.setProperty("readyForTest", true);
        QVERIFY(QMetaObject::invokeMethod(&presentation, "readyChanged"));
        QTRY_VERIFY(!cover->isVisible());
        QVERIFY(surface->isVisible());
        // Waiting hides both native children, exposing the QML loading page.
        presentation.setProperty("readyForTest", false);
        canvas.setProperty("transitionWaiting", true);
        QVERIFY(QMetaObject::invokeMethod(&presentation, "readyChanged"));
        QTRY_VERIFY(!surface->isVisible() && !cover->isVisible());
        canvas.setProperty("transitionWaiting", false);
        QTRY_VERIFY(surface->isVisible() && cover->isVisible());
        canvas.setPresentation(nullptr);
        QTRY_VERIFY(!surface->isVisible() && !cover->isVisible());
    }
#endif
    void zeroSizeAndWaitingReleaseWorkerInput() {
        SDL_SetMainReady();
        QVERIFY(SDL_InitSubSystem(SDL_INIT_VIDEO) == 0);
        SDL_Window* proxy = SDL_CreateWindow("canvas input fixture", 0, 0, 640, 480, SDL_WINDOW_HIDDEN);
        QVERIFY(proxy);
        QQuickWindow window;
        SessionPresentation presentation;
        presentation.setProperty("readyForTest", true);
        SessionCanvas canvas(window.contentItem());
        canvas.setSize({640, 480}); canvas.setPresentation(&presentation);
        QSignalSpy viewport(&canvas, &SessionCanvas::viewportChanged);
        QObject::connect(&canvas, &SessionCanvas::viewportChanged, &canvas, [](const QJsonObject& value) { CanvasBridge::state(value); });
        window.show(); window.requestActivate(); canvas.forceActiveFocus();
        QTRY_VERIFY(window.isActive() && canvas.hasActiveFocus());
        QTRY_VERIFY(!viewport.isEmpty() && viewport.last()[0].toJsonObject()["focused"].toBool());
        CanvasBridge::configure(viewport.last()[0].toJsonObject());
        CanvasBridge::requested(true); CanvasBridge::inputEnabled(true); CanvasBridge::registerWindow(proxy);
        SDL_Event event; while (SDL_PollEvent(&event)) {}
        auto surface = window.findChild<QWindow*>("canvasVideoSurface"); QVERIFY(surface);
        QMouseEvent down(QEvent::MouseButtonPress, QPointF(50, 50), QPointF(50, 50),
                         Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
        QCoreApplication::sendEvent(surface, &down);
        QCOMPARE(viewport.last()[0].toJsonObject()["buttons"].toInt(), 1);
        canvas.setProperty("transitionWaiting", true);
        QVERIFY(!viewport.last()[0].toJsonObject()["focused"].toBool());
        QCOMPARE(viewport.last()[0].toJsonObject()["buttons"].toInt(), 0);
        CanvasBridge::synchronize(proxy);
        bool focusLost = false;
        while (SDL_PollEvent(&event)) if (event.type == SDL_WINDOWEVENT && event.window.event == SDL_WINDOWEVENT_FOCUS_LOST) focusLost = true;
        QVERIFY(focusLost);
        canvas.setProperty("transitionWaiting", false);
        QTRY_VERIFY(viewport.last()[0].toJsonObject()["focused"].toBool());
        QCOMPARE(viewport.last()[0].toJsonObject()["buttons"].toInt(), 0);
        canvas.setSize({0, 0});
        QTRY_VERIFY(!viewport.last()[0].toJsonObject()["visible"].toBool());
        QCOMPARE(viewport.last()[0].toJsonObject()["width"].toInt(), 640);
        QCOMPARE(viewport.last()[0].toJsonObject()["height"].toInt(), 480);
        CanvasBridge::synchronize(proxy);
        QVERIFY(!(CanvasBridge::flags(proxy) & SDL_WINDOW_INPUT_FOCUS));
        focusLost = false;
        while (SDL_PollEvent(&event)) if (event.type == SDL_WINDOWEVENT && event.window.event == SDL_WINDOWEVENT_FOCUS_LOST) focusLost = true;
        QVERIFY(focusLost);
        CanvasBridge::requested(false); SDL_DestroyWindow(proxy); SDL_QuitSubSystem(SDL_INIT_VIDEO);
    }
    void touchAndAbsolutePointerRouteThroughCanvas() {
        QQuickWindow window;
        SessionPresentation presentation;
        presentation.setProperty("readyForTest", true);
        SessionCanvas canvas(window.contentItem());
        canvas.setSize({640, 480}); canvas.setPresentation(&presentation);
        window.show(); window.requestActivate(); canvas.forceActiveFocus();
        QTRY_VERIFY(window.isActive() && canvas.hasActiveFocus());
        auto surface = window.findChild<QWindow*>();
        QVERIFY(surface);
        QSignalSpy input(&canvas, &SessionCanvas::input);
        QPointingDevice touchscreen("fixture", 1, QInputDevice::DeviceType::TouchScreen,
            QPointingDevice::PointerType::Finger, QInputDevice::Capability::Position, 5, 0);
        // The public QEventPoint constructor sets scene/global coordinates but
        // leaves the receiver-local position at zero. Platform delivery fills it.
        // Wayland touchscreens lack Area and Pressure capabilities while QtWayland
        // fills a synthetic 8x8 pixel area; SessionCanvas must omit synthetic area
        // and default active contact pressure to 1.0 instead of 0.0.
        auto point = QMutableEventPoint::withTimeStamp(1, 7, QEventPoint::State::Pressed,
                                                       QPointF(160, 240), QPointF(160, 240), QPointF(160, 240));
        QMutableEventPoint::setEllipseDiameters(point, QSizeF(8, 8));
        QTouchEvent down(QEvent::TouchBegin, &touchscreen, Qt::NoModifier, {point});
        QCoreApplication::sendEvent(surface, &down);
        QVERIFY(down.isAccepted());
        QCOMPARE(input.size(), 1);
        auto touch = input.first().first().toJsonObject();
        QCOMPARE(touch.value("type").toString(), QStringLiteral("touch"));
        QCOMPARE(touch.value("phase").toString(), QStringLiteral("down"));
        QCOMPARE(touch.value("id").toInt(), 0);
        QCOMPARE(touch.value("x").toDouble(), 0.25);
        QCOMPARE(touch.value("y").toDouble(), 0.5);
        QCOMPARE(touch.value("pressure").toDouble(), 1.0);
        QVERIFY(!touch.contains("major"));
        QVERIFY(!touch.contains("minor"));
        // Ever-increasing platform IDs map to small stable slots.
        auto second = QMutableEventPoint::withTimeStamp(2, 700000, QEventPoint::State::Pressed,
                                                        QPointF(320, 240), QPointF(320, 240), QPointF(320, 240));
        auto held = QMutableEventPoint::withTimeStamp(2, 7, QEventPoint::State::Stationary,
                                                      QPointF(160, 240), QPointF(160, 240), QPointF(160, 240));
        QTouchEvent another(QEvent::TouchUpdate, &touchscreen, Qt::NoModifier, {held, second});
        QCoreApplication::sendEvent(surface, &another);
        QCOMPARE(input.size(), 2);
        QCOMPARE(input.last().first().toJsonObject().value("id").toInt(), 1);
        // TouchEnd releases any orphaned active contacts omitted from the final event.
        auto secondUp = QMutableEventPoint::withTimeStamp(3, 700000, QEventPoint::State::Released,
                                                          QPointF(320, 240), QPointF(320, 240), QPointF(320, 240));
        QTouchEvent endOrphan(QEvent::TouchEnd, &touchscreen, Qt::NoModifier, {secondUp});
        QCoreApplication::sendEvent(surface, &endOrphan);
        QCOMPARE(input.size(), 4);
        QCOMPARE(input[2].first().toJsonObject().value("phase").toString(), QStringLiteral("up"));
        QCOMPARE(input[2].first().toJsonObject().value("id").toInt(), 1);
        QCOMPARE(input[2].first().toJsonObject().value("pressure").toDouble(), 0.0);
        QCOMPARE(input[3].first().toJsonObject().value("phase").toString(), QStringLiteral("up"));
        QCOMPARE(input[3].first().toJsonObject().value("id").toInt(), 0);
        QCOMPARE(input[3].first().toJsonObject().value("pressure").toDouble(), 0.0);
        // A fresh TouchBegin with stale contacts cancels them before starting anew.
        auto staleDown = QMutableEventPoint::withTimeStamp(4, 11, QEventPoint::State::Pressed,
                                                           QPointF(160, 240), QPointF(160, 240), QPointF(160, 240));
        QTouchEvent firstSeq(QEvent::TouchBegin, &touchscreen, Qt::NoModifier, {staleDown});
        QCoreApplication::sendEvent(surface, &firstSeq);
        const int beforeReset = input.size();
        auto freshDown = QMutableEventPoint::withTimeStamp(5, 12, QEventPoint::State::Pressed,
                                                           QPointF(240, 240), QPointF(240, 240), QPointF(240, 240));
        QTouchEvent secondSeq(QEvent::TouchBegin, &touchscreen, Qt::NoModifier, {freshDown});
        QCoreApplication::sendEvent(surface, &secondSeq);
        QCOMPARE(input.size(), beforeReset + 2);
        QCOMPARE(input[beforeReset].first().toJsonObject().value("type").toString(), QStringLiteral("touch-cancel"));
        QCOMPARE(input[beforeReset + 1].first().toJsonObject().value("phase").toString(), QStringLiteral("down"));
        QCOMPARE(input[beforeReset + 1].first().toJsonObject().value("id").toInt(), 0);
        QTouchEvent cancel(QEvent::TouchCancel, &touchscreen);
        QCoreApplication::sendEvent(surface, &cancel);
        QCOMPARE(input.last().first().toJsonObject().value("type").toString(), QStringLiteral("touch-cancel"));
        // A contact that starts before the canvas is focused is held until the
        // focused viewport has been published, rather than losing its down.
        presentation.setProperty("readyForTest", false);
        QTest::qWait(35);
        input.clear();
        auto early = QMutableEventPoint::withTimeStamp(3, 9, QEventPoint::State::Pressed,
                                                       QPointF(160, 240), QPointF(160, 240), QPointF(160, 240));
        QTouchEvent earlyDown(QEvent::TouchBegin, &touchscreen, Qt::NoModifier, {early});
        QCoreApplication::sendEvent(surface, &earlyDown);
        QCOMPARE(input.size(), 0);
        presentation.setProperty("readyForTest", true);
        QTRY_COMPARE(input.size(), 1);
        QCOMPARE(input.first().first().toJsonObject().value("phase").toString(), QStringLiteral("down"));
        QTouchEvent earlyCancel(QEvent::TouchCancel, &touchscreen);
        QCoreApplication::sendEvent(surface, &earlyCancel);
        // OS/Qt-synthesized mouse events from touchscreens must not double-fire alongside touch.
        input.clear();
        QMouseEvent synthDown(QEvent::MouseButtonPress, QPointF(100, 120), QPointF(100, 120), QPointF(100, 120),
                              Qt::LeftButton, Qt::LeftButton, Qt::NoModifier, Qt::MouseEventSynthesizedBySystem);
        QMouseEvent synthUp(QEvent::MouseButtonRelease, QPointF(100, 120), QPointF(100, 120), QPointF(100, 120),
                            Qt::LeftButton, Qt::NoButton, Qt::NoModifier, Qt::MouseEventSynthesizedByQt);
        QCoreApplication::sendEvent(surface, &synthDown);
        QCoreApplication::sendEvent(surface, &synthUp);
        QCOMPARE(input.size(), 0);
        // Contact geometry (ellipse/rotation) and 3+ simultaneous contacts route intact.
        QPointingDevice richTouch("rich-touch", 2, QInputDevice::DeviceType::TouchScreen,
            QPointingDevice::PointerType::Finger,
            QInputDevice::Capability::Position | QInputDevice::Capability::Area | QInputDevice::Capability::Rotation,
            10, 0);
        auto p0 = QMutableEventPoint::withTimeStamp(10, 100, QEventPoint::State::Pressed,
                                                    QPointF(160, 240), QPointF(160, 240), QPointF(160, 240));
        QMutableEventPoint::setEllipseDiameters(p0, QSizeF(32, 12));
        QMutableEventPoint::setRotation(p0, -45.0);
        auto p1 = QMutableEventPoint::withTimeStamp(10, 101, QEventPoint::State::Pressed,
                                                    QPointF(240, 240), QPointF(240, 240), QPointF(240, 240));
        auto p2 = QMutableEventPoint::withTimeStamp(10, 102, QEventPoint::State::Pressed,
                                                    QPointF(320, 240), QPointF(320, 240), QPointF(320, 240));
        QTouchEvent multiDown(QEvent::TouchBegin, &richTouch, Qt::NoModifier, {p0, p1, p2});
        QCoreApplication::sendEvent(surface, &multiDown);
        QCOMPARE(input.size(), 3);
        const auto rich = input.first().first().toJsonObject();
        QCOMPARE(rich.value("major").toDouble(), 32.0 / 640.0);
        QCOMPARE(rich.value("minor").toDouble(), 12.0 / 480.0);
        QCOMPARE(rich.value("rotation").toInt(), 315);
        QCOMPARE(input.last().first().toJsonObject().value("id").toInt(), 2);
        QTouchEvent richCancel(QEvent::TouchCancel, &richTouch);
        QCoreApplication::sendEvent(surface, &richCancel);
        // Native stylus/pen events forward hover, pressure, tilt/rotation, barrel buttons, eraser, and leave.
        input.clear();
        QPointingDevice stylus("stylus", 3, QInputDevice::DeviceType::Stylus,
            QPointingDevice::PointerType::Pen,
            QInputDevice::Capability::Position | QInputDevice::Capability::Pressure |
            QInputDevice::Capability::XTilt | QInputDevice::Capability::YTilt, 1, 3);
        QTabletEvent penHover(QEvent::TabletMove, &stylus, QPointF(320, 120), QPointF(320, 120),
                              0.0, 30.0, 20.0, 0.0, 0.0, 0.0, Qt::NoModifier, Qt::NoButton, Qt::NoButton);
        QCoreApplication::sendEvent(surface, &penHover);
        QVERIFY(penHover.isAccepted());
        QCOMPARE(input.size(), 1);
        const auto hoverObj = input.last().first().toJsonObject();
        QCOMPARE(hoverObj.value("type").toString(), QStringLiteral("pen"));
        QCOMPARE(hoverObj.value("phase").toString(), QStringLiteral("hover"));
        QCOMPARE(hoverObj.value("tool").toString(), QStringLiteral("pen"));
        QCOMPARE(hoverObj.value("x").toDouble(), 0.5);
        QCOMPARE(hoverObj.value("y").toDouble(), 0.25);
        // Verify Sunshine inverse tilt reconstruction matches (xTilt=30, yTilt=20).
        {
            constexpr double kPi = 3.14159265358979323846;
            const double rotRad = hoverObj.value("rotation").toInt() * kPi / 180.0;
            const double tiltRad = hoverObj.value("tilt").toInt() * kPi / 180.0;
            const double r = std::sin(tiltRad), z = std::cos(tiltRad);
            const double reconX = std::atan2(std::sin(-rotRad) * r, z) * 180.0 / kPi;
            const double reconY = std::atan2(std::cos(-rotRad) * r, z) * 180.0 / kPi;
            QVERIFY(std::fabs(reconX - 30.0) < 1.5);
            QVERIFY(std::fabs(reconY - 20.0) < 1.5);
        }
        QTabletEvent penDown(QEvent::TabletPress, &stylus, QPointF(320, 120), QPointF(320, 120),
                             0.75, 0.0, 0.0, 0.0, 0.0, 0.0, Qt::NoModifier, Qt::LeftButton, Qt::LeftButton | Qt::RightButton);
        QCoreApplication::sendEvent(surface, &penDown);
        const auto downObj = input.last().first().toJsonObject();
        QCOMPARE(downObj.value("phase").toString(), QStringLiteral("down"));
        QCOMPARE(downObj.value("buttons").toInt(), 1);
        QCOMPARE(downObj.value("pressure").toDouble(), 0.75);
        QTabletEvent penUp(QEvent::TabletRelease, &stylus, QPointF(320, 120), QPointF(320, 120),
                           0.0, 0.0, 0.0, 0.0, 0.0, 0.0, Qt::NoModifier, Qt::LeftButton, Qt::NoButton);
        QCoreApplication::sendEvent(surface, &penUp);
        QCOMPARE(input.last().first().toJsonObject().value("phase").toString(), QStringLiteral("up"));
        QTabletEvent penLeave(QEvent::TabletLeaveProximity, &stylus, QPointF(320, 120), QPointF(320, 120),
                              0.0, 0.0, 0.0, 0.0, 0.0, 0.0, Qt::NoModifier, Qt::NoButton, Qt::NoButton);
        QCoreApplication::sendEvent(surface, &penLeave);
        QCOMPARE(input.last().first().toJsonObject().value("phase").toString(), QStringLiteral("hover-leave"));
        canvas.setProperty("pointerRegion", QJsonObject{{"x", 20}, {"y", 30}, {"width", 400}, {"height", 300}});
        QCOMPARE(pointerConfined, QRect(20, 30, 400, 300));
        canvas.setProperty("pointerRegion", QJsonObject{});
    }
    void localWindowMoveReleasesFocusAndSuppressesInput() {
        QQuickWindow window;
        SessionPresentation presentation;
        presentation.setProperty("readyForTest", true);
        SessionCanvas canvas(window.contentItem());
        canvas.setSize({640, 480});
        canvas.setPresentation(&presentation);
        canvas.setProperty("relativePointer", true);
        canvas.setProperty("textInputEnabled", true);
        window.show(); window.requestActivate(); canvas.forceActiveFocus();
        QTRY_VERIFY(window.isActive() && canvas.hasActiveFocus());
        auto surface = window.findChild<QWindow*>();
        QVERIFY(surface);
        QSignalSpy viewport(&canvas, &SessionCanvas::viewportChanged);
        QSignalSpy input(&canvas, &SessionCanvas::input);
        QMouseEvent down(QEvent::MouseButtonPress, QPointF(30, 40), QPointF(30, 40),
                         Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
        QCoreApplication::sendEvent(&canvas, &down);
        QVERIFY(!viewport.isEmpty());
        QCOMPARE(viewport.last()[0].toJsonObject()["buttons"].toInt(), int(SDL_BUTTON_LMASK));
        QVERIFY(pointerEnabled);
        const int releases = pointerMoveReleases;
        window.setProperty("deskportLocalWindowDrag", true);
        // This boundary is synchronous even when AppKit's nested event loop
        // does not run a Qt timer or consumes the modifier key releases.
        QCOMPARE(pointerMoveReleases, releases + 1);
        QVERIFY(!pointerEnabled);
        QVERIFY(!viewport.last()[0].toJsonObject()["focused"].toBool());
        QCOMPARE(viewport.last()[0].toJsonObject()["buttons"].toInt(), 0);
        window.setProperty("deskportLocalWindowCursor", int(Qt::SizeBDiagCursor));
        QCOMPARE(surface->cursor().shape(), Qt::SizeBDiagCursor);
        QTest::qWait(35); // The regular canvas refresh must preserve the local resize cursor.
        QCOMPARE(surface->cursor().shape(), Qt::SizeBDiagCursor);
        input.clear();
        for (QObject* target : {static_cast<QObject*>(&canvas), static_cast<QObject*>(surface)}) {
            QKeyEvent key(QEvent::KeyPress, Qt::Key_A, Qt::NoModifier, "a");
            QMouseEvent motion(QEvent::MouseMove, QPointF(50, 60), QPointF(50, 60),
                               Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
            QMouseEvent up(QEvent::MouseButtonRelease, QPointF(50, 60), QPointF(50, 60),
                           Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
            QWheelEvent wheel(QPointF(50, 60), QPointF(50, 60), QPoint(), QPoint(0, 120),
                              Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
            QInputMethodEvent text;
            text.setCommitString("local gesture");
            for (QEvent* event : std::initializer_list<QEvent*>{&key, &motion, &up, &wheel, &text})
                QCoreApplication::sendEvent(target, event);
        }
        QCOMPARE(input.size(), 0);
        QInputMethodQueryEvent query(Qt::ImEnabled);
        QCoreApplication::sendEvent(surface, &query);
        QVERIFY(!query.value(Qt::ImEnabled).toBool());
        window.setProperty("deskportLocalWindowDrag", false);
        QCOMPARE(surface->cursor().shape(), Qt::ArrowCursor);
        QVERIFY(viewport.last()[0].toJsonObject()["focused"].toBool());
        QCOMPARE(viewport.last()[0].toJsonObject()["buttons"].toInt(), 0);
        QVERIFY(pointerEnabled);
        QKeyEvent normal(QEvent::KeyPress, Qt::Key_A, Qt::NoModifier, "a");
        QCoreApplication::sendEvent(&canvas, &normal);
        QCOMPARE(input.size(), 2); // Physical key plus local text commit.
    }
    void remoteModeDisablesImeOnBothFocusPaths() {
        QQuickWindow window;
        SessionCanvas canvas(window.contentItem());
        canvas.setSize({640, 480});
        window.show(); window.requestActivate(); canvas.forceActiveFocus();
        QTRY_VERIFY(canvas.hasActiveFocus());
        QCOMPARE(window.activeFocusItem(), &canvas);
        auto surface = window.findChild<QWindow*>();
        QVERIFY(surface);
        for (bool enabled : {false, true, false, true, false}) {
            QVERIFY(canvas.setProperty("textInputEnabled", enabled));
            QCOMPARE(bool(canvas.flags() & QQuickItem::ItemAcceptsInputMethod), enabled);
            for (QObject* target : {static_cast<QObject*>(&window), static_cast<QObject*>(surface)}) {
                QInputMethodQueryEvent query(Qt::ImEnabled);
                QCoreApplication::sendEvent(target, &query);
                QCOMPARE(query.value(Qt::ImEnabled).toBool(), enabled);
            }
        }
    }
    void compositionCommitsOnlyInLocalMode() {
        QQuickWindow window;
        SessionCanvas canvas(window.contentItem());
        canvas.setSize({640, 480}); canvas.forceActiveFocus();
        auto surface = window.findChild<QWindow*>();
        QVERIFY(surface);
        QSignalSpy input(&canvas, &SessionCanvas::input);
        for (bool enabled : {false, true, false}) {
            canvas.setProperty("textInputEnabled", enabled);
            for (QObject* target : {static_cast<QObject*>(&canvas), static_cast<QObject*>(surface)}) {
                input.clear();
                QInputMethodEvent commit;
                commit.setCommitString(QString::fromUtf8("測試"));
                QCoreApplication::sendEvent(target, &commit);
                QCOMPARE(input.size(), enabled ? 1 : 0);
                if (enabled) QCOMPARE(input.first().first().toJsonObject().value("text").toString(), QString::fromUtf8("測試"));
            }
        }
    }
    void metaSpaceRemainsAPhysicalChord() {
        QQuickWindow window;
        SessionCanvas canvas(window.contentItem());
        QSignalSpy input(&canvas, &SessionCanvas::input);
#ifdef Q_OS_MACOS
        const auto modifier = Qt::ControlModifier;
#else
        const auto modifier = Qt::MetaModifier;
#endif
        for (bool local : {false, true}) {
            canvas.setProperty("textInputEnabled", local);
            input.clear();
#ifdef Q_OS_MACOS
            QKeyEvent press(QEvent::KeyPress, Qt::Key_Space, modifier, 0, 49, 0, " ");
            QKeyEvent release(QEvent::KeyRelease, Qt::Key_Space, modifier, 0, 49, 0);
#else
            QKeyEvent press(QEvent::KeyPress, Qt::Key_Space, modifier, " ");
            QKeyEvent release(QEvent::KeyRelease, Qt::Key_Space, modifier);
#endif
            QCoreApplication::sendEvent(&canvas, &press);
            QCoreApplication::sendEvent(&canvas, &release);
            QCOMPARE(input.size(), 2);
            for (int i = 0; i < 2; ++i) {
                auto value = input[i][0].toJsonObject();
                QCOMPARE(value.value("type").toString(), QString("key"));
                QCOMPARE(value.value("scan").toInt(), int(SDL_SCANCODE_SPACE));
                QVERIFY(value.value("modifiers").toInt() & KMOD_GUI);
                QCOMPARE(value.value("down").toBool(), i == 0);
            }
        }
    }
    void appLevelTabletProximityLeaveReleasesHoverOnce() {
        QQuickWindow window;
        SessionPresentation presentation;
        presentation.setProperty("readyForTest", true);
        SessionCanvas canvas(window.contentItem());
        canvas.setSize({640, 480});
        canvas.setPresentation(&presentation);
        QSignalSpy viewport(&canvas, &SessionCanvas::viewportChanged);
        window.show(); window.requestActivate(); canvas.forceActiveFocus();
        QTRY_VERIFY(window.isActive() && canvas.hasActiveFocus());
        QTRY_VERIFY(!viewport.isEmpty() && viewport.last()[0].toJsonObject()["focused"].toBool());
        auto surface = window.findChild<QWindow*>("canvasVideoSurface");
        QVERIFY(surface);

        QPointingDevice stylus(
            QStringLiteral("Test Stylus"), 101,
            QInputDevice::DeviceType::Stylus,
            QPointingDevice::PointerType::Pen,
            QInputDevice::Capability::Position | QInputDevice::Capability::Pressure |
            QInputDevice::Capability::XTilt | QInputDevice::Capability::YTilt,
            1, 3);
        QPointingDevice eraser(
            QStringLiteral("Test Eraser"), 102,
            QInputDevice::DeviceType::Stylus,
            QPointingDevice::PointerType::Eraser,
            QInputDevice::Capability::Position | QInputDevice::Capability::Pressure,
            1, 3);
        QSignalSpy input(&canvas, &SessionCanvas::input);

        // App-level leave when pen was never over canvas must emit nothing.
        QTabletEvent idleLeave(QEvent::TabletLeaveProximity, &stylus, QPointF(100, 100), QPointF(100, 100),
                               0.0, 0.0f, 0.0f, 0.0, 0.0, 0.0, Qt::NoModifier, Qt::NoButton, Qt::NoButton);
        QCoreApplication::sendEvent(qApp, &idleLeave);
        QCOMPARE(input.size(), 0);

        // App-level enter updates eraser tool without fabricating hover before surface sees motion.
        QTabletEvent eraserEnter(QEvent::TabletEnterProximity, &eraser, QPointF(120, 120), QPointF(120, 120),
                                 0.0, 0.0f, 0.0f, 0.0, 0.0, 0.0, Qt::NoModifier, Qt::NoButton, Qt::NoButton);
        QCoreApplication::sendEvent(qApp, &eraserEnter);
        QCOMPARE(input.size(), 0);

        // Hover on surface followed by app-level TabletLeaveProximity emits hover-leave once.
        QTabletEvent hover(QEvent::TabletMove, &eraser, QPointF(160, 120), QPointF(160, 120),
                           0.0, 0.0f, 0.0f, 0.0, 0.0, 0.0, Qt::NoModifier, Qt::NoButton, Qt::NoButton);
        QCoreApplication::sendEvent(surface, &hover);
        QCOMPARE(input.size(), 1);
        QCOMPARE(input[0][0].toJsonObject()["phase"].toString(), QStringLiteral("hover"));
        QCOMPARE(input[0][0].toJsonObject()["tool"].toString(), QStringLiteral("eraser"));

        QTabletEvent appLeave(QEvent::TabletLeaveProximity, &eraser, QPointF(160, 120), QPointF(160, 120),
                              0.0, 0.0f, 0.0f, 0.0, 0.0, 0.0, Qt::NoModifier, Qt::NoButton, Qt::NoButton);
        QCoreApplication::sendEvent(qApp, &appLeave);
        QCOMPARE(input.size(), 2);
        QCOMPARE(input[1][0].toJsonObject()["phase"].toString(), QStringLiteral("hover-leave"));
        QCOMPARE(input[1][0].toJsonObject()["tool"].toString(), QStringLiteral("eraser"));

        // Duplicate leave on surface must be a no-op.
        QTabletEvent surfaceLeave(QEvent::TabletLeaveProximity, &eraser, QPointF(160, 120), QPointF(160, 120),
                                  0.0, 0.0f, 0.0f, 0.0, 0.0, 0.0, Qt::NoModifier, Qt::NoButton, Qt::NoButton);
        QCoreApplication::sendEvent(surface, &surfaceLeave);
        QCOMPARE(input.size(), 2);
    }
};
QTEST_MAIN(CanvasFocusTest)
#include "canvas-focus.moc"
