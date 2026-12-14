#pragma once

static int RunCaptureHost() {
    BYTE* root = static_cast<BYTE*>(VirtualAlloc(nullptr, 0x40000, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
    Require(root != nullptr, "allocate remote mock dungeon");
    *reinterpret_cast<DWORD*>(Gachinko::kRootAddress) = reinterpret_cast<DWORD>(root);
    root[Gachinko::kDataBaseOffset] = 2;
    root[Gachinko::kDataBaseOffset + 0x154] = 1;
    *reinterpret_cast<int16_t*>(root + Gachinko::kEntityOffset + Gachinko::kEntityFloorOffset) = 1;
    *reinterpret_cast<int16_t*>(root + Gachinko::kEntityOffset + Gachinko::kEntityDungeonIdOffset) = 27;
    WNDCLASSW wc{};
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.hbrBackground = static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH));
    wc.lpszClassName = L"SeedPlus.CaptureTestHost";
    wc.lpfnWndProc = [](HWND w, UINT m, WPARAM wp, LPARAM lp) -> LRESULT {
        if (m == WM_DESTROY) { PostQuitMessage(0); return 0; }
        return DefWindowProcW(w, m, wp, lp);
    };
    RegisterClassW(&wc);
    MakeClientSizedWindow(wc.lpszClassName, 100, 80, 640, 480);
    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return 0;
}

static void VerifyCrossProcessOverlay(HWND owner, const wchar_t* iniPath) {
    wchar_t exe[MAX_PATH]{};
    Require(GetModuleFileNameW(nullptr, exe, MAX_PATH) != 0, "capture host executable path");
    std::wstring cmd = L"\"" + std::wstring(exe) + L"\" --capture-host";
    STARTUPINFOW si{sizeof(si)};
    PROCESS_INFORMATION pi{};
    Require(CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, FALSE,
                          CREATE_SUSPENDED | CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi), "spawn capture host");
    HANDLE job = CreateJobObjectW(nullptr, nullptr);
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
    limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    Require(job && SetInformationJobObject(job, JobObjectExtendedLimitInformation, &limits, sizeof(limits)) &&
            AssignProcessToJobObject(job, pi.hProcess), "capture host lifetime guard");
    Require(VirtualAllocEx(pi.hProcess, reinterpret_cast<void*>(0x00B30000), 0x10000,
                          MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE) == reinterpret_cast<void*>(0x00B30000),
            "reserve remote mock root address");
    Require(ResumeThread(pi.hThread) != DWORD(-1), "start capture host");
    struct Search { DWORD pid; HWND window; } search{pi.dwProcessId, nullptr};
    ULONGLONG start = GetTickCount64();
    while (!search.window && GetTickCount64() - start < 5000) {
        EnumWindows([](HWND w, LPARAM p) -> BOOL {
            auto& s = *reinterpret_cast<Search*>(p);
            DWORD pid = 0;
            GetWindowThreadProcessId(w, &pid);
            if (pid == s.pid && IsWindowVisible(w)) { s.window = w; return FALSE; }
            return TRUE;
        }, reinterpret_cast<LPARAM>(&search));
        PumpMessages();
        Sleep(10);
    }
    Require(search.window != nullptr, "remote mock game ready");
    Gachinko::OverlayManager mgr;
    mgr.Initialize(owner, iniPath);
    auto settings = mgr.Settings();
    settings.visible = true;
    mgr.ApplySettings(settings, false);
    mgr.AttachGame(pi.dwProcessId, search.window);
    mgr.SetRemainingTurnsEnabled(true);
    Require(mgr.IsOverlayVisible() && GetParent(mgr.OverlayWindow()) == search.window,
            "overlay attached to a different process");
    SetForegroundWindow(search.window);
    PumpMessages();
    RECT hitRect{};
    GetWindowRect(mgr.OverlayWindow(), &hitRect);
    Require(WindowFromPoint(POINT{hitRect.left + 1, hitRect.top + 1}) == mgr.OverlayWindow(),
            "transparent margin remains mouse-interactive for dragging");
    VerifyWindowCapture(search.window, mgr);

    RECT label{};
    GetWindowRect(mgr.OverlayWindow(), &label);
    POINT client{0, 0};
    ClientToScreen(search.window, &client);
    SendMessageW(mgr.OverlayWindow(), WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(5, 5));
    SendMessageW(mgr.OverlayWindow(), WM_MOUSEMOVE, MK_LBUTTON,
                 MAKELPARAM(client.x + 120 + 5 - label.left, client.y + 95 + 5 - label.top));
    SendMessageW(mgr.OverlayWindow(), WM_LBUTTONUP, 0, MAKELPARAM(5, 5));
    Require(mgr.Settings().posX == 120 && mgr.Settings().posY == 95, "cross-process drag preserves coordinates");
    VerifyWindowCapture(search.window, mgr);
    mgr.Shutdown();
    PostMessageW(search.window, WM_CLOSE, 0, 0);
    start = GetTickCount64();
    while (WaitForSingleObject(pi.hProcess, 0) == WAIT_TIMEOUT && GetTickCount64() - start < 5000) {
        PumpMessages();
        Sleep(10);
    }
    Require(WaitForSingleObject(pi.hProcess, 0) == WAIT_OBJECT_0, "capture host exited cleanly");
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    CloseHandle(job);
    puts("PASS: cross-process game capture and drag, before and after movement");
}
