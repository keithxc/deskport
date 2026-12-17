// SPDX-License-Identifier: GPL-3.0-or-later
#include "hostwindowmaximizer.h"

#include <windows.h>

#include <atomic>
#include <condition_variable>
#include <mutex>
#include <thread>
#include <unordered_set>
#include <vector>

using HostWindowMaximizeRules::WinWindowCandidate;

namespace {

static constexpr UINT kMsgReconfigure = WM_APP + 1;
static constexpr UINT kMsgPause = WM_APP + 2;
static constexpr UINT kMsgStop = WM_APP + 3;
static constexpr DWORD kDwmwaCloaked = 14;

using DwmGetWindowAttributeFn = HRESULT(WINAPI*)(HWND, DWORD, PVOID, DWORD);

DwmGetWindowAttributeFn loadDwmGetWindowAttribute() {
    static DwmGetWindowAttributeFn fn = []() -> DwmGetWindowAttributeFn {
        HMODULE mod = LoadLibraryW(L"dwmapi.dll");
        if (!mod) return nullptr;
        return reinterpret_cast<DwmGetWindowAttributeFn>(GetProcAddress(mod, "DwmGetWindowAttribute"));
    }();
    return fn;
}

bool isWindowCloaked(HWND hwnd) {
    auto fn = loadDwmGetWindowAttribute();
    if (!fn) return false;
    DWORD cloaked = 0;
    return SUCCEEDED(fn(hwnd, kDwmwaCloaked, &cloaked, sizeof(cloaked))) && cloaked != 0;
}

struct MonitorLookup {
    QString targetName;
    HMONITOR matched = nullptr;
    HMONITOR primary = nullptr;
};

BOOL CALLBACK findMonitorProc(HMONITOR monitor, HDC, LPRECT, LPARAM lparam) {
    auto* lookup = reinterpret_cast<MonitorLookup*>(lparam);
    MONITORINFOEXW info{};
    info.cbSize = sizeof(info);
    if (!GetMonitorInfoW(monitor, &info)) return TRUE;
    if (info.dwFlags & MONITORINFOF_PRIMARY) lookup->primary = monitor;
    if (!lookup->targetName.isEmpty() &&
        lookup->targetName.compare(QString::fromWCharArray(info.szDevice), Qt::CaseInsensitive) == 0) {
        lookup->matched = monitor;
        return FALSE;
    }
    return TRUE;
}

HMONITOR resolveTargetMonitor(const QString& outputName) {
    MonitorLookup lookup;
    lookup.targetName = outputName.trimmed();
    EnumDisplayMonitors(nullptr, nullptr, &findMonitorProc, reinterpret_cast<LPARAM>(&lookup));
    return lookup.matched ? lookup.matched : (lookup.targetName.isEmpty() ? lookup.primary : nullptr);
}

class WinWindowMaximizerBackend final : public HostWindowMaximizer::Backend {
public:
    WinWindowMaximizerBackend() {
        m_OwnPid = GetCurrentProcessId();
        startWorker();
    }

    ~WinWindowMaximizerBackend() override {
        stop(false);
        stopWorker();
    }

    void configure(const HostWindowMaximizer::Target& target, bool enabled) override {
        {
            std::lock_guard<std::mutex> lock(m_StateMutex);
            m_PendingOutputName = target.windowsOutputName;
            m_PendingEnabled = enabled;
        }
        postToWorker(kMsgReconfigure, 0);
    }

    void pause() override {
        postToWorker(kMsgPause, 0);
    }

    void stop(bool restoreFrames) override {
        postToWorker(kMsgStop, restoreFrames ? 1 : 0);
    }

private:
    static thread_local WinWindowMaximizerBackend* s_ThreadInstance;

    static void CALLBACK winEventProc(HWINEVENTHOOK, DWORD event, HWND hwnd, LONG idObject, LONG idChild, DWORD, DWORD) {
        auto* self = s_ThreadInstance;
        if (!self || !self->m_Active || !hwnd) return;
        if (event != EVENT_OBJECT_SHOW || idObject != OBJID_WINDOW || idChild != CHILDID_SELF) return;
        self->considerWindow(hwnd);
    }

    static BOOL CALLBACK enumWindowsProc(HWND hwnd, LPARAM lparam) {
        auto* self = reinterpret_cast<WinWindowMaximizerBackend*>(lparam);
        if (self && self->m_Active) self->considerWindow(hwnd);
        return TRUE;
    }

    void startWorker() {
        std::unique_lock<std::mutex> lock(m_StartMutex);
        m_Worker = std::thread([this] { runWorker(); });
        m_StartCv.wait(lock, [this] { return m_WorkerReady; });
    }

    void stopWorker() {
        if (!m_Worker.joinable()) return;
        postToWorker(WM_QUIT, 0);
        m_Worker.join();
    }

    void postToWorker(UINT msg, WPARAM wparam) {
        DWORD tid = 0;
        {
            std::lock_guard<std::mutex> lock(m_StartMutex);
            tid = m_WorkerThreadId;
        }
        if (tid != 0) PostThreadMessageW(tid, msg, wparam, 0);
    }

    void runWorker() {
        // Force creation of the thread message queue before signaling ready.
        MSG initMsg{};
        PeekMessageW(&initMsg, nullptr, WM_USER, WM_USER, PM_NOREMOVE);
        s_ThreadInstance = this;
        {
            std::lock_guard<std::mutex> lock(m_StartMutex);
            m_WorkerThreadId = GetCurrentThreadId();
            m_WorkerReady = true;
        }
        m_StartCv.notify_all();

        MSG msg{};
        while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
            if (msg.message == kMsgReconfigure) {
                QString outputName;
                bool enabled = false;
                {
                    std::lock_guard<std::mutex> lock(m_StateMutex);
                    outputName = m_PendingOutputName;
                    enabled = m_PendingEnabled;
                }
                applyConfigureOnWorker(outputName, enabled);
            } else if (msg.message == kMsgPause) {
                m_Active = false;
                uninstallHook();
            } else if (msg.message == kMsgStop) {
                m_Active = false;
                uninstallHook();
                if (msg.wParam != 0) restoreWindowsOnWorker();
                m_MaximizedByUs.clear();
                m_SeenForLayout.clear();
            } else {
                TranslateMessage(&msg);
                DispatchMessageW(&msg);
            }
        }

        m_Active = false;
        uninstallHook();
        m_MaximizedByUs.clear();
        m_SeenForLayout.clear();
        s_ThreadInstance = nullptr;
    }

    void installHook() {
        if (m_Hook) return;
        m_Hook = SetWinEventHook(EVENT_OBJECT_SHOW, EVENT_OBJECT_SHOW, nullptr,
                                 &WinWindowMaximizerBackend::winEventProc, 0, 0,
                                 WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
    }

    void uninstallHook() {
        if (!m_Hook) return;
        UnhookWinEvent(m_Hook);
        m_Hook = nullptr;
    }

    void applyConfigureOnWorker(const QString& outputName, bool enabled) {
        if (!enabled) {
            m_Active = false;
            uninstallHook();
            return;
        }
        HMONITOR monitor = resolveTargetMonitor(outputName);
        if (!monitor) {
            m_Active = false;
            uninstallHook();
            return;
        }
        m_TargetMonitor = monitor;
        m_Active = true;
        m_SeenForLayout.clear();
        installHook();
        EnumWindows(&WinWindowMaximizerBackend::enumWindowsProc, reinterpret_cast<LPARAM>(this));
    }

    void considerWindow(HWND hwnd) {
        if (!m_Active || !m_TargetMonitor || !hwnd || !IsWindow(hwnd)) return;
        if (m_SeenForLayout.count(hwnd)) return;

        DWORD pid = 0;
        GetWindowThreadProcessId(hwnd, &pid);
        const LONG_PTR style = GetWindowLongPtrW(hwnd, GWL_STYLE);
        const LONG_PTR exStyle = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);

        WinWindowCandidate c;
        c.visible = IsWindowVisible(hwnd) != FALSE;
        c.iconic = IsIconic(hwnd) != FALSE;
        c.zoomed = IsZoomed(hwnd) != FALSE;
        c.rootOwnerless = (GetAncestor(hwnd, GA_ROOT) == hwnd) && (GetWindow(hwnd, GW_OWNER) == nullptr);
        c.ownProcess = (pid == m_OwnPid);
        c.hasMaximizeBox = (style & WS_MAXIMIZEBOX) != 0;
        c.hasThickFrame = (style & WS_THICKFRAME) != 0;
        c.isChild = (style & WS_CHILD) != 0;
        c.isToolWindow = (exStyle & WS_EX_TOOLWINDOW) != 0;
        c.isNoActivate = (exStyle & WS_EX_NOACTIVATE) != 0;
        c.cloaked = isWindowCloaked(hwnd);
        c.onTargetMonitor = (MonitorFromWindow(hwnd, MONITOR_DEFAULTTONULL) == m_TargetMonitor);

        if (!HostWindowMaximizeRules::winCandidateEligible(c)) return;
        m_SeenForLayout.insert(hwnd);
        if (m_MaximizedByUs.size() < 64) m_MaximizedByUs.insert(hwnd);
        ShowWindowAsync(hwnd, SW_MAXIMIZE);
    }

    void restoreWindowsOnWorker() {
        for (HWND hwnd : m_MaximizedByUs) {
            if (IsWindow(hwnd) && IsWindowVisible(hwnd) && IsZoomed(hwnd)) {
                ShowWindowAsync(hwnd, SW_RESTORE);
            }
        }
    }

    DWORD m_OwnPid = 0;
    std::mutex m_StartMutex;
    std::condition_variable m_StartCv;
    bool m_WorkerReady = false;
    DWORD m_WorkerThreadId = 0;
    std::thread m_Worker;

    std::mutex m_StateMutex;
    QString m_PendingOutputName;
    bool m_PendingEnabled = false;

    bool m_Active = false;
    HMONITOR m_TargetMonitor = nullptr;
    HWINEVENTHOOK m_Hook = nullptr;
    std::unordered_set<HWND> m_SeenForLayout;
    std::unordered_set<HWND> m_MaximizedByUs;
};

thread_local WinWindowMaximizerBackend* WinWindowMaximizerBackend::s_ThreadInstance = nullptr;

} // namespace

std::unique_ptr<HostWindowMaximizer::Backend> HostWindowMaximizer::createBackend() {
    return std::unique_ptr<HostWindowMaximizer::Backend>(new WinWindowMaximizerBackend());
}
