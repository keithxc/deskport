#include "canvasbridge-internal.h"
#include <QCoreApplication>
#include <QEventLoop>
#include <QMutexLocker>
#include <QTimer>
#include <cmath>
#include <cstdint>

namespace CanvasBridgeDetail {
std::atomic<bool> configured{false};
std::atomic<bool> wanted{false};
std::atomic<Uint32> wakeEventType{0};
std::atomic<bool> wakePending{false};
QMutex stateMutex;
QJsonObject viewport;
QJsonObject details;
QQueue<QJsonObject> pendingInput;
std::array<CanvasBridge::TouchGeometry, MaxTouchSlots> touchMeta{};
std::array<PenSlot, PenRingSize> penRing{};
uint32_t nextPenSeq = 0;
bool releasePending = false;
bool acceptsInput = false; // Protected with the queue and release fence by stateMutex.
std::atomic<quint64> inputGeneration{0};
bool overflowPaused = false;

int bounded(const QJsonObject& object, const char* key, int maximum) {
    const auto value = object.value(key).toDouble(-1);
    return std::isfinite(value) && value >= 0 && value <= maximum ? int(value) : -1;
}

void clearTouchGeometryLocked() {
    touchMeta.fill({});
}
}

namespace {
using namespace CanvasBridgeDetail;
QObject* descriptionContext = nullptr;
std::function<void()> descriptionCallback;
quint64 descriptionSubscription = 0;
bool descriptionPending = false;
QPair<QString, QString> videoConnection;
bool previousFocus = false, previousHover = false;
quint64 questionId = 0;
int questionAnswer = -1;
constexpr const char* CanvasTag = "deskport-shell-canvas";

void updateDescription(const QJsonObject& patch) {
    QMutexLocker lock(&stateMutex);
    bool changed = false;
    for (auto it = patch.begin(); it != patch.end(); ++it) {
        if (details.value(it.key()) == it.value()) continue;
        details[it.key()] = it.value(); changed = true;
    }
    if (changed) descriptionChanged();
}

// SDL watches run before insertion into the SDL queue. A notification may
// therefore reach Qt before PollEvent can see the event. Keep probing after
// that notification until insertion (or the original deadline), rather than
// starting another long wait and losing the wakeup.
class QtSdlWait final : public QObject {
public:
    QtSdlWait() { SDL_AddEventWatch(watch, this); }
    ~QtSdlWait() override { SDL_DelEventWatch(watch, this); }
    bool wait(SDL_Event* event, int timeoutMs) {
        QTimer deadline;
        deadline.setSingleShot(true);
        QObject::connect(&deadline, &QTimer::timeout, &loop, &QEventLoop::quit);
        deadline.start(qMax(0, timeoutMs));
        QTimer insertionRetry;
        insertionRetry.setInterval(1);
        QObject::connect(&insertionRetry, &QTimer::timeout, &loop, &QEventLoop::quit);
        for (;;) {
            if (SDL_PollEvent(event)) return true;
            if (!deadline.isActive() || timeoutMs <= 0) return false;
            if (notified.load(std::memory_order_acquire)) insertionRetry.start();
            loop.exec(QEventLoop::AllEvents);
        }
    }
protected:
    bool event(QEvent* event) override {
        if (event->type() != QEvent::User) return QObject::event(event);
        loop.quit();
        return true;
    }
private:
    static int SDLCALL watch(void* opaque, SDL_Event* event) {
#if SDL_VERSION_ATLEAST(2, 0, 22)
        if (event->type == SDL_POLLSENTINEL) return 1;
#else
        Q_UNUSED(event);
#endif
        auto self = static_cast<QtSdlWait*>(opaque);
        if (!self->notified.exchange(true, std::memory_order_acq_rel))
            QCoreApplication::postEvent(self, new QEvent(QEvent::User));
        return 1;
    }
    QEventLoop loop;
    std::atomic<bool> notified{false};
};

void windowEvent(SDL_Window* window, Uint8 kind) {
    SDL_Event event{}; event.type = SDL_WINDOWEVENT; event.window.windowID = SDL_GetWindowID(window);
    event.window.event = kind; SDL_PushEvent(&event);
}
}

namespace CanvasBridgeDetail {
// Called with stateMutex held. Only changed control state queues Qt work;
// encoded frames, HDR metadata and frame timing keep their existing transport.
void descriptionChanged() {
    if (!descriptionContext || descriptionPending) return;
    descriptionPending = true;
    const auto subscription = descriptionSubscription;
    QMetaObject::invokeMethod(descriptionContext, [subscription] {
        std::function<void()> callback;
        {
            QMutexLocker lock(&stateMutex);
            if (subscription != descriptionSubscription) return;
            descriptionPending = false;
            callback = descriptionCallback;
        }
        if (callback) callback();
    }, Qt::QueuedConnection);
}

// Called with stateMutex held. Invalidate a batch already taken by the SDL
// thread without holding the state lock across SDL filters or event watches.
void releaseInput() {
    clearTouchGeometryLocked();
    if (releasePending) return;
    releasePending = true;
    inputGeneration.fetch_add(1, std::memory_order_release);
}

// Called with stateMutex held. Repeated disabled loop iterations must not
// manufacture another release event and wake their own SDL wait forever.
bool disableInput() {
    const bool release = acceptsInput || !pendingInput.isEmpty();
    acceptsInput = false;
    pendingInput.clear(); overflowPaused = false;
    clearTouchGeometryLocked();
    if (release) releaseInput();
    if (details.value("grab") != QJsonValue(false)) {
        details["grab"] = false; descriptionChanged();
    }
    return release;
}

void wakeSdl() {
    const Uint32 type = wakeEventType.load(std::memory_order_acquire);
    if (!type || wakePending.exchange(true, std::memory_order_acq_rel)) return;
    SDL_Event wake{};
    wake.type = type;
    wake.user.code = CanvasWakeCode;
    if (SDL_PushEvent(&wake) <= 0) wakePending.store(false, std::memory_order_release);
}
}

void CanvasBridge::setVideoTransport(const QString& endpoint, const QString& token) {
    QMutexLocker lock(&stateMutex);
    videoConnection = {endpoint, token};
}
QPair<QString, QString> CanvasBridge::videoTransport() {
    QMutexLocker lock(&stateMutex);
    return videoConnection;
}
void CanvasBridge::configure(const QJsonObject& value) {
    state(value); configured = true;
    QMutexLocker lock(&stateMutex);
    descriptionChanged();
}
bool CanvasBridge::enabled() { return configured.load(); }
void CanvasBridge::state(const QJsonObject& value) {
    const int width = bounded(value, "width", MaxWidth), height = bounded(value, "height", MaxHeight);
    const qreal scale = value.value("scale").toDouble();
    if (width < 1 || height < 1 || !std::isfinite(scale) || scale < 0.5 || scale > 4) return;
    {
        QMutexLocker lock(&stateMutex);
        if (!value["visible"].toBool() || !value["focused"].toBool()) {
            // Latch even a focus loss followed by gain before synchronize().
            if ((viewport["visible"].toBool() && viewport["focused"].toBool()) || !pendingInput.isEmpty())
                releaseInput();
            pendingInput.clear();
        }
        viewport = value;
    }
    wakeSdl();
}
void CanvasBridge::requested(bool visible) {
    bool notify;
    {
        QMutexLocker lock(&stateMutex);
        notify = wanted.exchange(visible) != visible;
        if (!visible) {
            if (notify) releaseInput();
            notify = disableInput() || notify;
        }
    }
    if (notify) wakeSdl();
}
bool CanvasBridge::requested() { return wanted.load(); }
void CanvasBridge::registerWindow(SDL_Window* window) {
    if (!enabled() || !window) return;
    if (!wakeEventType.load(std::memory_order_acquire)) {
        Uint32 registered = SDL_RegisterEvents(1);
        if (registered == SDL_USEREVENT) {
            // Bare SDL_USEREVENT (0x8000) is used with custom user.code values
            // across Session and CanvasBridge. Reserve a distinct event type so
            // wake draining and isWakeEvent() never collide with SDL_USEREVENT.
            registered = SDL_RegisterEvents(1);
        }
        if (registered != Uint32(-1) && registered != SDL_USEREVENT) {
            wakeEventType.store(registered, std::memory_order_release);
        }
    }
    SDL_SetWindowData(window, CanvasTag, &configured);
    previousFocus = previousHover = false;
    synchronize(window);
}
bool CanvasBridge::owns(SDL_Window* window) { return enabled() && window && SDL_GetWindowData(window, CanvasTag); }
QSize CanvasBridge::pixels() {
    QMutexLocker lock(&stateMutex);
    return QSize(qBound(1, qRound(viewport["width"].toInt() * viewport["scale"].toDouble(1)), MaxWidth),
                 qBound(1, qRound(viewport["height"].toInt() * viewport["scale"].toDouble(1)), MaxHeight));
}
qreal CanvasBridge::scale() { QMutexLocker lock(&stateMutex); return viewport["scale"].toDouble(1); }
bool CanvasBridge::fullscreen() { QMutexLocker lock(&stateMutex); return viewport["fullscreen"].toBool(); }
Uint32 CanvasBridge::flags(SDL_Window* window) {
    const auto native = SDL_GetWindowFlags(window);
    if (!owns(window)) return native;
    QMutexLocker lock(&stateMutex);
    auto result = native & ~(SDL_WINDOW_HIDDEN | SDL_WINDOW_SHOWN | SDL_WINDOW_MINIMIZED |
        SDL_WINDOW_INPUT_FOCUS | SDL_WINDOW_MOUSE_FOCUS | SDL_WINDOW_FULLSCREEN_DESKTOP | SDL_WINDOW_KEYBOARD_GRABBED);
    const bool visible = wanted && viewport["visible"].toBool();
    result |= visible ? SDL_WINDOW_SHOWN : SDL_WINDOW_HIDDEN;
    if (visible && viewport["focused"].toBool()) result |= SDL_WINDOW_INPUT_FOCUS;
    if (visible && viewport["hovered"].toBool()) result |= SDL_WINDOW_MOUSE_FOCUS;
    if (viewport["fullscreen"].toBool()) result |= SDL_WINDOW_FULLSCREEN_DESKTOP;
    if (viewport["grabbed"].toBool() && (result & SDL_WINDOW_INPUT_FOCUS)) result |= SDL_WINDOW_KEYBOARD_GRABBED;
    return result;
}
Uint32 CanvasBridge::mouseState(int* x, int* y) {
    QMutexLocker lock(&stateMutex);
    if (x) *x = viewport["x"].toInt();
    if (y) *y = viewport["y"].toInt();
    return quint32(viewport["buttons"].toInt());
}
bool CanvasBridge::isWakeEvent(const SDL_Event& event) {
    const Uint32 type = wakeEventType.load(std::memory_order_acquire);
    return type != 0 && event.type == type && event.user.code == CanvasWakeCode;
}
bool CanvasBridge::waitForEvent(SDL_Event* event, int timeoutMs) {
    // The hot path neither registers a watch nor queues additional Qt work.
    if (SDL_PollEvent(event)) return true;
    return QtSdlWait().wait(event, timeoutMs);
}
int CanvasBridge::idleWaitTimeout(bool gamepadAttached, bool viewerAvailable, bool canvasViewer) {
    if (gamepadAttached) return canvasViewer ? 2 : 20;
    if (!viewerAvailable) return 200;
    // Native visible windows retain their OS SDL dispatch and Qt service cadence.
    return canvasViewer ? 33 : 20;
}
void CanvasBridge::setDescriptionCallback(QObject* context, std::function<void()> callback) {
    QMutexLocker lock(&stateMutex);
    ++descriptionSubscription; descriptionPending = false;
    descriptionContext = context; descriptionCallback = std::move(callback);
    if (configured) descriptionChanged();
}
void CanvasBridge::synchronize(SDL_Window* window) {
    if (!owns(window)) return;
    if (const Uint32 type = wakeEventType.load(std::memory_order_acquire)) {
        SDL_Event discard;
        while (SDL_PeepEvents(&discard, 1, SDL_GETEVENT, type, type) > 0) {}
    }
    // Drain before rearming. Draining after rearming could remove a new wake
    // while leaving wakePending set, suppressing every subsequent notification.
    wakePending.store(false, std::memory_order_release);
    QJsonObject state; QQueue<QJsonObject> input; bool release, requested, inputAllowed;
    quint64 generation;
    {
        QMutexLocker lock(&stateMutex);
        state = viewport; input.swap(pendingInput);
        release = releasePending; releasePending = false; overflowPaused = false;
        requested = wanted; inputAllowed = acceptsInput;
        generation = inputGeneration.load(std::memory_order_acquire);
    }
    const int width = state["width"].toInt(1120), height = state["height"].toInt(704);
    int currentWidth, currentHeight; SDL_GetWindowSize(window, &currentWidth, &currentHeight);
    if (width != currentWidth || height != currentHeight) SDL_SetWindowSize(window, width, height);
    const bool focus = requested && state["visible"].toBool() && state["focused"].toBool();
    const bool hover = focus && state["hovered"].toBool();
    if (release) {
        // A rapid focus return must not erase the release boundary. Deliver
        // loss before gain and discard input queued across that boundary.
        windowEvent(window, SDL_WINDOWEVENT_FOCUS_LOST);
        previousFocus = false; input.clear();
    }
    if (previousFocus != focus) windowEvent(window, focus ? SDL_WINDOWEVENT_FOCUS_GAINED : SDL_WINDOWEVENT_FOCUS_LOST);
    if (previousHover != hover) windowEvent(window, hover ? SDL_WINDOWEVENT_ENTER : SDL_WINDOWEVENT_LEAVE);
    previousFocus = focus; previousHover = hover;
    if (!focus || !inputAllowed) return;
    dispatchInputBatch(window, input, generation);
}
void CanvasBridge::capture(bool grab, bool hidden, bool relative) {
    updateDescription({{"grab",grab}, {"cursorHidden",hidden}, {"relative",relative}});
}
void CanvasBridge::pointerRegion(bool enabled, int x, int y, int width, int height) {
    updateDescription({{"pointerRegion", enabled ? QJsonObject{{"x", x}, {"y", y}, {"width", width}, {"height", height}} : QJsonObject{}}});
}
void CanvasBridge::overlay(int type, bool enabled, const QString& text) {
    QMutexLocker lock(&stateMutex);
    auto overlays = details["overlays"].toObject();
    const QJsonObject value{{"enabled",enabled},{"text",text.left(512)}};
    if (overlays.value(QString::number(type)) == value) return;
    overlays[QString::number(type)] = value;
    details["overlays"] = overlays;
    descriptionChanged();
}
void CanvasBridge::textInput(bool enabled) { updateDescription({{"textInput",enabled}}); }
void CanvasBridge::label(const QString& text) { updateDescription({{"label",text}}); }
void CanvasBridge::waiting(bool value) { updateDescription({{"waiting",value}}); }
QJsonObject CanvasBridge::description() {
    QJsonObject result;
    { QMutexLocker lock(&stateMutex); result = details; }
    return result;
}
void CanvasBridge::question(const QString& title, const QString& text, const QString& cancel, const QString& accept) {
    QMutexLocker lock(&stateMutex);
    questionAnswer = -1;
    details["question"] = QJsonObject{{"id",double(++questionId)}, {"title",title}, {"text",text}, {"cancel",cancel}, {"accept",accept}};
    descriptionChanged();
}
void CanvasBridge::answer(quint64 id, int choice) {
    bool accepted = false;
    {
        QMutexLocker lock(&stateMutex);
        if (wanted && id == questionId && details.value("question").isObject() && (choice == 0 || choice == 1)) {
            questionAnswer = choice; accepted = true;
        }
    }
    if (accepted) wakeSdl();
}
int CanvasBridge::takeAnswer() { QMutexLocker lock(&stateMutex); return questionAnswer; }
void CanvasBridge::dismissQuestion() {
    QMutexLocker lock(&stateMutex);
    if (details.contains("question")) { details.remove("question"); descriptionChanged(); }
    questionAnswer = -1;
}
