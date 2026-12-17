// SPDX-License-Identifier: GPL-3.0-or-later
#include "hostwindowmaximizer.h"

#import <AppKit/AppKit.h>
#import <ApplicationServices/ApplicationServices.h>
#import <CoreGraphics/CoreGraphics.h>
#import <Foundation/Foundation.h>

#include <atomic>
#include <condition_variable>
#include <mutex>
#include <unordered_map>
#include <vector>

using HostWindowMaximizeRules::MacWindowCandidate;
using WindowRect = HostWindowMaximizeRules::Rect;

namespace {

static constexpr float kAxTimeoutSeconds = 0.08f;
static constexpr double kSlowAppCooldownSeconds = 5.0;
static constexpr size_t kMaxSavedFrames = 64;
static const CFStringRef kAxFullScreenAttr = CFSTR("AXFullScreen");
static const CFStringRef kAxEnhancedUIAttr = CFSTR("AXEnhancedUserInterface");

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
    if (CFGetTypeID(value) != CFStringGetTypeID()) {
        CFRelease(value);
        return false;
    }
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
        WindowRect bounds{cg.origin.x, cg.origin.y, cg.size.width, cg.size.height};
        if (HostWindowMaximizeRules::windowBelongsToDisplay(frame, bounds)) return true;
    }
    return false;
}

struct SavedFrame {
    pid_t pid = 0;
    AXUIElementRef window = nullptr;
    WindowRect originalFrame;
};

struct ObserverEntry {
    AXObserverRef observer = nullptr;
    AXUIElementRef app = nullptr;
};

class MacWindowMaximizerBackend final : public HostWindowMaximizer::Backend {
public:
    MacWindowMaximizerBackend() {
        m_OwnPid = getpid();
        m_Alive = std::make_shared<std::atomic<bool>>(true);
        startWorker();
    }

    ~MacWindowMaximizerBackend() override {
        m_Alive->store(false);
        stop(false);
        stopWorker();
    }

    void configure(const HostWindowMaximizer::Target& target, bool enabled) override {
        HostWindowMaximizer::Target copy = target;
        performOnWorker([this, copy, enabled] { applyConfigureOnWorker(copy, enabled); });
    }
    void pause() override {
        performOnWorker([this] { m_Active = false; detachWorkspaceObservers(); detachAllAxObservers(); });
    }
    void stop(bool restoreFrames) override {
        performOnWorker([this, restoreFrames] {
            m_Active = false;
            detachWorkspaceObservers();
            detachAllAxObservers();
            if (restoreFrames) restoreSavedFramesOnWorker();
            clearSavedFrames();
            clearFittedWindows();
            m_CooldownUntil.clear();
        });
    }

private:
    static void axCallback(AXObserverRef, AXUIElementRef element, CFStringRef notification, void* refcon) {
        auto* self = static_cast<MacWindowMaximizerBackend*>(refcon);
        if (!self || !element || !self->m_Active) return;
        if (CFEqual(notification, kAXWindowCreatedNotification)) {
            self->scheduleDelayedWindowCheck(element);
        }
    }

    void startWorker() {
        std::unique_lock<std::mutex> lock(m_StartMutex);
        m_WorkerThread = [[NSThread alloc] initWithBlock:^{
            @autoreleasepool {
                CFRunLoopRef loop = CFRunLoopGetCurrent();
                CFRetain(loop);
                // Keep the worker CFRunLoop alive until explicitly stopped.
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
                    @autoreleasepool {
                        CFRunLoopRunInMode(kCFRunLoopDefaultMode, 1.0, true);
                    }
                }
                detachWorkspaceObservers();
                detachAllAxObservers();
                clearSavedFrames();
                clearFittedWindows();
                CFRunLoopRemoveSource(loop, keepAlive, kCFRunLoopDefaultMode);
                CFRelease(keepAlive);
                CFRelease(loop);
                {
                    std::lock_guard<std::mutex> exitLock(m_StartMutex);
                    m_RunLoop = nullptr;
                    m_KeepAliveSource = nullptr;
                    m_WorkerExited = true;
                }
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
        {
            std::lock_guard<std::mutex> lock(m_StartMutex);
            loop = m_RunLoop;
            if (loop) CFRetain(loop);
        }
        if (loop) {
            CFRunLoopStop(loop);
            CFRunLoopWakeUp(loop);
            CFRelease(loop);
        }
        std::unique_lock<std::mutex> lock(m_StartMutex);
        m_StartCv.wait(lock, [this] { return m_WorkerExited; });
        m_WorkerThread = nil;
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
        CFRunLoopPerformBlock(loop, kCFRunLoopDefaultMode, ^{
            @autoreleasepool {
                (*fn)();
            }
        });
        CFRunLoopWakeUp(loop);
        CFRelease(loop);
    }

    void applyConfigureOnWorker(const HostWindowMaximizer::Target& target, bool enabled) {
        if (!enabled || !target.displayBounds.valid() || !target.visibleFrame.valid()) {
            m_Active = false;
            detachWorkspaceObservers();
            detachAllAxObservers();
            return;
        }
        if (!AXIsProcessTrusted()) {
            m_Active = false;
            return;
        }
        m_Target = target;
        m_Active = true;
        ++m_LayoutGeneration;
        clearFittedWindows();
        attachWorkspaceObservers();
        sweepRunningAppsOnWorker();
    }

    void attachWorkspaceObservers() {
        if (m_WorkspaceObserversAttached) return;
        m_WorkspaceObserversAttached = true;
        NSNotificationCenter* center = [[NSWorkspace sharedWorkspace] notificationCenter];
        NSOperationQueue* queue = [[NSOperationQueue alloc] init];
        queue.maxConcurrentOperationCount = 1;
        m_WorkspaceQueue = queue;

        auto alive = m_Alive;
        auto watchPid = [this, alive](NSNotification* note, bool terminated) {
            if (!alive->load()) return;
            NSRunningApplication* app = note.userInfo[NSWorkspaceApplicationKey];
            if (!app) return;
            const pid_t pid = app.processIdentifier;
            const bool regular = (app.activationPolicy == NSApplicationActivationPolicyRegular);
            performOnWorker([this, alive, pid, regular, terminated] {
                if (!alive->load()) return;
                if (terminated) {
                    detachAxObserver(pid);
                    m_CooldownUntil.erase(pid);
                    return;
                }
                if (!m_Active || !regular || pid == m_OwnPid || pid <= 0) return;
                attachAxObserver(pid);
                sweepPidOnWorker(pid);
            });
        };

        m_WorkspaceTokens = @[
            [center addObserverForName:NSWorkspaceDidLaunchApplicationNotification object:nil queue:queue
                            usingBlock:^(NSNotification* n) { watchPid(n, false); }],
            [center addObserverForName:NSWorkspaceDidActivateApplicationNotification object:nil queue:queue
                            usingBlock:^(NSNotification* n) { watchPid(n, false); }],
            [center addObserverForName:NSWorkspaceDidUnhideApplicationNotification object:nil queue:queue
                            usingBlock:^(NSNotification* n) { watchPid(n, false); }],
            [center addObserverForName:NSWorkspaceDidTerminateApplicationNotification object:nil queue:queue
                            usingBlock:^(NSNotification* n) { watchPid(n, true); }],
        ];
    }

    void detachWorkspaceObservers() {
        if (!m_WorkspaceObserversAttached) return;
        m_WorkspaceObserversAttached = false;
        NSNotificationCenter* center = [[NSWorkspace sharedWorkspace] notificationCenter];
        for (id token in m_WorkspaceTokens) {
            [center removeObserver:token];
        }
        m_WorkspaceTokens = nil;
        [m_WorkspaceQueue cancelAllOperations];
        [m_WorkspaceQueue waitUntilAllOperationsAreFinished];
        m_WorkspaceQueue = nil;
    }

    void attachAxObserver(pid_t pid) {
        if (pid <= 0 || pid == m_OwnPid || m_Observers.count(pid)) return;
        AXObserverRef observer = nullptr;
        if (AXObserverCreate(pid, &MacWindowMaximizerBackend::axCallback, &observer) != kAXErrorSuccess || !observer) return;
        AXUIElementRef app = AXUIElementCreateApplication(pid);
        if (!app) { CFRelease(observer); return; }
        AXUIElementSetMessagingTimeout(app, kAxTimeoutSeconds);
        const AXError err = AXObserverAddNotification(observer, app, kAXWindowCreatedNotification, this);
        if (err != kAXErrorSuccess && err != kAXErrorNotificationAlreadyRegistered) {
            CFRelease(app); CFRelease(observer); return;
        }
        CFRunLoopAddSource(CFRunLoopGetCurrent(), AXObserverGetRunLoopSource(observer), kCFRunLoopDefaultMode);
        m_Observers[pid] = ObserverEntry{observer, app};
    }

    void detachAxObserver(pid_t pid) {
        auto it = m_Observers.find(pid);
        if (it == m_Observers.end()) return;
        CFRunLoopRemoveSource(CFRunLoopGetCurrent(), AXObserverGetRunLoopSource(it->second.observer), kCFRunLoopDefaultMode);
        AXObserverRemoveNotification(it->second.observer, it->second.app, kAXWindowCreatedNotification);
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

    void scheduleDelayedWindowCheck(AXUIElementRef window) {
        CFRetain(window);
        const uint64_t generation = m_LayoutGeneration;
        CFRunLoopRef loop = CFRunLoopGetCurrent();
        CFRetain(loop);
        auto alive = m_Alive;
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 120 * NSEC_PER_MSEC), dispatch_get_global_queue(QOS_CLASS_UTILITY, 0), ^{
            if (!alive->load()) {
                CFRelease(window);
                CFRelease(loop);
                return;
            }
            CFRunLoopPerformBlock(loop, kCFRunLoopDefaultMode, ^{
                @autoreleasepool {
                    if (alive->load() && m_Active && generation == m_LayoutGeneration && AXIsProcessTrusted()) {
                        pid_t pid = 0;
                        if (AXUIElementGetPid(window, &pid) == kAXErrorSuccess && pid > 0 && pid != m_OwnPid) {
                            AXUIElementRef app = AXUIElementCreateApplication(pid);
                            if (app) {
                                AXUIElementSetMessagingTimeout(app, kAxTimeoutSeconds);
                                considerWindowOnWorker(pid, app, window, true);
                                CFRelease(app);
                            }
                        }
                    }
                    CFRelease(window);
                }
            });
            CFRunLoopWakeUp(loop);
            CFRelease(loop);
        });
    }

    void sweepRunningAppsOnWorker() {
        if (!m_Active || !AXIsProcessTrusted()) return;
        NSArray<NSRunningApplication*>* apps = [[NSWorkspace sharedWorkspace] runningApplications];
        for (NSRunningApplication* app in apps) {
            if (!m_Active) break;
            if (app.activationPolicy != NSApplicationActivationPolicyRegular) continue;
            const pid_t pid = app.processIdentifier;
            if (pid <= 0 || pid == m_OwnPid) continue;
            attachAxObserver(pid);
            if (app.hidden) continue;
            sweepPidOnWorker(pid);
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
        const double elapsed = CFAbsoluteTimeGetCurrent() - started;
        if (err == kAXErrorCannotComplete || elapsed > 0.15) {
            markPidSlow(pid);
            if (windowsValue) CFRelease(windowsValue);
            CFRelease(app);
            return;
        }
        if (err == kAXErrorSuccess && windowsValue && CFGetTypeID(windowsValue) == CFArrayGetTypeID()) {
            CFArrayRef windows = static_cast<CFArrayRef>(windowsValue);
            const CFIndex count = std::min<CFIndex>(CFArrayGetCount(windows), 32);
            for (CFIndex i = 0; i < count && m_Active; ++i) {
                AXUIElementRef win = static_cast<AXUIElementRef>(CFArrayGetValueAtIndex(windows, i));
                if (!win) continue;
                considerWindowOnWorker(pid, app, win, true);
            }
        }
        if (windowsValue) CFRelease(windowsValue);
        CFRelease(app);
    }

    void considerWindowOnWorker(pid_t pid, AXUIElementRef app, AXUIElementRef window, bool regularApp) {
        if (!m_Active || isWindowFitted(window) || isPidOnCooldown(pid)) return;
        AXUIElementSetMessagingTimeout(window, kAxTimeoutSeconds);

        const CFAbsoluteTime started = CFAbsoluteTimeGetCurrent();
        MacWindowCandidate c;
        c.regularApp = regularApp;
        c.ownProcess = (pid == m_OwnPid);

        CFStringRef role = nullptr;
        if (copyStringAttr(window, kAXRoleAttribute, role)) {
            c.isWindowRole = CFEqual(role, kAXWindowRole);
            CFRelease(role);
        }
        if (!c.isWindowRole) return;

        CFStringRef subrole = nullptr;
        if (copyStringAttr(window, kAXSubroleAttribute, subrole)) {
            c.isStandardSubrole = CFEqual(subrole, kAXStandardWindowSubrole);
            CFRelease(subrole);
        }
        if (!c.isStandardSubrole) return;

        copyBoolAttr(window, kAXMinimizedAttribute, c.minimized);
        copyBoolAttr(window, kAxFullScreenAttr, c.fullScreen);
        c.positionSettable = isAttrSettable(window, kAXPositionAttribute);
        c.sizeSettable = isAttrSettable(window, kAXSizeAttribute);
        inspectButton(window, kAXZoomButtonAttribute, c.hasZoomButton, c.zoomButtonEnabled);
        inspectButton(window, kAXFullScreenButtonAttribute, c.hasFullScreenButton, c.fullScreenButtonEnabled);
        if (!readWindowRect(window, c.frame)) {
            if (CFAbsoluteTimeGetCurrent() - started > 0.15) markPidSlow(pid);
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
        if (CFAbsoluteTimeGetCurrent() - started > 0.15) markPidSlow(pid);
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
    bool m_WorkspaceObserversAttached = false;
    NSArray* m_WorkspaceTokens = nil;
    NSOperationQueue* m_WorkspaceQueue = nil;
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

    // Default visibleFrame fallback to displayBounds if NSScreen hasn't synced yet.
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
        if (primaryHeight <= 0.0 && screens.count > 0) {
            primaryHeight = screens.firstObject.frame.size.height;
        }
        if (primaryHeight > 0.0) {
            for (NSScreen* screen in screens) {
                NSNumber* num = screen.deviceDescription[@"NSScreenNumber"];
                if (num && static_cast<CGDirectDisplayID>(num.unsignedIntValue) == ident) {
                    const NSRect vf = screen.visibleFrame;
                    const WindowRect axVisible = HostWindowMaximizeRules::cocoaVisibleFrameToAxRect(
                        primaryHeight, WindowRect{vf.origin.x, vf.origin.y, vf.size.width, vf.size.height});
                    if (axVisible.valid()) {
                        out.visibleFrame = axVisible;
                        matchedScreen = true;
                    }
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
