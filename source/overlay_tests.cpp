// Isolated tests for GachinkoOverlay: INI persistence, target dungeon IDs (27/28),
// layered GDI+ rendering, drag-to-move clamping & save, window tracking, and settings dialog.
// Never touches AsfPc.exe.
#define WIN32_LEAN_AND_MEAN
#include "GachinkoOverlay.h"
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

static void Require(bool ok, const char* msg) {
    if (!ok) {
        fprintf(stderr, "FAIL: %s (Win32 %lu)\n", msg, GetLastError());
        fflush(stdout);
        ExitProcess(1);
    }
}

static bool IsBeforeInZOrder(HWND front, HWND back) {
    for (HWND cur = front; cur != NULL; cur = GetWindow(cur, GW_HWNDNEXT)) {
        if (cur == back) return true;
    }
    return false;
}

static void PumpMessages() {
    MSG msg{};
    while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
}

#include "overlay_capture_test.h"

static HWND MakeClientSizedWindow(const wchar_t* clsName, int screenX, int screenY, int clientW, int clientH) {
    DWORD style = WS_OVERLAPPEDWINDOW;
    RECT rc{0, 0, clientW, clientH};
    AdjustWindowRect(&rc, style, FALSE);
    HWND w = CreateWindowExW(0, clsName, L"MockGame", style,
                             screenX, screenY, rc.right - rc.left, rc.bottom - rc.top,
                             NULL, NULL, GetModuleHandleW(NULL), NULL);
    Require(w != NULL, "create mock game window");
    ShowWindow(w, SW_SHOWNOACTIVATE);
    UpdateWindow(w);
    PumpMessages();
    return w;
}

static void ResizeClientArea(HWND w, int screenX, int screenY, int clientW, int clientH) {
    DWORD style = static_cast<DWORD>(GetWindowLongPtrW(w, GWL_STYLE));
    RECT rc{0, 0, clientW, clientH};
    AdjustWindowRect(&rc, style, GetMenu(w) != NULL);
    SetWindowPos(w, NULL, screenX, screenY, rc.right - rc.left, rc.bottom - rc.top,
                 SWP_NOZORDER | SWP_NOACTIVATE);
    PumpMessages();
}

#include "overlay_cross_process_test.h"

static int RunIsolatedRunner() {
    std::vector<wchar_t> exe(32768);
    DWORD len = GetModuleFileNameW(NULL, exe.data(), static_cast<DWORD>(exe.size()));
    if (!len || len >= exe.size()) return 1;
    std::wstring cmd = L"\"" + std::wstring(exe.data()) + L"\" --worker";

    STARTUPINFOW si{sizeof(si)};
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
    si.hStdOutput = GetStdHandle(STD_OUTPUT_HANDLE);
    si.hStdError = GetStdHandle(STD_ERROR_HANDLE);
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(NULL, &cmd[0], NULL, NULL, TRUE, CREATE_SUSPENDED | CREATE_NO_WINDOW, NULL, NULL, &si, &pi)) {
        fputs("FAIL: could not spawn isolated overlay test worker\n", stderr);
        return 1;
    }
    HANDLE job = CreateJobObjectW(NULL, NULL);
    if (job) {
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
        limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        SetInformationJobObject(job, JobObjectExtendedLimitInformation, &limits, sizeof(limits));
        AssignProcessToJobObject(job, pi.hProcess);
    }

    // Reserve 0x00B30000 in the worker before CRT initialization so 0x00B3D4C4 is guaranteed available.
    void* slot = VirtualAllocEx(pi.hProcess, reinterpret_cast<void*>(0x00B30000), 0x10000,
                                MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    bool started = (slot == reinterpret_cast<void*>(0x00B30000)) && (ResumeThread(pi.hThread) != DWORD(-1));
    DWORD code = 1;
    if (started && WaitForSingleObject(pi.hProcess, 60000) == WAIT_OBJECT_0) {
        GetExitCodeProcess(pi.hProcess, &code);
    } else {
        fputs("FAIL: isolated overlay test worker timed out or failed to reserve 0x00B30000\n", stderr);
        TerminateProcess(pi.hProcess, 1);
        WaitForSingleObject(pi.hProcess, 5000);
    }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    if (job) CloseHandle(job);
    return static_cast<int>(code);
}

int main(int argc, char** argv) {
    if (argc > 1 && strcmp(argv[1], "--capture-host") == 0) return RunCaptureHost();
    if (argc == 1) return RunIsolatedRunner();

    // 1. INI settings round-trip & validation tests
    wchar_t tempDir[MAX_PATH]{}, iniPath[MAX_PATH]{};
    Require(GetTempPathW(MAX_PATH, tempDir) > 0, "get temp path");
    swprintf_s(iniPath, L"%sSeedPlus_OverlayTest_%lu.ini", tempDir, GetCurrentProcessId());
    DeleteFileW(iniPath);

    {
        Gachinko::OverlaySettings def = Gachinko::LoadSettings(iniPath);
        Require(def.visible == true, "default visible");
        Require(def.innerColor == RGB(255, 255, 255), "default white inner color");
        Require(def.outlineColor == RGB(0, 0, 0), "default black outline color");
        Require(def.fontSize == 14, "default font size 14");
        Require(def.posX == -1 && def.posY == -1, "default position (-1, -1)");

        Gachinko::OverlaySettings custom{};
        custom.visible = false;
        custom.innerColor = RGB(0x12, 0xAB, 0xEF);
        custom.outlineColor = RGB(0x34, 0x56, 0x78);
        custom.fontSize = 26;
        custom.posX = 310;
        custom.posY = 88;
        Require(Gachinko::SaveSettings(iniPath, custom), "save custom settings");

        Gachinko::OverlaySettings loaded = Gachinko::LoadSettings(iniPath);
        Require(loaded.visible == false, "loaded visible false");
        Require(loaded.innerColor == RGB(0x12, 0xAB, 0xEF), "loaded inner hex color");
        Require(loaded.outlineColor == RGB(0x34, 0x56, 0x78), "loaded outline hex color");
        Require(loaded.fontSize == 26, "loaded font size 26");
        Require(loaded.posX == 310 && loaded.posY == 88, "loaded custom coordinates");

        // Verify exact INI section name is [GachinkoOverlay] (not [Overlay])
        Require(GetPrivateProfileIntW(L"GachinkoOverlay", L"FontSize", -1, iniPath) == 26, "saved under [GachinkoOverlay]");
        Require(GetPrivateProfileIntW(L"Overlay", L"FontSize", -1, iniPath) == -1, "not saved under [Overlay]");

        WritePrivateProfileStringW(Gachinko::kIniSectionName, L"FontSize", L"999", iniPath);
        Require(Gachinko::LoadSettings(iniPath).fontSize == Gachinko::kMaxFontSize, "clamp max font size");
        WritePrivateProfileStringW(Gachinko::kIniSectionName, L"FontSize", L"2", iniPath);
        Require(Gachinko::LoadSettings(iniPath).fontSize == Gachinko::kMinFontSize, "clamp min font size");
        DeleteFileW(iniPath);
    }

    // 2. Target dungeon detection tests (ガチンコ万歩計 = 27, 万歩の経験 = 28)
    void* slot = VirtualAlloc(reinterpret_cast<void*>(0x00B30000), 0x10000, MEM_COMMIT, PAGE_READWRITE);
    Require(slot == reinterpret_cast<void*>(0x00B30000), "commit 0x00B30000");
    BYTE* rootBuf = static_cast<BYTE*>(VirtualAlloc(NULL, 0x40000, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
    Require(rootBuf != nullptr, "alloc mock root buffer");
    *reinterpret_cast<DWORD*>(Gachinko::kRootAddress) = static_cast<DWORD>(reinterpret_cast<uintptr_t>(rootBuf));

    HANDLE selfProc = GetCurrentProcess();
    Require(!Gachinko::IsInTargetDungeon(selfProc), "empty root is not target dungeon");

    // Optional verification against real captured AsfPc.exe root dump from ガチンコ万歩計 1F if present
    HANDLE capFile = CreateFileW(L"..\\Manpokei\\captures\\entry_root.bin", GENERIC_READ, FILE_SHARE_READ,
                                 NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (capFile != INVALID_HANDLE_VALUE) {
        DWORD got = 0;
        if (ReadFile(capFile, rootBuf, 0x40000, &got, NULL) && got == 0x40000) {
            Require(Gachinko::IsInTargetDungeon(selfProc), "real captured ガチンコ万歩計 1F dump recognized");
        }
        CloseHandle(capFile);
        ZeroMemory(rootBuf, 0x40000);
    }

    auto setGameState = [&](BYTE type, BYTE valid, int16_t floor, int16_t dungeonId) {
        rootBuf[Gachinko::kDataBaseOffset] = type;
        rootBuf[Gachinko::kDataBaseOffset + 0x154] = valid;
        *reinterpret_cast<int16_t*>(rootBuf + Gachinko::kEntityOffset + Gachinko::kEntityFloorOffset) = floor;
        *reinterpret_cast<int16_t*>(rootBuf + Gachinko::kEntityOffset + Gachinko::kEntityDungeonIdOffset) = dungeonId;
    };

    setGameState(2, 1, 1, Gachinko::kDungeonIdGachinkoManpokei);
    Require(Gachinko::IsInTargetDungeon(selfProc), "dungeon 27 (ガチンコ万歩計) floor 1 is target");

    setGameState(2, 1, 99, Gachinko::kDungeonIdManpoNoKeiken);
    Require(Gachinko::IsInTargetDungeon(selfProc), "dungeon 28 (万歩の経験) floor 99 is target");

    setGameState(2, 1, 0, Gachinko::kDungeonIdGachinkoManpokei);
    Require(!Gachinko::IsInTargetDungeon(selfProc), "floor 0 (village) is excluded");

    setGameState(2, 1, 1, 15); // 白蛇島
    Require(!Gachinko::IsInTargetDungeon(selfProc), "other dungeon (15) is excluded");

    setGameState(2, 1, 1, 26);
    Require(!Gachinko::IsInTargetDungeon(selfProc), "adjacent dungeon (26) is excluded");

    setGameState(2, 1, 1, 29);
    Require(!Gachinko::IsInTargetDungeon(selfProc), "adjacent dungeon (29) is excluded");

    setGameState(1, 1, 1, Gachinko::kDungeonIdGachinkoManpokei);
    Require(!Gachinko::IsInTargetDungeon(selfProc), "invalid root type is excluded");

    // 3. Overlay lifecycle, position, drag-to-move, window follow, and settings dialog tests
    WNDCLASSW wc{};
    wc.lpfnWndProc = DefWindowProcW;
    wc.hInstance = GetModuleHandleW(NULL);
    wc.hbrBackground = static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH));
    wc.lpszClassName = L"SeedPlus.OverlayTestGame";
    RegisterClassW(&wc);

    HWND owner = CreateWindowExW(0, wc.lpszClassName, L"Owner", 0, 0, 0, 0, 0, HWND_MESSAGE, NULL, wc.hInstance, NULL);
    HWND game = MakeClientSizedWindow(wc.lpszClassName, 100, 80, 640, 480);

    Gachinko::OverlayManager mgr;
    mgr.Initialize(owner, iniPath);
    mgr.AttachGame(GetCurrentProcessId(), game);

    // RemainingTurns OFF + target dungeon -> hidden
    setGameState(2, 1, 1, Gachinko::kDungeonIdGachinkoManpokei);
    mgr.SetRemainingTurnsEnabled(false);
    Require(!mgr.IsOverlayVisible(), "hidden while RemainingTurns is disabled");

    // RemainingTurns ON + target dungeon 27 -> visible!
    mgr.SetRemainingTurnsEnabled(true);
    Require(mgr.IsOverlayVisible(), "visible when RemainingTurns enabled in ガチンコ万歩計");

    int bmpW = 0, bmpH = 0;
    mgr.BitmapSize(bmpW, bmpH);
    Require(bmpW > 80 && bmpH > 12, "rendered Meiryo UI text bitmap has valid size");

    HWND ov = mgr.OverlayWindow();
    Require(IsWindow(ov) != FALSE, "overlay HWND created");
    Require(GetParent(ov) == game && GetAncestor(ov, GA_ROOT) == game,
            "overlay belongs to captured game window");
    Require((GetWindowLongPtrW(ov, GWL_STYLE) & (WS_CHILD | WS_POPUP)) == WS_CHILD,
            "overlay is a child, not a separate capture source");
    Require((GetWindowLongPtrW(ov, GWL_EXSTYLE) & WS_EX_TOPMOST) == 0,
            "overlay does not float over unrelated applications");
    Require(SendMessageW(ov, WM_MOUSEACTIVATE, reinterpret_cast<WPARAM>(ov), MAKELPARAM(HTCLIENT, WM_LBUTTONDOWN)) == MA_NOACTIVATE,
            "clicking overlay does not steal focus (MA_NOACTIVATE)");

    // Check default top-right placement relative to game client area
    POINT clientTL{0, 0};
    ClientToScreen(game, &clientTL);
    RECT ovRect{};
    GetWindowRect(ov, &ovRect);
    Require(ovRect.left == clientTL.x + (640 - bmpW - Gachinko::kDefaultRightMargin), "default right-aligned X");
    Require(ovRect.top == clientTL.y + Gachinko::kDefaultTopBaseY, "default top Y under HUD");

    VerifyWindowCapture(game, mgr);

    // Leaving dungeon (floor -> 0) hides overlay; entering 万歩の経験 (28) shows it again
    setGameState(2, 1, 0, Gachinko::kDungeonIdGachinkoManpokei);
    mgr.Refresh();
    Require(!mgr.IsOverlayVisible(), "hidden when returning to village (floor 0)");

    setGameState(2, 1, 3, Gachinko::kDungeonIdManpoNoKeiken);
    mgr.Refresh();
    Require(mgr.IsOverlayVisible(), "visible in 万歩の経験 (dungeon 28)");

    // Window move tracking
    ResizeClientArea(game, 160, 130, 640, 480);
    mgr.Refresh();
    POINT movedTL{0, 0};
    ClientToScreen(game, &movedTL);
    GetWindowRect(ov, &ovRect);
    Require(ovRect.left == movedTL.x + (640 - bmpW - Gachinko::kDefaultRightMargin) &&
            ovRect.top == movedTL.y + Gachinko::kDefaultTopBaseY,
            "overlay follows game window movement");

    // Minimize hides overlay, restore brings it back
    ShowWindow(game, SW_MINIMIZE);
    PumpMessages();
    mgr.Refresh();
    Require(!mgr.IsOverlayVisible(), "hidden while game window is minimized");
    ShowWindow(game, SW_RESTORE);
    PumpMessages();
    mgr.Refresh();
    Require(mgr.IsOverlayVisible(), "restored when game window is unminimized");

    // Drag-to-move inside client bounds + persistence to INI
    GetWindowRect(ov, &ovRect);
    SendMessageW(ov, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(10, 8));
    // Drag target local position to (120, 95) inside 640x480 client
    int targetScreenX = movedTL.x + 120 + 10;
    int targetScreenY = movedTL.y + 95 + 8;
    SendMessageW(ov, WM_MOUSEMOVE, MK_LBUTTON, MAKELPARAM(targetScreenX - ovRect.left, targetScreenY - ovRect.top));
    SendMessageW(ov, WM_LBUTTONUP, 0, MAKELPARAM(10, 8));
    PumpMessages();

    GetWindowRect(ov, &ovRect);
    Require(ovRect.left == movedTL.x + 120 && ovRect.top == movedTL.y + 95, "dragged overlay moved to exact target");
    Require(mgr.Settings().posX == 120 && mgr.Settings().posY == 95, "drag updated in-memory coordinates");
    Gachinko::OverlaySettings savedAfterDrag = Gachinko::LoadSettings(iniPath);
    Require(savedAfterDrag.posX == 120 && savedAfterDrag.posY == 95, "drag persisted coordinates to SeedPlus.ini");

    VerifyWindowCapture(game, mgr);

    // Extreme drag outside client bounds clamps cleanly inside [0..cw-w, 0..ch-h]
    GetWindowRect(ov, &ovRect);
    SendMessageW(ov, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(5, 5));
    SendMessageW(ov, WM_MOUSEMOVE, MK_LBUTTON, MAKELPARAM(-5000, 5000));
    SendMessageW(ov, WM_LBUTTONUP, 0, MAKELPARAM(5, 5));
    PumpMessages();
    Require(mgr.Settings().posX == 0 && mgr.Settings().posY == 480 - bmpH, "drag clamps inside game client bounds");

    // Proportional scaling on 1280x960 client resize
    Gachinko::OverlaySettings fixedPos = mgr.Settings();
    fixedPos.posX = 200;
    fixedPos.posY = 100;
    mgr.ApplySettings(fixedPos, true);
    ResizeClientArea(game, 160, 130, 1280, 960);
    mgr.Refresh();
    POINT scaledTL{0, 0};
    ClientToScreen(game, &scaledTL);
    GetWindowRect(ov, &ovRect);
    Require(ovRect.left == scaledTL.x + 400 && ovRect.top == scaledTL.y + 200, "proportional scaling on 2x client resize");
    ResizeClientArea(game, 160, 130, 640, 480);
    mgr.Refresh();

    // Menu pulldown (#32768) Z-order test: overlay must stay strictly BEHIND open menu popups
    // and remain the top child, even across repeated timer Refresh() calls.
    {
        SetWindowPos(ov, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        SetWindowPos(game, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        HMENU testPopup = CreatePopupMenu();
        AppendMenuW(testPopup, MF_STRING, 4001, L"Menu Overlap Check");
        SetPropW(owner, L"Mgr", reinterpret_cast<HANDLE>(&mgr));
        SetPropW(owner, L"Game", reinterpret_cast<HANDLE>(game));
        static bool menuVerified = false;
        menuVerified = false;
        SetTimer(owner, 9010, 30, [](HWND h, UINT, UINT_PTR id, DWORD) {
            KillTimer(h, id);
            auto* m = reinterpret_cast<Gachinko::OverlayManager*>(GetPropW(h, L"Mgr"));
            HWND g = reinterpret_cast<HWND>(GetPropW(h, L"Game"));
            PumpMessages();
            // Simulate multiple 100ms timer refreshes while the menu pulldown is open
            for (int i = 0; i < 5; ++i) m->Refresh();
            HWND menuWnd = FindWindowW(L"#32768", NULL);
            Require(menuWnd != NULL && IsWindowVisible(menuWnd), "menu popup #32768 visible");
            HWND ovWnd = m->OverlayWindow();
            Require(GetParent(ovWnd) == g && GetWindow(g, GW_CHILD) == ovWnd,
                    "overlay remains the top child while menu is open");
            Require(IsBeforeInZOrder(menuWnd, g), "menu pulldown is above the game and its child overlay");
            menuVerified = true;
            PostMessageW(g, WM_CANCELMODE, 0, 0);
        });
        POINT mp{200, 150};
        TrackPopupMenuEx(testPopup, TPM_LEFTALIGN, mp.x, mp.y, game, NULL);
        DestroyMenu(testPopup);
        Require(menuVerified, "menu Z-order verification executed");
    }

    // Restart + enable RemainingTurns while menu is closing test (without opening settings dialog!)
    {
        Gachinko::OverlayManager restartedMgr;
        restartedMgr.Initialize(owner, iniPath);
        restartedMgr.AttachGame(GetCurrentProcessId(), game);
        Require(restartedMgr.Settings().visible, "restarted manager loaded Visible=1 from [GachinkoOverlay]");
        Require(!restartedMgr.IsOverlayVisible(), "initially hidden before RemainingTurns enabled");

        // Enable RemainingTurns while a menu popup is still active (exact moment of menu click!)
        HMENU turnPopup = CreatePopupMenu();
        AppendMenuW(turnPopup, MF_STRING, 4002, L"残りターン固定");
        SetPropW(owner, L"RestartedMgr", reinterpret_cast<HANDLE>(&restartedMgr));
        SetTimer(owner, 9011, 20, [](HWND h, UINT, UINT_PTR id, DWORD) {
            KillTimer(h, id);
            auto* rm = reinterpret_cast<Gachinko::OverlayManager*>(GetPropW(h, L"RestartedMgr"));
            HWND g = reinterpret_cast<HWND>(GetPropW(h, L"Game"));
            rm->SetRemainingTurnsEnabled(true);
            HWND rOv = rm->OverlayWindow();
            Require(rOv != NULL && rm->IsOverlayVisible(), "overlay immediately visible upon enabling RemainingTurns");
            Require(GetParent(rOv) == g && GetWindow(g, GW_CHILD) == rOv,
                    "newly created overlay is the top child without opening settings");
            PostMessageW(g, WM_CANCELMODE, 0, 0);
        });
        TrackPopupMenuEx(turnPopup, TPM_LEFTALIGN, 200, 150, game, NULL);
        DestroyMenu(turnPopup);
        restartedMgr.Refresh();
        Require(restartedMgr.IsOverlayVisible() &&
                GetParent(restartedMgr.OverlayWindow()) == game &&
                GetWindow(game, GW_CHILD) == restartedMgr.OverlayWindow(),
                "overlay stays the visible top child after menu closes without opening settings dialog");
        restartedMgr.Shutdown();
    }

    // Settings dialog test 1: Modeless topmost behavior - never slips behind game window,
    // re-selecting OpenSettingsDialog brings it back to the front, and Reset Position + Cancel restores prior position.
    mgr.OpenSettingsDialog();
    PumpMessages();
    HWND dlg = mgr.SettingsWindow();
    Require(dlg != NULL && IsWindow(dlg) && IsWindowVisible(dlg), "settings dialog opened modelessly");
    Require((GetWindowLongPtrW(dlg, GWL_EXSTYLE) & WS_EX_TOPMOST) != 0, "settings dialog created topmost above game");
    Require(IsBeforeInZOrder(dlg, game) && GetParent(ov) == game,
            "settings dialog is above the game and its child overlay");

    // Simulate clicking/bringing the game window to top while settings dialog is open
    BringWindowToTop(game);
    SetForegroundWindow(game);
    PumpMessages();
    mgr.Refresh();
    Require((GetWindowLongPtrW(dlg, GWL_EXSTYLE) & WS_EX_TOPMOST) != 0 && IsBeforeInZOrder(dlg, game),
            "settings dialog never slips behind game window when game is clicked");

    // Simulate switching to an unrelated foreground window (demotes dialog), then re-selecting menu item
    HWND unrelated = MakeClientSizedWindow(wc.lpszClassName, 220, 180, 300, 200);
    BringWindowToTop(unrelated);
    SetForegroundWindow(unrelated);
    PumpMessages();
    SetWindowPos(dlg, HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    mgr.OpenSettingsDialog(); // Re-selecting "残りターン固定の表示設定..." from menu
    PumpMessages();
    Require(mgr.SettingsWindow() == dlg, "re-selecting menu reuses open settings dialog");
    Require((GetWindowLongPtrW(dlg, GWL_EXSTYLE) & WS_EX_TOPMOST) != 0 && IsBeforeInZOrder(dlg, game),
            "re-selecting menu brings settings dialog back in front of game");
    DestroyWindow(unrelated);

    SendMessageW(dlg, WM_COMMAND, MAKEWPARAM(3106, BN_CLICKED), 0); // Reset Position
    SendMessageW(dlg, WM_COMMAND, MAKEWPARAM(IDCANCEL, BN_CLICKED), 0);
    PumpMessages();
    Require(mgr.SettingsWindow() == NULL, "Cancel closed settings dialog");
    Require(mgr.Settings().posX == 200 && mgr.Settings().posY == 100, "Cancel after Reset Position restores prior position");

    // Settings dialog test 2: Update font size & hide toggle + OK saves to INI and hides overlay
    mgr.OpenSettingsDialog();
    dlg = mgr.SettingsWindow();
    Require(dlg != NULL && IsWindow(dlg), "reopened settings dialog");
    CheckDlgButton(dlg, 3101, BST_UNCHECKED);
    SendMessageW(dlg, WM_COMMAND, MAKEWPARAM(3101, BN_CLICKED), 0);
    SetDlgItemInt(dlg, 3104, 22, FALSE);
    SendMessageW(dlg, WM_COMMAND, MAKEWPARAM(IDOK, BN_CLICKED), 0);
    PumpMessages();
    Require(!mgr.Settings().visible && mgr.Settings().fontSize == 22, "OK applies visibility=false and fontSize=22");
    Require(!mgr.IsOverlayVisible(), "overlay hidden immediately when visibility unchecked");
    Require(!Gachinko::LoadSettings(iniPath).visible && Gachinko::LoadSettings(iniPath).fontSize == 22,
            "settings dialog persisted changes to INI");

    // Settings dialog test 3: Stays in front of game even when RemainingTurns / overlay is OFF,
    // and CloseDialogsForExit cleanly closes it when game exits.
    mgr.SetRemainingTurnsEnabled(false);
    mgr.OpenSettingsDialog();
    dlg = mgr.SettingsWindow();
    Require(dlg != NULL && IsBeforeInZOrder(dlg, game), "settings dialog stays in front of game even when overlay is hidden");
    mgr.CloseDialogsForExit();
    Require(mgr.SettingsWindow() == NULL, "CloseDialogsForExit closed settings dialog cleanly");

    // Replacing/destroying the parent must release drag capture and recreate the
    // label under the new game, without losing persisted settings.
    Gachinko::OverlaySettings visibleSettings = mgr.Settings();
    visibleSettings.visible = true;
    mgr.ApplySettings(visibleSettings, false);
    mgr.SetRemainingTurnsEnabled(true);
    HWND nextGame = MakeClientSizedWindow(wc.lpszClassName, 120, 100, 640, 480);
    SendMessageW(mgr.OverlayWindow(), WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(5, 5));
    mgr.AttachGame(GetCurrentProcessId(), nextGame);
    mgr.Refresh();
    Require(mgr.IsOverlayVisible() && GetParent(mgr.OverlayWindow()) == nextGame,
            "reattach during drag recreates child under new game");
    Require(GetCapture() == NULL, "reattach releases capture");
    DestroyWindow(nextGame);
    PumpMessages();
    Require(!mgr.IsOverlayVisible(), "destroying game destroys child overlay");
    mgr.AttachGame(GetCurrentProcessId(), game);
    mgr.Refresh();
    Require(mgr.IsOverlayVisible() && GetParent(mgr.OverlayWindow()) == game,
            "overlay recovers after parent destruction");
    mgr.Shutdown();
    DestroyWindow(game);
    VerifyCrossProcessOverlay(owner, iniPath);
    DestroyWindow(owner);
    VirtualFree(rootBuf, 0, MEM_RELEASE);
    VirtualFree(slot, 0, MEM_RELEASE);
    DeleteFileW(iniPath);

    puts("PASS: INI persistence, target dungeon IDs (27/28 & floor>0), GDI+ layered overlay, non-activating drag+clamp, window tracking, and settings dialog");
    return 0;
}
