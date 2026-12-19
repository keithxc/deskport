// SPDX-License-Identifier: GPL-3.0-or-later
#include "hostwindowmaximizer.h"

#import <AppKit/AppKit.h>
#import <ApplicationServices/ApplicationServices.h>
#import <CoreGraphics/CoreGraphics.h>
#import <Foundation/Foundation.h>
#include <QDebug>

#include <atomic>
#include <condition_variable>
#include <functional>
#include <mutex>
#include <unordered_map>
#include <vector>

using HostWindowMaximizeRules::MacWindowCandidate;
using WindowRect = HostWindowMaximizeRules::Rect;

namespace {

static constexpr float kAxTimeoutSeconds = 0.08f;
static constexpr double kSlowAxThresholdSeconds = 0.065;
static constexpr double kSlowAppCooldownSeconds = 5.0;
static constexpr size_t kMaxSavedFrames = 64;
static const CFStringRef kAxFullScreenAttr = CFSTR("AXFullScreen");
static const CFStringRef kAxEnhancedUIAttr = CFSTR("AXEnhancedUserInterface");

enum class WorkspaceEventKind { Launch, Activate, Terminate };

bool copyBoolAttr(AXUIElementRef element, CFStringRef attr, bool& out) {
    CFTypeRef value = nullptr;
    if (AXUIElementCopyAttributeValue(element, attr, &value) != kAXErrorSuccess || !value) return false;
    const bool ok = (CFGetTypeID(value) == CFBooleanGetTypeID());
    if (ok) out = CFBooleanGetValue(static_cast<CFBooleanRef>(value));
    CFRelease(value);
    return ok;
}

bool copyStringAttr(AXUIElementRef element, CFStringRef attr, CFStringRef& out) {
    CFTypeRef value = nullptr;
    if (AXUIElementCopyAttributeValue(element, attr, &value) != kAXErrorSuccess || !value) return false;
    if (CFGetTypeID(value) != CFStringGetTypeID()) { CFRelease(value); return false; }
    out = static_cast<CFStringRef>(value);
    return true;
}

template <typename T>
bool copyAxValue(AXUIElementRef element, CFStringRef attr, AXValueType type, T& out) {
    CFTypeRef value = nullptr;
    if (AXUIElementCopyAttributeValue(element, attr, &value) != kAXErrorSuccess || !value) return false;
    const bool ok = (CFGetTypeID(value) == AXValueGetTypeID()) &&
                    AXValueGetValue(static_cast<AXValueRef>(value), type, &out);
    CFRelease(value);
    return ok;
}

bool readWindowRect(AXUIElementRef window, WindowRect& out) {
    CGPoint origin = CGPointZero;
    CGSize size = CGSizeZero;
    if (!copyAxValue(window, kAXPositionAttribute, static_cast<AXValueType>(kAXValueCGPointType), origin) ||
        !copyAxValue(window, kAXSizeAttribute, static_cast<AXValueType>(kAXValueCGSizeType), size)) return false;
    out = WindowRect{origin.x, origin.y, size.width, size.height};
    return out.valid();
}

void inspectButton(AXUIElementRef window, CFStringRef attr, bool& present, bool& enabled) {
    present = false;
    enabled = true;
    CFTypeRef btn = nullptr;
    if (AXUIElementCopyAttributeValue(window, attr, &btn) != kAXErrorSuccess || !btn) return;
    if (CFGetTypeID(btn) == AXUIElementGetTypeID()) {
        present = true;
        AXUIElementRef btnRef = static_cast<AXUIElementRef>(btn);
        AXUIElementSetMessagingTimeout(btnRef, kAxTimeoutSeconds);
        bool value = true;
        if (copyBoolAttr(btnRef, kAXEnabledAttribute, value)) enabled = value;
    }
    CFRelease(btn);
}

bool isAttrSettable(AXUIElementRef window, CFStringRef attr) {
    Boolean settable = FALSE;
    return AXUIElementIsAttributeSettable(window, attr, &settable) == kAXErrorSuccess && settable;
}

bool setWindowFrame(AXUIElementRef app, AXUIElementRef window, const WindowRect& target) {
    bool enhancedUI = false;
    const bool hadEnhancedUI = app && copyBoolAttr(app, kAxEnhancedUIAttr, enhancedUI) && enhancedUI;
    if (hadEnhancedUI) AXUIElementSetAttributeValue(app, kAxEnhancedUIAttr, kCFBooleanFalse);
    CGSize sz = CGSizeMake(target.width, target.height);
    CGPoint pt = CGPointMake(target.x, target.y);
    AXValueRef sizeVal = AXValueCreate(static_cast<AXValueType>(kAXValueCGSizeType), &sz);
    AXValueRef posVal = AXValueCreate(static_cast<AXValueType>(kAXValueCGPointType), &pt);
    bool ok = false;
    if (sizeVal && posVal) {
        // Size -> Position -> Size prevents clamping across smaller/larger screens.
        AXUIElementSetAttributeValue(window, kAXSizeAttribute, sizeVal);
        const AXError posErr = AXUIElementSetAttributeValue(window, kAXPositionAttribute, posVal);
        const AXError sizeErr = AXUIElementSetAttributeValue(window, kAXSizeAttribute, sizeVal);
        ok = (posErr == kAXErrorSuccess || sizeErr == kAXErrorSuccess);
    }
    if (sizeVal) CFRelease(sizeVal);
    if (posVal) CFRelease(posVal);
    if (hadEnhancedUI) AXUIElementSetAttributeValue(app, kAxEnhancedUIAttr, kCFBooleanTrue);
    return ok;
}

bool frameOnAnyOnlineDisplay(const WindowRect& frame) {
    uint32_t count = 0;
    if (CGGetOnlineDisplayList(0, nullptr, &count) != kCGErrorSuccess || count == 0) return false;
    std::vector<CGDirectDisplayID> ids(count);
    if (CGGetOnlineDisplayList(count, ids.data(), &count) != kCGErrorSuccess) return false;
    for (uint32_t i = 0; i < count; ++i) {
        const CGRect cg = CGDisplayBounds(ids[i]);
        if (HostWindowMaximizeRules::windowBelongsToDisplay(frame, {cg.origin.x, cg.origin.y, cg.size.width, cg.size.height}))
            return true;
    }
    return false;
}

struct SavedFrame { pid_t pid = 0; AXUIElementRef window = nullptr; WindowRect originalFrame; };
struct ObserverEntry { AXObserverRef observer = nullptr; AXUIElementRef app = nullptr; };

// Explicit MRC-safe holder for NSWorkspace tokens removed on the main queue.
struct WorkspaceWatch {
    WorkspaceWatch() = default;
    WorkspaceWatch(const WorkspaceWatch&) = delete;
    WorkspaceWatch& operator=(const WorkspaceWatch&) = delete;
    NSMutableArray* tokens = [[NSMutableArray alloc] init];
    std::shared_ptr<std::atomic<bool>> detached = std::make_shared<std::atomic<bool>>(false);
    ~WorkspaceWatch() {
        NSMutableArray* toRemove = tokens;
        tokens = nil;
        if (!toRemove) return;
        if ([NSThread isMainThread]) {
            NSNotificationCenter* center = [[NSWorkspace sharedWorkspace] notificationCenter];
            for (id token in toRemove) [center removeObserver:token];
        } else {
            dispatch_async(dispatch_get_main_queue(), ^{
                @autoreleasepool {
                    NSNotificationCenter* center = [[NSWorkspace sharedWorkspace] notificationCenter];
                    for (id token in toRemove) [center removeObserver:token];
                }
            });
        }
        [toRemove release];
    }
};

class MacWindowMaximizerBackend final : public HostWindowMaximizer::Backend {
public:
    MacWindowMaximizerBackend() : m_OwnPid(getpid()), m_Alive(std::make_shared<std::atomic<bool>>(true)) { startWorker(); }
    ~MacWindowMaximizerBackend() override { m_Alive->store(false); stop(false); stopWorker(); }
    void configure(const HostWindowMaximizer::Target& target, bool enabled) override {
        performOnWorker([this, target, enabled] { applyConfigureOnWorker(target, enabled); });
    }
    void pause() override {
        performOnWorker([this] { m_Active = false; detachWorkspaceObservers(); detachAllAxObservers(); });
    }
    void stop(bool restoreFrames) override {
        performOnWorker([this, restoreFrames] {
            m_Active = false; detachWorkspaceObservers(); detachAllAxObservers();
            if (restoreFrames) restoreSavedFramesOnWorker();
            clearSavedFrames(); clearFittedWindows(); m_CooldownUntil.clear();
        });
    }

private:
    static const CFStringRef* observedNotifications(size_t& count) {
        static const CFStringRef kNotes[] = {
            kAXWindowCreatedNotification, kAXWindowDeminiaturizedNotification,
            kAXFocusedWindowChangedNotification, kAXMainWindowChangedNotification,
        };
        count = sizeof(kNotes) / sizeof(kNotes[0]);
        return kNotes;
    }

    static void axCallback(AXObserverRef, AXUIElementRef element, CFStringRef notification, void* refcon) {
        auto* self = static_cast<MacWindowMaximizerBackend*>(refcon);
        if (!self || !element || !self->m_Active) return;
        if (CFEqual(notification, kAXWindowCreatedNotification)) {
            self->scheduleDelayedWindowCheck(element, 120, false);
            self->scheduleDelayedWindowCheck(element, 500, true);
        } else {
            self->scheduleDelayedWindowCheck(element, 60, false);
        }
    }

    void startWorker() {
        std::unique_lock<std::mutex> lock(m_StartMutex);
        m_WorkerThread = [[NSThread alloc] initWithBlock:^{
            @autoreleasepool {
                CFRunLoopRef loop = CFRunLoopGetCurrent();
                CFRetain(loop);
                CFRunLoopSourceContext ctx{};
                CFRunLoopSourceRef keepAlive = CFRunLoopSourceCreate(kCFAllocatorDefault, 0, &ctx);
                CFRunLoopAddSource(loop, keepAlive, kCFRunLoopDefaultMode);
                {
                    std::lock_guard<std::mutex> readyLock(m_StartMutex);
                    m_RunLoop = loop;
                    m_KeepAliveSource = keepAlive;
                    m_WorkerReady = true;
                }
                m_StartCv.notify_all();
                while (!m_Stopping.load()) {
                    @autoreleasepool { CFRunLoopRunInMode(kCFRunLoopDefaultMode, 1.0, true); }
                }
                detachWorkspaceObservers(); detachAllAxObservers(); clearSavedFrames(); clearFittedWindows();
                CFRunLoopRemoveSource(loop, keepAlive, kCFRunLoopDefaultMode);
                CFRelease(keepAlive); CFRelease(loop);
                { std::lock_guard<std::mutex> exitLock(m_StartMutex); m_RunLoop = nullptr; m_KeepAliveSource = nullptr; m_WorkerExited = true; }
                m_StartCv.notify_all();
            }
        }];
        m_WorkerThread.name = @"DeskPort.WindowMaximizer";
        m_WorkerThread.qualityOfService = NSQualityOfServiceUtility;
        [m_WorkerThread start];
        m_StartCv.wait(lock, [this] { return m_WorkerReady; });
    }

    void stopWorker() {
        m_Stopping.store(true);
        CFRunLoopRef loop = nullptr;
        { std::lock_guard<std::mutex> lock(m_StartMutex); loop = m_RunLoop; if (loop) CFRetain(loop); }
        if (loop) { CFRunLoopStop(loop); CFRunLoopWakeUp(loop); CFRelease(loop); }
        std::unique_lock<std::mutex> lock(m_StartMutex);
        m_StartCv.wait(lock, [this] { return m_WorkerExited; });
        if (m_WorkerThread) { [m_WorkerThread release]; m_WorkerThread = nil; }
    }

    void performOnWorker(std::function<void()> task) {
        CFRunLoopRef loop = nullptr;
        {
            std::lock_guard<std::mutex> lock(m_StartMutex);
            if (!m_RunLoop || m_Stopping.load()) return;
            loop = m_RunLoop;
            CFRetain(loop);
        }
        auto fn = std::make_shared<std::function<void()>>(std::move(task));
        CFRunLoopPerformBlock(loop, kCFRunLoopDefaultMode, ^{ @autoreleasepool { (*fn)(); } });
        CFRunLoopWakeUp(loop);
        CFRelease(loop);
    }

    void applyConfigureOnWorker(const HostWindowMaximizer::Target& target, bool enabled) {
        if (!enabled || !target.displayBounds.valid() || !target.visibleFrame.valid()) {
            m_Active = false; detachWorkspaceObservers(); detachAllAxObservers(); return;
        }
        if (!AXIsProcessTrusted()) { qInfo() << "WindowMaximizer: skipped (Accessibility permission not granted)"; m_Active = false; return; }
        m_Target = target; m_Active = true; ++m_LayoutGeneration;
        clearFittedWindows(); attachWorkspaceObservers(); sweepRunningAppsOnWorker();
        qInfo() << "WindowMaximizer: active display=" << target.macDisplayId
                << "visible=" << target.visibleFrame.x << target.visibleFrame.y
                << target.visibleFrame.width << target.visibleFrame.height;
    }

    void handleWorkspaceEvent(pid_t pid, bool regular, WorkspaceEventKind kind) {
        auto alive = m_Alive;
        performOnWorker([this, alive, pid, regular, kind] {
            if (!alive->load()) return;
            if (kind == WorkspaceEventKind::Terminate) {
                detachAxObserver(pid);
                m_CooldownUntil.erase(pid);
                return;
            }
            if (!m_Active || !regular || pid == m_OwnPid || pid <= 0) return;
            const bool attached = attachAxObserver(pid);
            sweepPidOnWorker(pid);
            if (kind == WorkspaceEventKind::Launch) {
                scheduleDelayedPidSweep(pid, 300);
                scheduleDelayedPidSweep(pid, 900);
                scheduleDelayedPidSweep(pid, 1800);
            } else if (!attached) {
                scheduleDelayedPidSweep(pid, 300);
            }
        });
    }

    void attachWorkspaceObservers() {
        if (m_WorkspaceWatch) return;
        auto watch = std::make_shared<WorkspaceWatch>();
        m_WorkspaceWatch = watch;
        auto alive = m_Alive;
        auto detached = watch->detached;
        MacWindowMaximizerBackend* self = this;
        dispatch_async(dispatch_get_main_queue(), ^{
            @autoreleasepool {
                if (!alive || !alive->load() || !detached || detached->load()) return;
                NSNotificationCenter* center = [[NSWorkspace sharedWorkspace] notificationCenter];
                NSOperationQueue* mainQueue = [NSOperationQueue mainQueue];
                struct NoteSpec {
                    NSNotificationName name;
                    WorkspaceEventKind kind;
                };
                const NoteSpec specs[] = {
                    { NSWorkspaceDidLaunchApplicationNotification, WorkspaceEventKind::Launch },
                    { NSWorkspaceDidActivateApplicationNotification, WorkspaceEventKind::Activate },
                    { NSWorkspaceDidUnhideApplicationNotification, WorkspaceEventKind::Activate },
                    { NSWorkspaceDidTerminateApplicationNotification, WorkspaceEventKind::Terminate },
                };
                for (const NoteSpec& spec : specs) {
                    const WorkspaceEventKind kind = spec.kind;
                    // Capture plain value copies directly in the Obj-C block; never nest
                    // an escaping Obj-C block inside a [&] C++ lambda on the stack.
                    const auto blockAlive = alive;
                    const auto blockDetached = detached;
                    MacWindowMaximizerBackend* const blockSelf = self;
                    id tok = [center addObserverForName:spec.name object:nil queue:mainQueue usingBlock:^(NSNotification* n) {
                        if (!blockAlive || !blockAlive->load() || !blockDetached || blockDetached->load()) return;
                        NSRunningApplication* app = n.userInfo[NSWorkspaceApplicationKey];
                        if (!app) return;
                        blockSelf->handleWorkspaceEvent(app.processIdentifier,
                                                        app.activationPolicy == NSApplicationActivationPolicyRegular, kind);
                    }];
                    if (tok) [watch->tokens addObject:tok];
                }
            }
        });
    }

    void detachWorkspaceObservers() {
        if (!m_WorkspaceWatch) return;
        m_WorkspaceWatch->detached->store(true);
        m_WorkspaceWatch.reset();
    }

    bool attachAxObserver(pid_t pid) {
        if (pid <= 0 || pid == m_OwnPid) return false;
        if (m_Observers.count(pid)) return true;
        AXObserverRef observer = nullptr;
        if (AXObserverCreate(pid, &MacWindowMaximizerBackend::axCallback, &observer) != kAXErrorSuccess || !observer)
            return false;
        AXUIElementRef app = AXUIElementCreateApplication(pid);
        if (!app) { CFRelease(observer); return false; }
        AXUIElementSetMessagingTimeout(app, kAxTimeoutSeconds);
        size_t count = 0;
        const CFStringRef* notes = observedNotifications(count);
        bool anyAdded = false;
        for (size_t i = 0; i < count; ++i) {
            const AXError err = AXObserverAddNotification(observer, app, notes[i], this);
            if (err == kAXErrorSuccess || err == kAXErrorNotificationAlreadyRegistered) anyAdded = true;
        }
        if (!anyAdded) { CFRelease(app); CFRelease(observer); return false; }
        CFRunLoopAddSource(CFRunLoopGetCurrent(), AXObserverGetRunLoopSource(observer), kCFRunLoopDefaultMode);
        m_Observers[pid] = ObserverEntry{observer, app};
        return true;
    }

    void detachAxObserver(pid_t pid) {
        auto it = m_Observers.find(pid);
        if (it == m_Observers.end()) return;
        CFRunLoopRemoveSource(CFRunLoopGetCurrent(), AXObserverGetRunLoopSource(it->second.observer), kCFRunLoopDefaultMode);
        size_t count = 0;
        const CFStringRef* notes = observedNotifications(count);
        for (size_t i = 0; i < count; ++i) AXObserverRemoveNotification(it->second.observer, it->second.app, notes[i]);
        CFRelease(it->second.app);
        CFRelease(it->second.observer);
        m_Observers.erase(it);
    }

    void detachAllAxObservers() {
        std::vector<pid_t> pids;
        pids.reserve(m_Observers.size());
        for (const auto& entry : m_Observers) pids.push_back(entry.first);
        for (pid_t pid : pids) detachAxObserver(pid);
    }

    bool isPidOnCooldown(pid_t pid) const {
        auto it = m_CooldownUntil.find(pid);
        return it != m_CooldownUntil.end() && CFAbsoluteTimeGetCurrent() < it->second;
    }
    void markPidSlow(pid_t pid) { m_CooldownUntil[pid] = CFAbsoluteTimeGetCurrent() + kSlowAppCooldownSeconds; }
    bool isWindowFitted(AXUIElementRef window) const {
        for (AXUIElementRef fitted : m_FittedWindows) if (CFEqual(fitted, window)) return true;
        return false;
    }
    void rememberFitted(AXUIElementRef window) {
        if (isWindowFitted(window)) return;
        CFRetain(window);
        m_FittedWindows.push_back(window);
    }
    void rememberOriginalFrame(pid_t pid, AXUIElementRef window, const WindowRect& originalFrame) {
        for (const auto& saved : m_SavedFrames) if (CFEqual(saved.window, window)) return;
        if (m_SavedFrames.size() >= kMaxSavedFrames) return;
        CFRetain(window);
        m_SavedFrames.push_back(SavedFrame{pid, window, originalFrame});
    }
    void clearFittedWindows() { for (AXUIElementRef ref : m_FittedWindows) CFRelease(ref); m_FittedWindows.clear(); }
    void clearSavedFrames() { for (auto& saved : m_SavedFrames) CFRelease(saved.window); m_SavedFrames.clear(); }

    void scheduleOnWorker(int delayMs, std::function<void()> task) {
        const uint64_t generation = m_LayoutGeneration;
        std::shared_ptr<const void> loopGuard(CFRetain(CFRunLoopGetCurrent()), CFRelease);
        auto alive = m_Alive;
        auto fn = std::make_shared<std::function<void()>>(std::move(task));
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW, int64_t(delayMs) * NSEC_PER_MSEC),
                       dispatch_get_global_queue(QOS_CLASS_UTILITY, 0), ^{
            if (!alive->load()) return;
            CFRunLoopRef loop = static_cast<CFRunLoopRef>(const_cast<void*>(loopGuard.get()));
            CFRunLoopPerformBlock(loop, kCFRunLoopDefaultMode, ^{
                @autoreleasepool {
                    if (alive->load() && m_Active && generation == m_LayoutGeneration && AXIsProcessTrusted()) (*fn)();
                }
            });
            CFRunLoopWakeUp(loop);
        });
    }

    void scheduleDelayedPidSweep(pid_t pid, int delayMs) {
        scheduleOnWorker(delayMs, [this, pid] { attachAxObserver(pid); sweepPidOnWorker(pid); });
    }

    void scheduleDelayedWindowCheck(AXUIElementRef window, int delayMs, bool allowRecheck) {
        std::shared_ptr<const void> winGuard(CFRetain(window), CFRelease);
        scheduleOnWorker(delayMs, [this, winGuard, allowRecheck] {
            AXUIElementRef win = static_cast<AXUIElementRef>(const_cast<void*>(winGuard.get()));
            pid_t pid = 0;
            if (AXUIElementGetPid(win, &pid) != kAXErrorSuccess || pid <= 0 || pid == m_OwnPid) return;
            AXUIElementRef app = AXUIElementCreateApplication(pid);
            if (!app) return;
            AXUIElementSetMessagingTimeout(app, kAxTimeoutSeconds);
            considerWindowOnWorker(pid, app, win, true, allowRecheck);
            CFRelease(app);
        });
    }

    void sweepRunningAppsOnWorker() {
        if (!m_Active || !AXIsProcessTrusted()) return;
        for (NSRunningApplication* app in [[NSWorkspace sharedWorkspace] runningApplications]) {
            if (!m_Active) break;
            if (app.activationPolicy != NSApplicationActivationPolicyRegular) continue;
            const pid_t pid = app.processIdentifier;
            if (pid <= 0 || pid == m_OwnPid) continue;
            attachAxObserver(pid);
            if (!app.hidden) sweepPidOnWorker(pid);
        }
    }

    void sweepPidOnWorker(pid_t pid) {
        if (!m_Active || pid <= 0 || pid == m_OwnPid || isPidOnCooldown(pid)) return;
        AXUIElementRef app = AXUIElementCreateApplication(pid);
        if (!app) return;
        AXUIElementSetMessagingTimeout(app, kAxTimeoutSeconds);
        const CFAbsoluteTime started = CFAbsoluteTimeGetCurrent();
        CFTypeRef windowsValue = nullptr;
        const AXError err = AXUIElementCopyAttributeValue(app, kAXWindowsAttribute, &windowsValue);
        if (CFAbsoluteTimeGetCurrent() - started >= kSlowAxThresholdSeconds) markPidSlow(pid);
        if (err == kAXErrorSuccess && windowsValue && CFGetTypeID(windowsValue) == CFArrayGetTypeID()) {
            CFArrayRef windows = static_cast<CFArrayRef>(windowsValue);
            const CFIndex count = std::min<CFIndex>(CFArrayGetCount(windows), 32);
            for (CFIndex i = 0; i < count && m_Active; ++i) {
                AXUIElementRef win = static_cast<AXUIElementRef>(CFArrayGetValueAtIndex(windows, i));
                if (win) considerWindowOnWorker(pid, app, win, true, false);
            }
        }
        if (windowsValue) CFRelease(windowsValue);
        CFRelease(app);
    }

    void considerWindowOnWorker(pid_t pid, AXUIElementRef app, AXUIElementRef window, bool regularApp, bool allowRecheck) {
        if (!m_Active || (!allowRecheck && isWindowFitted(window)) || isPidOnCooldown(pid)) return;
        AXUIElementSetMessagingTimeout(window, kAxTimeoutSeconds);
        const CFAbsoluteTime started = CFAbsoluteTimeGetCurrent();
        MacWindowCandidate c;
        c.regularApp = regularApp;
        c.ownProcess = (pid == m_OwnPid);

        auto checkStr = [&](CFStringRef attr, CFStringRef expected) {
            CFStringRef val = nullptr;
            if (!copyStringAttr(window, attr, val)) return false;
            const bool match = CFEqual(val, expected);
            CFRelease(val);
            return match;
        };
        c.isWindowRole = checkStr(kAXRoleAttribute, kAXWindowRole);
        if (!c.isWindowRole) return;
        c.isStandardSubrole = checkStr(kAXSubroleAttribute, kAXStandardWindowSubrole);
        if (!c.isStandardSubrole) return;

        copyBoolAttr(window, kAXMinimizedAttribute, c.minimized);
        copyBoolAttr(window, kAxFullScreenAttr, c.fullScreen);
        c.positionSettable = isAttrSettable(window, kAXPositionAttribute);
        c.sizeSettable = isAttrSettable(window, kAXSizeAttribute);
        inspectButton(window, kAXZoomButtonAttribute, c.hasZoomButton, c.zoomButtonEnabled);
        inspectButton(window, kAXFullScreenButtonAttribute, c.hasFullScreenButton, c.fullScreenButtonEnabled);
        if (!readWindowRect(window, c.frame)) {
            if (CFAbsoluteTimeGetCurrent() - started >= kSlowAxThresholdSeconds) markPidSlow(pid);
            return;
        }
        if (!HostWindowMaximizeRules::macCandidateEligible(c, m_Target.displayBounds)) return;
        if (HostWindowMaximizeRules::alreadyFitsTarget(c.frame, m_Target.visibleFrame)) {
            rememberFitted(window);
            return;
        }
        rememberOriginalFrame(pid, window, c.frame);
        setWindowFrame(app, window, m_Target.visibleFrame);
        rememberFitted(window);
        if (CFAbsoluteTimeGetCurrent() - started >= kSlowAxThresholdSeconds) markPidSlow(pid);
    }

    void restoreSavedFramesOnWorker() {
        if (!AXIsProcessTrusted() || m_SavedFrames.empty()) return;
        for (const auto& saved : m_SavedFrames) {
            if (!frameOnAnyOnlineDisplay(saved.originalFrame)) continue;
            AXUIElementSetMessagingTimeout(saved.window, kAxTimeoutSeconds);
            bool minimized = false, fullScreen = false;
            copyBoolAttr(saved.window, kAXMinimizedAttribute, minimized);
            copyBoolAttr(saved.window, kAxFullScreenAttr, fullScreen);
            if (minimized || fullScreen) continue;
            AXUIElementRef app = AXUIElementCreateApplication(saved.pid);
            if (app) AXUIElementSetMessagingTimeout(app, kAxTimeoutSeconds);
            setWindowFrame(app, saved.window, saved.originalFrame);
            if (app) CFRelease(app);
        }
    }

    pid_t m_OwnPid = 0;
    std::shared_ptr<std::atomic<bool>> m_Alive;
    std::mutex m_StartMutex;
    std::condition_variable m_StartCv;
    bool m_WorkerReady = false;
    bool m_WorkerExited = false;
    std::atomic<bool> m_Stopping{false};
    NSThread* m_WorkerThread = nil;
    CFRunLoopRef m_RunLoop = nullptr;
    CFRunLoopSourceRef m_KeepAliveSource = nullptr;

    bool m_Active = false;
    uint64_t m_LayoutGeneration = 0;
    HostWindowMaximizer::Target m_Target;
    std::shared_ptr<WorkspaceWatch> m_WorkspaceWatch;
    std::unordered_map<pid_t, ObserverEntry> m_Observers;
    std::unordered_map<pid_t, CFAbsoluteTime> m_CooldownUntil;
    std::vector<AXUIElementRef> m_FittedWindows;
    std::vector<SavedFrame> m_SavedFrames;
};

} // namespace

bool HostWindowMaximizer::resolveMacDisplayTarget(quint32 displayId, Target& out, bool& matchedScreen) {
    matchedScreen = false;
    if (displayId == 0) return false;
    const CGDirectDisplayID ident = static_cast<CGDirectDisplayID>(displayId);
    if (!CGDisplayIsOnline(ident) || !CGDisplayIsActive(ident)) return false;

    const CGRect bounds = CGDisplayBounds(ident);
    out.macDisplayId = displayId;
    out.displayBounds = WindowRect{bounds.origin.x, bounds.origin.y, bounds.size.width, bounds.size.height};
    if (!out.displayBounds.valid()) return false;
    out.visibleFrame = out.displayBounds;

    @autoreleasepool {
        NSArray<NSScreen*>* screens = [NSScreen screens];
        double primaryHeight = 0.0;
        const CGDirectDisplayID mainId = CGMainDisplayID();
        for (NSScreen* screen in screens) {
            NSNumber* num = screen.deviceDescription[@"NSScreenNumber"];
            if (num && static_cast<CGDirectDisplayID>(num.unsignedIntValue) == mainId) {
                primaryHeight = screen.frame.size.height;
                break;
            }
        }
        if (primaryHeight <= 0.0 && screens.count > 0) primaryHeight = screens.firstObject.frame.size.height;
        if (primaryHeight > 0.0) {
            for (NSScreen* screen in screens) {
                NSNumber* num = screen.deviceDescription[@"NSScreenNumber"];
                if (num && static_cast<CGDirectDisplayID>(num.unsignedIntValue) == ident) {
                    const NSRect vf = screen.visibleFrame;
                    const WindowRect axVisible = HostWindowMaximizeRules::cocoaVisibleFrameToAxRect(
                        primaryHeight, WindowRect{vf.origin.x, vf.origin.y, vf.size.width, vf.size.height});
                    if (axVisible.valid()) { out.visibleFrame = axVisible; matchedScreen = true; }
                    break;
                }
            }
        }
    }
    return true;
}

std::unique_ptr<HostWindowMaximizer::Backend> HostWindowMaximizer::createBackend() {
    return std::unique_ptr<HostWindowMaximizer::Backend>(new MacWindowMaximizerBackend());
}
