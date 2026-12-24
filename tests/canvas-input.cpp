#include "streaming/canvasbridge.h"
#include "gui/canvaskey.h"
#include "backend/linuxtouchmapper.h"
#include <QCoreApplication>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <vector>

static std::vector<SDL_Event> events(bool dropWake = true) {
    std::vector<SDL_Event> result; SDL_Event event;
    while (SDL_PeepEvents(&event, 1, SDL_GETEVENT, SDL_FIRSTEVENT, SDL_LASTEVENT) > 0) {
        if (dropWake && CanvasBridge::isWakeEvent(event)) continue;
        // sdl2-compat synthesizes SDL_MULTIGESTURE alongside multi-finger motion.
        if (event.type == SDL_MULTIGESTURE) continue;
        CanvasBridge::decodeTextEvent(event);
        CanvasBridge::decodeWheelEvent(event);
        result.push_back(event);
    }
    return result;
}
int main(int argc, char** argv) {
    QCoreApplication app(argc, argv);
    SDL_Event unrelated{}; unrelated.type = SDL_USEREVENT; unrelated.user.code = 106;
    assert(!CanvasBridge::decodeTextEvent(unrelated) && unrelated.user.code == 106);
    assert(!CanvasBridge::decodeWheelEvent(unrelated) && unrelated.user.code == 106);
    assert(CanvasKey::windows(0x1e) == SDL_SCANCODE_A);
    assert(CanvasKey::windows(0x11d) == SDL_SCANCODE_RCTRL);
    assert(CanvasKey::windows(0x11c) == SDL_SCANCODE_KP_ENTER);
    assert(CanvasKey::windows(0x14b) == SDL_SCANCODE_LEFT);
    assert(CanvasKey::evdev(30) == SDL_SCANCODE_A);
    assert(CanvasKey::evdev(100) == SDL_SCANCODE_RALT);
    assert(CanvasKey::evdev(105) == SDL_SCANCODE_LEFT);
    assert(CanvasKey::evdev(194) == SDL_SCANCODE_F24);
    assert(CanvasKey::mac(0) == SDL_SCANCODE_A);
    assert(CanvasKey::mac(12) == SDL_SCANCODE_Q);
    assert(CanvasKey::mac(62) == SDL_SCANCODE_RCTRL);
    assert(CanvasKey::mac(76) == SDL_SCANCODE_KP_ENTER);
    SDL_SetMainReady(); SDL_setenv("SDL_VIDEODRIVER", "dummy", 1);
    assert(SDL_Init(SDL_INIT_VIDEO) == 0);
#ifdef Q_OS_MACOS
    QKeyEvent command(QEvent::KeyPress, Qt::Key_Control, Qt::ControlModifier);
    assert(CanvasKey::physical(command, SDLK_LGUI) == SDL_SCANCODE_LGUI);
    QKeyEvent rightCommand(QEvent::KeyPress, Qt::Key_Control, Qt::ControlModifier, 0, 54, 0);
    assert(CanvasKey::physical(rightCommand, SDLK_LGUI) == SDL_SCANCODE_RGUI);
    QKeyEvent physicalA(QEvent::KeyPress, Qt::Key_A, Qt::NoModifier, 0, 0, 0);
    assert(CanvasKey::physical(physicalA, SDLK_a) == SDL_SCANCODE_A);
#endif
    auto window = SDL_CreateWindow("isolated input fixture", 0, 0, 800, 600, SDL_WINDOW_HIDDEN);
    assert(window);
    QJsonObject state{{"width",800},{"height",600},{"scale",1},{"visible",true},{"focused",true},{"hovered",true}};
    CanvasBridge::configure(state); CanvasBridge::requested(true); CanvasBridge::registerWindow(window);
    CanvasBridge::inputEnabled(true); events();
    QJsonObject key{{"type","key"},{"down",true},{"scan",SDL_SCANCODE_A},{"symbol",SDLK_a},{"modifiers",0}};
    CanvasBridge::input(key);
    // Input must wake a blocked SDL_WaitEventTimeout loop immediately, and
    // synchronize() must drain the wakeup sentinel cleanly without touching SDL_USEREVENT.
    auto woken = events(false);
    assert(woken.size() == 1 && CanvasBridge::isWakeEvent(woken[0]) && woken[0].type != SDL_USEREVENT);
    SDL_Event appUser{}; appUser.type = SDL_USEREVENT; appUser.user.code = 106;
    assert(SDL_PushEvent(&appUser) == 1);
    CanvasBridge::synchronize(window);
    auto received = events();
    assert(received.size() == 2 && received[0].type == SDL_USEREVENT && received[0].user.code == 106 &&
           received[1].type == SDL_KEYDOWN);
    // Consecutive motions coalesce while updating cursor coordinates; buttons stay ordered barriers.
    CanvasBridge::input({{"type","motion"},{"x",100},{"y",120},{"dx",5},{"dy",-3}});
    CanvasBridge::input({{"type","motion"},{"x",112},{"y",114},{"dx",12},{"dy",-6}});
    int mx = 0, my = 0;
    CanvasBridge::mouseState(&mx, &my);
    assert(mx == 112 && my == 114);
    CanvasBridge::input({{"type","button"},{"button",1},{"down",true},{"x",112},{"y",114}});
    CanvasBridge::input({{"type","motion"},{"x",120},{"y",118},{"dx",8},{"dy",4}});
    CanvasBridge::synchronize(window);
    received = events();
    assert(received.size() == 3);
    assert(received[0].type == SDL_MOUSEMOTION && received[0].motion.x == 112 && received[0].motion.y == 114 &&
           received[0].motion.xrel == 17 && received[0].motion.yrel == -9);
    assert(received[1].type == SDL_MOUSEBUTTONDOWN && received[1].button.button == 1);
    assert(received[2].type == SDL_MOUSEMOTION && received[2].motion.x == 120 && received[2].motion.y == 118 &&
           received[2].motion.xrel == 8 && received[2].motion.yrel == 4);
    // Losing and regaining focus before the next worker tick must still release.
    state["focused"] = false; CanvasBridge::state(state);
    state["focused"] = true; CanvasBridge::state(state); CanvasBridge::input(key);
    CanvasBridge::synchronize(window); received = events();
    assert(received.size() == 2);
    assert(received[0].window.event == SDL_WINDOWEVENT_FOCUS_LOST);
    assert(received[1].window.event == SDL_WINDOWEVENT_FOCUS_GAINED);
    // A flooded queue must preserve this boundary even after a fresh viewport.
    for (int i = 0; i < 257; ++i) CanvasBridge::input(key);
    CanvasBridge::input(key); // Input arriving before the release is discarded too.
    CanvasBridge::state(state); CanvasBridge::synchronize(window); received = events();
    assert(received.size() == 2 && received[0].window.event == SDL_WINDOWEVENT_FOCUS_LOST &&
           received[1].window.event == SDL_WINDOWEVENT_FOCUS_GAINED);
    CanvasBridge::input(key); CanvasBridge::synchronize(window); received = events();
    assert(received.size() == 1 && received[0].type == SDL_KEYDOWN);
    const auto unicode = QString::fromUtf8("中文🙂中文🙂中文🙂中文🙂中文🙂中文🙂");
    CanvasBridge::input({{"type","text"},{"text",unicode}}); CanvasBridge::synchronize(window);
    QByteArray text;
    for (const auto& event : events()) {
        assert(event.type == SDL_TEXTINPUT);
        QByteArray chunk(event.text.text);
        assert(QString::fromUtf8(chunk).toUtf8() == chunk); text += chunk;
    }
    assert(QString::fromUtf8(text) == unicode);
    // High-resolution fractional touchpad wheels survive SDL_PushEvent/sdl2-compat
    // and coalesce consecutively while keeping buttons as ordered barriers.
    CanvasBridge::input({{"type","wheel"},{"x",0.0},{"y",0.0}}); // zero ignored
    CanvasBridge::input({{"type","wheel"},{"x",0.125},{"y",-0.25}});
    CanvasBridge::input({{"type","wheel"},{"x",0.25},{"y",-1.5}});
    CanvasBridge::input({{"type","button"},{"button",1},{"down",true},{"x",100},{"y",100}});
    CanvasBridge::input({{"type","wheel"},{"x",0.0},{"y",0.5}});
    CanvasBridge::synchronize(window);
    received = events();
    assert(received.size() == 3);
    assert(received[0].type == SDL_MOUSEWHEEL);
    assert(std::fabs(received[0].wheel.preciseX - 0.375f) < 1e-5f);
    assert(std::fabs(received[0].wheel.preciseY - (-1.75f)) < 1e-5f);
    assert(received[0].wheel.x == 0 && received[0].wheel.y == -1);
    assert(received[1].type == SDL_MOUSEBUTTONDOWN);
    assert(received[2].type == SDL_MOUSEWHEEL);
    assert(std::fabs(received[2].wheel.preciseY - 0.5f) < 1e-5f);
    assert(received[2].wheel.y == 0);
    CanvasBridge::pointerRegion(true, 10, 20, 300, 200);
    assert(CanvasBridge::description()["pointerRegion"].toObject()["width"].toInt() == 300);
    CanvasBridge::pointerRegion(false);
    assert(CanvasBridge::description()["pointerRegion"].toObject().isEmpty());
    CanvasBridge::input({{"type","touch"},{"phase","down"},{"id",12},{"x",0.25},{"y",0.5},
                         {"dx",0.0},{"dy",0.0},{"pressure",0.75},{"major",0.04},{"minor",0.02},{"rotation",135}});
    CanvasBridge::input({{"type","touch"},{"phase","move"},{"id",12},{"x",0.30},{"y",0.52},
                         {"dx",0.05},{"dy",0.02},{"pressure",0.8},{"major",0.05},{"minor",0.025},{"rotation",140}});
    CanvasBridge::input({{"type","touch"},{"phase","move"},{"id",12},{"x",0.35},{"y",0.55},
                         {"dx",0.05},{"dy",0.03},{"pressure",0.85},{"major",0.06},{"minor",0.03},{"rotation",145}});
    CanvasBridge::input({{"type","touch"},{"phase","move"},{"id",12},{"x",2.0},{"y",0.5}});
    CanvasBridge::input({{"type","touch"},{"phase","down"},{"id",0},{"x",0.1},{"y",0.1},{"dx",0.0},{"dy",0.0},{"pressure",0.5}});
    CanvasBridge::input({{"type","touch"},{"phase","down"},{"id",1},{"x",0.2},{"y",0.2},{"dx",0.0},{"dy",0.0},{"pressure",0.5}});
    CanvasBridge::input({{"type","touch"},{"phase","down"},{"id",2},{"x",0.3},{"y",0.3},{"dx",0.0},{"dy",0.0},{"pressure",0.5}});
    CanvasBridge::synchronize(window); received = events();
    // Consecutive same-finger moves coalesce; out-of-range move is dropped; 3+ fingers stay intact.
    assert(received.size() == 5 && received[0].type == SDL_FINGERDOWN && received[1].type == SDL_FINGERMOTION);
    assert(received[0].tfinger.touchId == CanvasBridge::SyntheticTouchId && received[0].tfinger.fingerId == 13);
    assert(received[0].tfinger.x == 0.25f && received[0].tfinger.pressure == 0.75f);
    assert(std::fabs(received[1].tfinger.x - 0.35f) < 1e-5f && std::fabs(received[1].tfinger.dx - 0.10f) < 1e-5f);
    assert(received[2].tfinger.fingerId == 1 && received[3].tfinger.fingerId == 2 && received[4].tfinger.fingerId == 3);
    {
        const auto geom = CanvasBridge::touchGeometry(13);
        assert(std::fabs(geom.areaMajor - 0.06f) < 1e-5f && std::fabs(geom.areaMinor - 0.03f) < 1e-5f);
        assert(geom.rotation == 145);
    }
    // Interleaved multi-finger moves coalesce per-finger without crossing up/down barriers,
    // and a same-batch tap preserves touchGeometry until the down event is polled.
    CanvasBridge::input({{"type","touch"},{"phase","move"},{"id",0},{"x",0.12},{"y",0.12},{"dx",0.02},{"dy",0.02},{"pressure",1.0}});
    CanvasBridge::input({{"type","touch"},{"phase","move"},{"id",1},{"x",0.22},{"y",0.22},{"dx",0.02},{"dy",0.02},{"pressure",1.0}});
    CanvasBridge::input({{"type","touch"},{"phase","move"},{"id",0},{"x",0.15},{"y",0.16},{"dx",0.03},{"dy",0.04},{"pressure",1.0}});
    CanvasBridge::input({{"type","touch"},{"phase","move"},{"id",1},{"x",0.26},{"y",0.27},{"dx",0.04},{"dy",0.05},{"pressure",1.0}});
    CanvasBridge::input({{"type","touch"},{"phase","up"},{"id",12},{"x",0.35},{"y",0.55},{"dx",0.0},{"dy",0.0},{"pressure",0.0}});
    CanvasBridge::synchronize(window); received = events();
    assert(received.size() == 3);
    assert(received[0].type == SDL_FINGERMOTION && received[0].tfinger.fingerId == 1 &&
           std::fabs(received[0].tfinger.x - 0.15f) < 1e-5f && std::fabs(received[0].tfinger.dx - 0.05f) < 1e-5f);
    assert(received[1].type == SDL_FINGERMOTION && received[1].tfinger.fingerId == 2 &&
           std::fabs(received[1].tfinger.x - 0.26f) < 1e-5f && std::fabs(received[1].tfinger.dy - 0.07f) < 1e-5f);
    assert(received[2].type == SDL_FINGERUP && received[2].tfinger.fingerId == 13);
    assert(std::fabs(CanvasBridge::touchGeometry(13).areaMajor - 0.06f) < 1e-5f);
    CanvasBridge::input({{"type","touch-cancel"}});
    CanvasBridge::synchronize(window); received = events();
    assert(received.size() == 1 && CanvasBridge::isTouchCancel(received[0]));
    assert(CanvasBridge::touchGeometry(13).areaMajor == 0.0f &&
           CanvasBridge::touchGeometry(13).rotation == CanvasBridge::PenEvent::RotationUnknown);
    // Native pen events carry tool, buttons, pressure, tilt/rotation, coalesce consecutive
    // hover/move updates, and keep down/up/button/tool transitions as ordered barriers.
    CanvasBridge::PenEvent decoded{};
    assert(!CanvasBridge::decodePenEvent(unrelated, decoded));
    CanvasBridge::input({{"type","pen"},{"phase","hover"},{"tool","pen"},{"buttons",0},
                         {"x",0.2},{"y",0.3},{"pressure",0.0},{"tilt",15},{"rotation",90}});
    CanvasBridge::input({{"type","pen"},{"phase","hover"},{"tool","pen"},{"buttons",0},
                         {"x",0.25},{"y",0.35},{"pressure",0.0},{"tilt",20},{"rotation",100}});
    CanvasBridge::input({{"type","pen"},{"phase","down"},{"tool","pen"},{"buttons",1},
                         {"x",0.25},{"y",0.35},{"pressure",0.6},{"tilt",25},{"rotation",270}});
    CanvasBridge::input({{"type","pen"},{"phase","move"},{"tool","pen"},{"buttons",1},
                         {"x",0.30},{"y",0.40},{"pressure",0.7},{"tilt",30},{"rotation",275}});
    CanvasBridge::input({{"type","pen"},{"phase","move"},{"tool","pen"},{"buttons",1},
                         {"x",0.35},{"y",0.45},{"pressure",0.8},{"tilt",35},{"rotation",280}});
    CanvasBridge::input({{"type","pen"},{"phase","up"},{"tool","eraser"},{"buttons",0},
                         {"x",0.35},{"y",0.45},{"pressure",0.0}});
    CanvasBridge::input({{"type","pen"},{"phase","hover-leave"},{"tool","eraser"},{"buttons",0},
                         {"x",0.35},{"y",0.45},{"pressure",0.0}});
    CanvasBridge::synchronize(window); received = events();
    assert(received.size() == 5);
    assert(CanvasBridge::decodePenEvent(received[0], decoded) &&
           decoded.eventType == CanvasBridge::PenEvent::Hover &&
           decoded.toolType == CanvasBridge::PenEvent::ToolPen &&
           std::fabs(decoded.x - 0.25f) < 1e-5f && decoded.tilt == 20 && decoded.rotation == 100);
    assert(CanvasBridge::decodePenEvent(received[1], decoded) &&
           decoded.eventType == CanvasBridge::PenEvent::Down &&
           decoded.buttons == 1 && std::fabs(decoded.pressureOrDistance - 0.6f) < 1e-5f &&
           decoded.tilt == 25 && decoded.rotation == 270);
    assert(CanvasBridge::decodePenEvent(received[2], decoded) &&
           decoded.eventType == CanvasBridge::PenEvent::Move &&
           std::fabs(decoded.x - 0.35f) < 1e-5f && std::fabs(decoded.pressureOrDistance - 0.8f) < 1e-5f &&
           decoded.tilt == 35 && decoded.rotation == 280);
    assert(CanvasBridge::decodePenEvent(received[3], decoded) &&
           decoded.eventType == CanvasBridge::PenEvent::Up &&
           decoded.toolType == CanvasBridge::PenEvent::ToolEraser &&
           decoded.tilt == CanvasBridge::PenEvent::TiltUnknown &&
           decoded.rotation == CanvasBridge::PenEvent::RotationUnknown);
    assert(CanvasBridge::decodePenEvent(received[4], decoded) &&
           decoded.eventType == CanvasBridge::PenEvent::HoverLeave);
    // Verify Linux touch/pen output mapping selectors never match physical or third-party devices.
    assert(LinuxTouchMapping::isDeskPortPointerDevice("DeskPort Touch"));
    assert(LinuxTouchMapping::isDeskPortPointerDevice("DeskPort Pen"));
    assert(LinuxTouchMapping::isDeskPortPointerDevice("DeskPort Touch (seat1)"));
    assert(LinuxTouchMapping::isDeskPortPointerDevice("DeskPort Pen (seat1)"));
    assert(!LinuxTouchMapping::isDeskPortPointerDevice("Touch passthrough"));
    assert(!LinuxTouchMapping::isDeskPortPointerDevice("ELAN Touchscreen"));
    assert(!LinuxTouchMapping::isDeskPortPointerDevice("DeskPort Keyboard"));
    assert(LinuxTouchMapping::hyprlandDeviceKey("DeskPort Touch") == "deskport-touch");
    assert(LinuxTouchMapping::hyprlandDeviceKey("DeskPort Pen") == "deskport-pen");
    assert(LinuxTouchMapping::hyprlandBindArgs("deskport-touch", "DeskPort-1") ==
           QStringList({"keyword", "device[deskport-touch]:output", "DeskPort-1"}));
    assert(LinuxTouchMapping::xinputBindArgs("DeskPort Touch", "DUMMY0") ==
           QStringList({"map-to-output", "DeskPort Touch", "DUMMY0"}));
    assert(LinuxTouchMapping::validOutputName("DeskPort-1"));
    assert(!LinuxTouchMapping::validOutputName("DeskPort-pending"));
    assert(!LinuxTouchMapping::validOutputName("bad output;rm"));
    // Verify GNOME Mutter relocatable GSettings serialization and injection safety.
    assert(LinuxTouchMapping::validGnomeOutputSpec({"MetaVendor", "Virtual remote monitor", "0x00000001"}));
    assert(LinuxTouchMapping::validGnomeOutputSpec({"MetaVendor", "Virtual remote monitor", ""}));
    assert(!LinuxTouchMapping::validGnomeOutputSpec({"MetaVendor", "Virtual remote monitor"}));
    assert(!LinuxTouchMapping::validGnomeOutputSpec({"", "Virtual remote monitor", "1"}));
    assert(!LinuxTouchMapping::validGnomeOutputSpec({"MetaVendor", "Bad\nMonitor", "1"}));
    assert(LinuxTouchMapping::gnomeOutputVariant({"MetaVendor", "Virtual remote monitor", "0x00000001"}) ==
           "['MetaVendor', 'Virtual remote monitor', '0x00000001']");
    assert(LinuxTouchMapping::gnomeOutputVariant({"O'Brien", "Mon\\1", "s'1"}) ==
           "['O\\'Brien', 'Mon\\\\1', 's\\'1']");
    assert(LinuxTouchMapping::gnomeSetOutputArgs(
               LinuxTouchMapping::kGnomeTouchSchema,
               LinuxTouchMapping::kGnomeTouchPath,
               "['MetaVendor', 'Virtual remote monitor', '0x01']") ==
           QStringList({"set",
                        "org.gnome.desktop.peripherals.touchscreen:/org/gnome/desktop/peripherals/touchscreens/1209:0004/",
                        "output",
                        "['MetaVendor', 'Virtual remote monitor', '0x01']"}));
    assert(LinuxTouchMapping::gnomeResetOutputArgs(
               LinuxTouchMapping::kGnomeTabletSchema,
               LinuxTouchMapping::kGnomeTabletPath) ==
           QStringList({"reset",
                        "org.gnome.desktop.peripherals.tablet:/org/gnome/desktop/peripherals/tablets/1209:0006/",
                        "output"}));
    assert(LinuxTouchMapping::gnomeTabletMappingArgs(true) ==
           QStringList({"set",
                        "org.gnome.desktop.peripherals.tablet:/org/gnome/desktop/peripherals/tablets/1209:0006/",
                        "mapping",
                        "absolute"}));
    CanvasBridge::question("Title", "Body", "Cancel", "Continue");
    auto id = quint64(CanvasBridge::description()["question"].toObject()["id"].toDouble());
    CanvasBridge::answer(id + 1, 1); assert(CanvasBridge::takeAnswer() == -1);
    CanvasBridge::answer(id, 2); assert(CanvasBridge::takeAnswer() == -1);
    CanvasBridge::answer(id, 1); assert(CanvasBridge::takeAnswer() == 1);
    CanvasBridge::dismissQuestion(); assert(!CanvasBridge::description().contains("question"));
    CanvasBridge::requested(false); CanvasBridge::input(key); CanvasBridge::synchronize(window);
    for (const auto& event : events()) assert(event.type != SDL_KEYDOWN);
    assert(SDL_GetWindowFlags(window) & SDL_WINDOW_HIDDEN);
    SDL_DestroyWindow(window); SDL_Quit();
    puts("PASS: focus-loss boundaries, overflow release, hidden input rejection, Unicode chunks and stale question answers");
}
