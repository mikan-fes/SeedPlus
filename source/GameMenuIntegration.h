#pragma once
#include "GameMenuProtocol.h"

// All callbacks execute in this EXE. No DLL or code is injected for menu handling.
class GameMenuIntegration {
    HANDLE process_ = NULL;
    HANDLE exitWait_ = NULL;
    DWORD pid_ = 0;
    HWND owner_ = NULL, game_ = NULL;
    HMENU bar_ = NULL, popup_ = NULL;
    HWINEVENTHOOK hook_ = NULL;
    UINT command_ = 0, fixedCommand_ = 0, exitCommand_ = 0, turnsCommand_ = 0, overlaySettingsCommand_ = 0;
    bool turnsEnabled_ = false;
    int selectedMode_ = 2;
    bool createdBar_ = false;
    inline static GameMenuIntegration* active_ = nullptr;

    static void CALLBACK OnProcessExited(void* context, BOOLEAN) {
        auto* self = static_cast<GameMenuIntegration*>(context);
        // Only signal the UI thread; it owns the menus and hook restoration.
        PostMessageW(self->owner_, GameMenu::kProcessExitedMessage, self->pid_, 0);
    }

    struct WindowSearch { DWORD pid; HWND candidate; };
    static BOOL CALLBACK FindWindowCallback(HWND window, LPARAM context) {
        auto& search = *reinterpret_cast<WindowSearch*>(context);
        DWORD pid = 0;
        GetWindowThreadProcessId(window, &pid);
        if (pid == search.pid && IsWindowVisible(window) && !GetWindow(window, GW_OWNER) &&
            !(GetWindowLongPtrW(window, GWL_STYLE) & WS_CHILD)) {
            if (GetMenu(window)) { search.candidate = window; return FALSE; }
            if (!search.candidate) search.candidate = window;
        }
        return TRUE;
    }
    static bool HasCommand(HMENU menu, UINT command) {
        for (int i = 0; i < GetMenuItemCount(menu); ++i) {
            if (GetMenuItemID(menu, i) == command) return true;
            HMENU child = GetSubMenu(menu, i);
            if (child && HasCommand(child, command)) return true;
        }
        return false;
    }
    static void CALLBACK OnInvoked(HWINEVENTHOOK hook, DWORD event, HWND,
                                    LONG object, LONG child, DWORD thread, DWORD) {
        auto* self = active_;
        if (!self || hook != self->hook_ || event != EVENT_OBJECT_INVOKED) return;
        // hwnd may be the already-destroyed popup window by the time this
        // out-of-context notification arrives. Use the scoped thread and command.
        if (thread == GetWindowThreadProcessId(self->game_, NULL) &&
            object == OBJID_MENU && self->MenuPresent()) {
            UINT message = child == (LONG)self->command_ ? GameMenu::kUnfixedMessage :
                child == (LONG)self->fixedCommand_ ? GameMenu::kFixedMessage :
                child == (LONG)self->turnsCommand_ ? GameMenu::kRemainingTurnsMessage :
                child == (LONG)self->overlaySettingsCommand_ ? GameMenu::kOverlaySettingsMessage :
                child == (LONG)self->exitCommand_ ? GameMenu::kExitToolMessage : 0;
            if (message) PostMessageW(self->owner_, message, reinterpret_cast<WPARAM>(self->game_), 0);
        }
    }
    static void RefreshMenuFrame(HWND window) {
        if (!IsWindow(window)) return;
        // Update menu geometry without moving or activating the game window.
        SetWindowPos(window, NULL, 0, 0, 0, 0,
            SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOOWNERZORDER |
            SWP_NOACTIVATE | SWP_FRAMECHANGED);
        DrawMenuBar(window);
        RedrawWindow(window, NULL, NULL,
            RDW_INVALIDATE | RDW_FRAME | RDW_UPDATENOW | RDW_NOCHILDREN);
        // AsfPc's DWM caption can retain a stale height after cross-process menu
        // updates. Ordinary WM_NCPAINT does not refresh it. Ask the game's own
        // window procedure to rebuild its composition-dependent frame state.
        // This notification does not toggle desktop composition or inject input.
        DWORD_PTR result = 0;
        if (!SendMessageTimeoutW(window, WM_DWMCOMPOSITIONCHANGED, 0, 0,
            SMTO_ABORTIFHUNG | SMTO_BLOCK | SMTO_ERRORONEXIT, 500, &result)) {
            PostMessageW(window, WM_DWMCOMPOSITIONCHANGED, 0, 0);
        }
    }
    void ReleaseWindow() {
        if (hook_) UnhookWinEvent(hook_);
        hook_ = NULL;
        if (active_ == this) active_ = nullptr;
        if (IsMenu(bar_)) {
            for (int i = GetMenuItemCount(bar_) - 1; i >= 0; --i) {
                if (GetSubMenu(bar_, i) == popup_) { RemoveMenu(bar_, i, MF_BYPOSITION); break; }
            }
            if (createdBar_ && GetMenuItemCount(bar_) == 0) {
                if (IsWindow(game_) && GetMenu(game_) == bar_) SetMenu(game_, NULL);
                DestroyMenu(bar_);
            }
        }
        if (IsMenu(popup_)) DestroyMenu(popup_);
        if (IsWindow(game_)) {
            if (GetPropW(game_, GameMenu::kOwnerProperty) == owner_) {
                RemovePropW(game_, GameMenu::kOwnerProperty);
                RemovePropW(game_, GameMenu::kPopupProperty);
            }
            RefreshMenuFrame(game_);
        }
        game_ = NULL; bar_ = popup_ = NULL; command_ = fixedCommand_ = exitCommand_ = turnsCommand_ = overlaySettingsCommand_ = 0; createdBar_ = false;
    }
public:
    void SetRemainingTurnsEnabled(bool enabled) {
        turnsEnabled_ = enabled;
        if(IsMenu(popup_)) CheckMenuItem(popup_, turnsCommand_, MF_BYCOMMAND | (enabled ? MF_CHECKED : MF_UNCHECKED));
    }
    enum class PollResult { Waiting, Connected, Exited, Error };
    void SetSelectedMode(int mode) {
        selectedMode_ = mode;
        if (IsMenu(popup_)) {
            CheckMenuItem(popup_, command_, MF_BYCOMMAND | (mode == 1 ? MF_CHECKED : MF_UNCHECKED));
            CheckMenuItem(popup_, fixedCommand_, MF_BYCOMMAND | (mode == 3 ? MF_CHECKED : MF_UNCHECKED));
        }
    }
    void SetOwner(HWND owner) { owner_ = owner; }
    DWORD ProcessId() const { return pid_; }
    bool HasExited() const {
        return process_ && WaitForSingleObject(process_, 0) == WAIT_OBJECT_0;
    }
    HWND GameWindow() const { return game_; }
    bool MenuPresent() const {
        if (!hook_ || !IsWindow(game_) || GetPropW(game_, GameMenu::kOwnerProperty) != owner_ || GetMenu(game_) != bar_) return false;
        for (int i = 0; i < GetMenuItemCount(bar_); ++i) if (GetSubMenu(bar_, i) == popup_) return true;
        return false;
    }
    bool TrackProcess(DWORD pid) {
        if (process_) return pid == pid_;
        process_ = OpenProcess(SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
        if (!process_) return false;
        pid_ = pid;
        if (!RegisterWaitForSingleObject(&exitWait_, process_, OnProcessExited, this,
            INFINITE, WT_EXECUTEONLYONCE)) {
            CloseHandle(process_); process_ = NULL; pid_ = 0;
            return false;
        }
        return true;
    }
    PollResult Poll(DWORD discoveredPid) {
        if (!process_) {
            if (!discoveredPid) return PollResult::Waiting;
            if (!TrackProcess(discoveredPid)) return PollResult::Error;
        }
        DWORD wait = WaitForSingleObject(process_, 0);
        if (wait == WAIT_OBJECT_0) return PollResult::Exited;
        if (wait == WAIT_FAILED) return PollResult::Error;
        if (MenuPresent()) return PollResult::Connected;
        ReleaseWindow();
        WindowSearch search{pid_, NULL};
        EnumWindows(FindWindowCallback, reinterpret_cast<LPARAM>(&search));
        if (!search.candidate) return PollResult::Waiting;
        game_ = search.candidate;
        HWND other = reinterpret_cast<HWND>(GetPropW(game_, GameMenu::kOwnerProperty));
        if (other && IsWindow(other) && other != owner_) return PollResult::Error;
        SetLastError(ERROR_SUCCESS);
        bar_ = GetMenu(game_);
        if (!bar_) { bar_ = CreateMenu(); createdBar_ = true; }
        popup_ = CreatePopupMenu();
        for (UINT id = 0xD000; id < 0xEFFF; ++id) {
            if (!HasCommand(bar_, id)) {
                if (!command_) command_ = id;
                else if (!fixedCommand_) fixedCommand_ = id;
                else if (!turnsCommand_) turnsCommand_ = id;
                else if (!overlaySettingsCommand_) overlaySettingsCommand_ = id;
                else { exitCommand_ = id; break; }
            }
        }
        active_ = this;
        hook_ = SetWinEventHook(EVENT_OBJECT_INVOKED, EVENT_OBJECT_INVOKED, NULL, OnInvoked,
            pid_, GetWindowThreadProcessId(game_, NULL), WINEVENT_OUTOFCONTEXT);
        bool ok = bar_ && popup_ && command_ && fixedCommand_ && turnsCommand_ && overlaySettingsCommand_ && exitCommand_ && hook_ &&
            AppendMenuW(popup_, MF_STRING, command_, GameMenu::kUnfixedCaption) &&
            AppendMenuW(popup_, MF_STRING, fixedCommand_, GameMenu::kFixedCaption) &&
            AppendMenuW(popup_, MF_SEPARATOR, 0, NULL) &&
            AppendMenuW(popup_, MF_STRING, turnsCommand_, GameMenu::kRemainingTurnsCaption) &&
            AppendMenuW(popup_, MF_STRING, overlaySettingsCommand_, GameMenu::kOverlaySettingsCaption) &&
            AppendMenuW(popup_, MF_SEPARATOR, 0, NULL) &&
            AppendMenuW(popup_, MF_STRING, exitCommand_, GameMenu::kExitCaption) &&
            AppendMenuW(bar_, MF_POPUP, reinterpret_cast<UINT_PTR>(popup_), GameMenu::kMenuCaption);
        if (ok && createdBar_) ok = SetMenu(game_, bar_) != FALSE;
        ok = ok && SetPropW(game_, GameMenu::kOwnerProperty, owner_) &&
            SetPropW(game_, GameMenu::kPopupProperty, popup_);
        if (!ok) {
            ReleaseWindow();
            return PollResult::Error;
        }
        SetSelectedMode(selectedMode_);
        SetRemainingTurnsEnabled(turnsEnabled_);
        RefreshMenuFrame(game_);
        return PollResult::Connected;
    }
    void Shutdown() {
        // Join the callback before closing its process handle or resetting fields.
        if (exitWait_) UnregisterWaitEx(exitWait_, INVALID_HANDLE_VALUE);
        exitWait_ = NULL;
        ReleaseWindow();
        if (process_) CloseHandle(process_);
        process_ = NULL; pid_ = 0; selectedMode_ = 2; turnsEnabled_ = false;
    }
};
