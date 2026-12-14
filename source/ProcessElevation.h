#pragma once
#include <windows.h>
#include <shellapi.h>

inline bool ReadProcessElevation(DWORD pid, bool& elevated) {
    HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!process) return false;
    HANDLE token = NULL;
    bool ok = false;
    if (OpenProcessToken(process, TOKEN_QUERY, &token)) {
        TOKEN_ELEVATION value{};
        DWORD size = 0;
        ok = GetTokenInformation(token, TokenElevation, &value, sizeof(value), &size) != FALSE;
        if (ok) elevated = value.TokenIsElevated != 0;
        CloseHandle(token);
    }
    CloseHandle(process);
    return ok;
}

inline bool NeedsElevation(bool ownKnown, bool ownElevated, bool gameKnown, bool gameElevated) {
    return ownKnown && !ownElevated && gameKnown && gameElevated;
}

inline DWORD RelaunchElevated(HWND owner, DWORD targetPid = 0) {
    wchar_t executable[32768];
    DWORD length = GetModuleFileNameW(NULL, executable, ARRAYSIZE(executable));
    if (!length) return GetLastError();
    if (length >= ARRAYSIZE(executable)) return ERROR_INSUFFICIENT_BUFFER;
    SHELLEXECUTEINFOW launch{sizeof(launch)};
    launch.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_NOASYNC | SEE_MASK_FLAG_NO_UI;
    launch.hwnd = owner;
    launch.lpVerb = L"runas";
    launch.lpFile = executable;
    wchar_t parameters[64]{};
    if (targetPid) {
        wsprintfW(parameters, L"--game-pid %lu", targetPid);
        launch.lpParameters = parameters;
    }
    launch.nShow = SW_SHOWNORMAL;
    if (!ShellExecuteExW(&launch)) return GetLastError();
    if (launch.hProcess) CloseHandle(launch.hProcess);
    return ERROR_SUCCESS;
}
