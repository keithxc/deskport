// Console subsystem launcher for DeskPort on Windows (installed as bin/deskport.exe).
// Ensures PowerShell, cmd.exe, Windows Terminal, WezTerm, and Windows OpenSSH
// wait synchronously, inherit console/pipe stdio handles, and receive the exact exit code.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <cstdio>
#include <string>

namespace {

std::wstring quoteArg(const wchar_t* arg) {
    if (!arg || !*arg) return L"\"\"";
    bool needsQuotes = false;
    for (const wchar_t* p = arg; *p; ++p) {
        if (*p == L' ' || *p == L'\t' || *p == L'"') {
            needsQuotes = true;
            break;
        }
    }
    if (!needsQuotes) return std::wstring(arg);
    std::wstring out = L"\"";
    size_t backslashes = 0;
    for (const wchar_t* p = arg; *p; ++p) {
        if (*p == L'\\') {
            ++backslashes;
        } else if (*p == L'"') {
            out.append(backslashes * 2 + 1, L'\\');
            out.push_back(L'"');
            backslashes = 0;
        } else {
            if (backslashes) {
                out.append(backslashes, L'\\');
                backslashes = 0;
            }
            out.push_back(*p);
        }
    }
    if (backslashes) out.append(backslashes * 2, L'\\');
    out.push_back(L'"');
    return out;
}

std::wstring resolveTargetExe() {
    wchar_t selfPath[MAX_PATH * 4] {};
    const DWORD len = GetModuleFileNameW(nullptr, selfPath, DWORD(sizeof(selfPath) / sizeof(wchar_t)));
    if (len == 0) return L"DeskPort.exe";
    std::wstring dir(selfPath, len);
    const size_t slash = dir.find_last_of(L"\\/");
    dir = (slash == std::wstring::npos) ? L"." : dir.substr(0, slash);

    // Prefer ..\DeskPort.exe when located in <install>\bin\deskport.exe.
    const size_t parentSlash = dir.find_last_of(L"\\/");
    if (parentSlash != std::wstring::npos) {
        const std::wstring parentExe = dir.substr(0, parentSlash) + L"\\DeskPort.exe";
        if (GetFileAttributesW(parentExe.c_str()) != INVALID_FILE_ATTRIBUTES) return parentExe;
    }
    return dir + L"\\DeskPort.exe";
}

} // namespace

int wmain(int argc, wchar_t** argv) {
    const std::wstring target = resolveTargetExe();
    std::wstring cmdLine = quoteArg(target.c_str());
    for (int i = 1; i < argc; ++i) {
        cmdLine.push_back(L' ');
        cmdLine += quoteArg(argv[i]);
    }

    STARTUPINFOW si {};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
    si.hStdOutput = GetStdHandle(STD_OUTPUT_HANDLE);
    si.hStdError = GetStdHandle(STD_ERROR_HANDLE);

    PROCESS_INFORMATION pi {};
    // Detach only when invoked with zero arguments (ordinary GUI launch).
    const bool cliMode = argc > 1;
    std::wstring mutableCmd = cmdLine;
    if (!CreateProcessW(target.c_str(), mutableCmd.data(), nullptr, nullptr,
                        cliMode ? TRUE : FALSE, 0, nullptr, nullptr,
                        cliMode ? &si : nullptr, &pi)) {
        std::fwprintf(stderr, L"Failed to launch %ls (Windows error %lu).\n",
                      target.c_str(), GetLastError());
        return 1;
    }

    if (!cliMode) {
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
        return 0;
    }

    // Ignore Ctrl+C in the shim so DeskPort.exe handles graceful terminal restore.
    SetConsoleCtrlHandler(nullptr, TRUE);
    WaitForSingleObject(pi.hProcess, INFINITE);
    DWORD exitCode = 1;
    GetExitCodeProcess(pi.hProcess, &exitCode);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return int(exitCode);
}
