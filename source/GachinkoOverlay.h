#pragma once
#include <windows.h>
#include <commctrl.h>
#include <commdlg.h>
#include <unknwn.h>
#include <objidl.h>
#include <gdiplus.h>
#include <cstdint>
#include <cstdio>
#include <cwchar>
#include <cmath>
#include <algorithm>

namespace Gachinko {

inline constexpr wchar_t kDisplayText[] = L"GachinkoTimeAttack";
inline constexpr wchar_t kFontFamilyName[] = L"Meiryo UI";
inline constexpr int kMinFontSize = 8;
inline constexpr int kMaxFontSize = 48;
inline constexpr int kDefaultFontSize = 14;
inline constexpr COLORREF kDefaultInnerColor = RGB(255, 255, 255);
inline constexpr COLORREF kDefaultOutlineColor = RGB(0, 0, 0);
inline constexpr int kBaseClientWidth = 640;
inline constexpr int kBaseClientHeight = 480;
inline constexpr int kDefaultRightMargin = 12;
inline constexpr int kDefaultTopBaseY = 54;

// Game memory layout for active dungeon floor and dungeon ID:
//   root = DWORD[0x00B3D4C4]
//   base = root + 0x28054 (BYTE[base]==2 && BYTE[base+0x154]==1)
//   entity = root + 0x29454 (floor = WORD[entity+0x150], dungeonId = WORD[entity+0x15A])
inline constexpr DWORD kRootAddress = 0x00B3D4C4;
inline constexpr DWORD kDataBaseOffset = 0x28054;
inline constexpr DWORD kEntityOffset = 0x29454;
inline constexpr DWORD kEntityFloorOffset = 0x150;     // root + 0x295A4
inline constexpr DWORD kEntityDungeonIdOffset = 0x15A; // root + 0x295AE
inline constexpr int16_t kDungeonIdGachinkoManpokei = 27; // ガチンコ万歩計 (0x1B)
inline constexpr int16_t kDungeonIdManpoNoKeiken = 28;    // 万歩の経験 (0x1C)

struct OverlaySettings {
    bool visible = true;
    COLORREF innerColor = kDefaultInnerColor;
    COLORREF outlineColor = kDefaultOutlineColor;
    int fontSize = kDefaultFontSize;
    int posX = -1; // -1 = default top-right under HP/G HUD; >= 0 = 640x480 reference X
    int posY = -1; // -1 = default top-right under HP/G HUD; >= 0 = 640x480 reference Y
    COLORREF customColors[16] = {
        RGB(255, 255, 255), RGB(0, 0, 0),       RGB(232, 240, 248), RGB(255, 240, 128),
        RGB(128, 255, 160), RGB(128, 224, 255), RGB(255, 160, 160), RGB(255, 192, 128),
        RGB(32, 32, 32),    RGB(0, 48, 96),     RGB(64, 0, 0),      RGB(0, 64, 32),
        RGB(192, 192, 192), RGB(128, 128, 128), RGB(255, 215, 0),   RGB(0, 191, 255),
    };
};

inline void BuildDefaultIniPath(wchar_t (&outPath)[MAX_PATH]) {
    outPath[0] = L'\0';
    DWORD len = GetModuleFileNameW(NULL, outPath, MAX_PATH);
    if (!len || len >= MAX_PATH) {
        wcscpy_s(outPath, L"SeedPlus.ini");
        return;
    }
    wchar_t* slash = wcsrchr(outPath, L'\\');
    if (slash) *(slash + 1) = L'\0';
    else outPath[0] = L'\0';
    wcscat_s(outPath, L"SeedPlus.ini");
}

inline COLORREF ParseColorHex(const wchar_t* text, COLORREF fallback) {
    if (!text) return fallback;
    while (*text == L' ' || *text == L'\t' || *text == L'#') ++text;
    wchar_t* end = nullptr;
    unsigned long val = wcstoul(text, &end, 16);
    if (!end || end == text || (*end != L'\0' && *end != L' ' && *end != L'\r' && *end != L'\n') || val > 0xFFFFFFUL) {
        return fallback;
    }
    BYTE r = BYTE((val >> 16) & 0xFF);
    BYTE g = BYTE((val >> 8) & 0xFF);
    BYTE b = BYTE(val & 0xFF);
    return RGB(r, g, b);
}

inline void FormatColorHex(COLORREF c, wchar_t (&buf)[16]) {
    swprintf_s(buf, L"%02X%02X%02X", GetRValue(c), GetGValue(c), GetBValue(c));
}

inline constexpr wchar_t kIniSectionName[] = L"GachinkoOverlay";

inline OverlaySettings LoadSettings(const wchar_t* iniPath) {
    OverlaySettings s{};
    if (!iniPath || !*iniPath) return s;
    int vis = GetPrivateProfileIntW(kIniSectionName, L"Visible", 1, iniPath);
    s.visible = (vis != 0);

    wchar_t buf[64]{};
    GetPrivateProfileStringW(kIniSectionName, L"InnerColor", L"FFFFFF", buf, ARRAYSIZE(buf), iniPath);
    s.innerColor = ParseColorHex(buf, kDefaultInnerColor);

    GetPrivateProfileStringW(kIniSectionName, L"OutlineColor", L"000000", buf, ARRAYSIZE(buf), iniPath);
    s.outlineColor = ParseColorHex(buf, kDefaultOutlineColor);

    int fs = GetPrivateProfileIntW(kIniSectionName, L"FontSize", kDefaultFontSize, iniPath);
    s.fontSize = std::clamp(fs, kMinFontSize, kMaxFontSize);

    int px = GetPrivateProfileIntW(kIniSectionName, L"PosX", -1, iniPath);
    int py = GetPrivateProfileIntW(kIniSectionName, L"PosY", -1, iniPath);
    if (px >= 0 && py >= 0 && px <= 4096 && py <= 4096) {
        s.posX = px;
        s.posY = py;
    } else {
        s.posX = -1;
        s.posY = -1;
    }
    return s;
}

inline bool SaveSettings(const wchar_t* iniPath, const OverlaySettings& s) {
    if (!iniPath || !*iniPath) return false;
    wchar_t visBuf[8]{}, innerBuf[16]{}, outlineBuf[16]{}, fsBuf[16]{}, pxBuf[16]{}, pyBuf[16]{};
    swprintf_s(visBuf, L"%d", s.visible ? 1 : 0);
    FormatColorHex(s.innerColor, innerBuf);
    FormatColorHex(s.outlineColor, outlineBuf);
    swprintf_s(fsBuf, L"%d", std::clamp(s.fontSize, kMinFontSize, kMaxFontSize));
    swprintf_s(pxBuf, L"%d", s.posX);
    swprintf_s(pyBuf, L"%d", s.posY);

    return WritePrivateProfileStringW(kIniSectionName, L"Visible", visBuf, iniPath) &&
           WritePrivateProfileStringW(kIniSectionName, L"InnerColor", innerBuf, iniPath) &&
           WritePrivateProfileStringW(kIniSectionName, L"OutlineColor", outlineBuf, iniPath) &&
           WritePrivateProfileStringW(kIniSectionName, L"FontSize", fsBuf, iniPath) &&
           WritePrivateProfileStringW(kIniSectionName, L"PosX", pxBuf, iniPath) &&
           WritePrivateProfileStringW(kIniSectionName, L"PosY", pyBuf, iniPath);
}

inline bool IsInTargetDungeon(HANDLE process) {
    if (!process) return false;
    auto readMem = [&](DWORD addr, void* out, SIZE_T sz) -> bool {
        SIZE_T got = 0;
        return ReadProcessMemory(process, reinterpret_cast<LPCVOID>(static_cast<uintptr_t>(addr)), out, sz, &got) && got == sz;
    };
    DWORD root = 0;
    if (!readMem(kRootAddress, &root, sizeof(root)) || !root ||
        root > MAXDWORD - kEntityOffset - kEntityDungeonIdOffset - sizeof(WORD)) {
        return false;
    }
    BYTE type = 0, valid = 0;
    if (!readMem(root + kDataBaseOffset, &type, 1) ||
        !readMem(root + kDataBaseOffset + 0x154, &valid, 1) ||
        type != 2 || valid != 1) {
        return false;
    }
    int16_t floor = 0, dungeonId = 0;
    if (!readMem(root + kEntityOffset + kEntityFloorOffset, &floor, sizeof(floor)) ||
        !readMem(root + kEntityOffset + kEntityDungeonIdOffset, &dungeonId, sizeof(dungeonId))) {
        return false;
    }
    if (floor < 1 || floor > 32767) return false;
    return dungeonId == kDungeonIdGachinkoManpokei || dungeonId == kDungeonIdManpoNoKeiken;
}

class OverlayManager {
    ULONG_PTR gdiplusToken_ = 0;
    bool gdiplusOk_ = false;
    wchar_t iniPath_[MAX_PATH]{};
    OverlaySettings settings_{};

    HWND owner_ = NULL;
    HWND gameHwnd_ = NULL;
    HANDLE gameProcess_ = NULL;
    DWORD gamePid_ = 0;
    bool remainingTurnsEnabled_ = false;

    HWND overlayHwnd_ = NULL;
    HWND settingsHwnd_ = NULL;
    HWINEVENTHOOK locHook_ = NULL;
    HWINEVENTHOOK menuHook_ = NULL;
    HWINEVENTHOOK fgHook_ = NULL;
    int bitmapWidth_ = 1;
    int bitmapHeight_ = 1;

    bool dragging_ = false;
    POINT dragOffset_{};

    struct DialogContext {
        OverlayManager* mgr = nullptr;
        OverlaySettings draft{};
        HFONT guiFont = NULL;
        bool accepted = false;
        bool shuttingDown = false;
    };
    OverlaySettings dialogBeforeOpen_{};
    DialogContext dialogCtx_{};

    inline static OverlayManager* active_ = nullptr;

    static bool IsBeforeInZOrder(HWND front, HWND back) {
        for (HWND cur = front; cur != NULL; cur = GetWindow(cur, GW_HWNDNEXT)) {
            if (cur == back) return true;
        }
        return false;
    }

    static bool HasOwnedModalDialog(HWND ownerWnd) {
        if (!ownerWnd || !IsWindow(ownerWnd)) return false;
        struct Search { HWND owner; bool found; } s{ownerWnd, false};
        EnumThreadWindows(GetCurrentThreadId(), [](HWND wnd, LPARAM lp) -> BOOL {
            auto* st = reinterpret_cast<Search*>(lp);
            if (wnd != st->owner && IsWindowVisible(wnd) && GetWindow(wnd, GW_OWNER) == st->owner) {
                st->found = true;
                return FALSE;
            }
            return TRUE;
        }, reinterpret_cast<LPARAM>(&s));
        return s.found;
    }

    static Gdiplus::Color ToGdipColor(COLORREF c, BYTE alpha = 255) {
        return Gdiplus::Color(alpha, GetRValue(c), GetGValue(c), GetBValue(c));
    }

    static void BuildTextPath(Gdiplus::GraphicsPath& path, int fontSizePt, float& outPenWidth, Gdiplus::RectF& outBounds) {
        const Gdiplus::FontFamily meiryo(kFontFamilyName);
        const Gdiplus::FontFamily* family = meiryo.IsAvailable() ? &meiryo : Gdiplus::FontFamily::GenericSansSerif();
        const float emSize = static_cast<float>(std::clamp(fontSizePt, kMinFontSize, kMaxFontSize)) * 96.0f / 72.0f;
        outPenWidth = (std::max)(2.6f, emSize * 0.22f);

        Gdiplus::StringFormat fmt(Gdiplus::StringFormat::GenericTypographic());
        fmt.SetFormatFlags(fmt.GetFormatFlags() | Gdiplus::StringFormatFlagsMeasureTrailingSpaces | Gdiplus::StringFormatFlagsNoWrap);

        Gdiplus::GraphicsPath rawPath(Gdiplus::FillModeWinding);
        rawPath.AddString(kDisplayText, -1, family, Gdiplus::FontStyleRegular, emSize, Gdiplus::PointF(0.0f, 0.0f), &fmt);

        Gdiplus::Pen measurePen(Gdiplus::Color(255, 0, 0, 0), outPenWidth);
        measurePen.SetLineJoin(Gdiplus::LineJoinRound);
        Gdiplus::RectF rawBounds;
        rawPath.GetBounds(&rawBounds, nullptr, &measurePen);

        const float pad = 2.0f;
        Gdiplus::Matrix shift;
        shift.Translate(-rawBounds.X + pad, -rawBounds.Y + pad);
        rawPath.Transform(&shift);

        path.Reset();
        path.SetFillMode(Gdiplus::FillModeWinding);
        path.AddPath(&rawPath, FALSE);
        outBounds = Gdiplus::RectF(0.0f, 0.0f, std::ceil(rawBounds.Width + pad * 2.0f), std::ceil(rawBounds.Height + pad * 2.0f));
    }

    bool UpdateOverlaySurface() {
        if (!gdiplusOk_ || !IsWindow(overlayHwnd_)) return false;
        Gdiplus::GraphicsPath path;
        float penWidth = 3.0f;
        Gdiplus::RectF bounds;
        BuildTextPath(path, settings_.fontSize, penWidth, bounds);

        const int w = (std::max)(8, static_cast<int>(bounds.Width));
        const int h = (std::max)(8, static_cast<int>(bounds.Height));
        bitmapWidth_ = w;
        bitmapHeight_ = h;

        HDC screenDc = GetDC(NULL);
        if (!screenDc) return false;
        HDC memDc = CreateCompatibleDC(screenDc);
        BITMAPINFO bmi{};
        bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        bmi.bmiHeader.biWidth = w;
        bmi.bmiHeader.biHeight = -h; // top-down
        bmi.bmiHeader.biPlanes = 1;
        bmi.bmiHeader.biBitCount = 32;
        bmi.bmiHeader.biCompression = BI_RGB;

        void* bits = nullptr;
        HBITMAP dib = CreateDIBSection(screenDc, &bmi, DIB_RGB_COLORS, &bits, NULL, 0);
        if (!memDc || !dib || !bits) {
            if (dib) DeleteObject(dib);
            if (memDc) DeleteDC(memDc);
            ReleaseDC(NULL, screenDc);
            return false;
        }
        HGDIOBJ oldBmp = SelectObject(memDc, dib);

        // Fill tight text rectangle with alpha=1 (0.39% opacity, visually imperceptible)
        // so clicking inside letter holes ('o', 'a', 'e') or inter-letter gaps still drags the label
        // rather than clicking through into the game, while everything outside [0..w, 0..h] has no window at all.
        uint32_t* px = static_cast<uint32_t*>(bits);
        for (int i = 0; i < w * h; ++i) px[i] = 0x01000000U;

        {
            Gdiplus::Bitmap bmp(w, h, w * 4, PixelFormat32bppPARGB, static_cast<BYTE*>(bits));
            Gdiplus::Graphics g(&bmp);
            g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
            g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHighQuality);

            Gdiplus::Pen outlinePen(ToGdipColor(settings_.outlineColor, 255), penWidth);
            outlinePen.SetLineJoin(Gdiplus::LineJoinRound);
            g.DrawPath(&outlinePen, &path);

            Gdiplus::SolidBrush fillBrush(ToGdipColor(settings_.innerColor, 255));
            g.FillPath(&fillBrush, &path);
        }

        SIZE wndSize{w, h};
        POINT srcPt{0, 0};
        POINT dstPt{};
        POINT* pDst = nullptr;
        if (!dragging_ && IsWindow(gameHwnd_)) {
            dstPt = ComputeOverlayScreenPos();
            pDst = &dstPt;
        }
        BLENDFUNCTION blend{};
        blend.BlendOp = AC_SRC_OVER;
        blend.SourceConstantAlpha = 255;
        blend.AlphaFormat = AC_SRC_ALPHA;
        BOOL ok = UpdateLayeredWindow(overlayHwnd_, screenDc, pDst, &wndSize, memDc, &srcPt, 0, &blend, ULW_ALPHA);

        SelectObject(memDc, oldBmp);
        DeleteObject(dib);
        DeleteDC(memDc);
        ReleaseDC(NULL, screenDc);
        return ok != FALSE;
    }

    bool GetGameClientScreenRect(RECT& outScreenRect, int& outClientW, int& outClientH) const {
        if (!IsWindow(gameHwnd_)) return false;
        RECT rc{};
        if (!GetClientRect(gameHwnd_, &rc)) return false;
        POINT tl{rc.left, rc.top}, br{rc.right, rc.bottom};
        if (!ClientToScreen(gameHwnd_, &tl) || !ClientToScreen(gameHwnd_, &br)) return false;
        outClientW = br.x - tl.x;
        outClientH = br.y - tl.y;
        if (outClientW <= 0 || outClientH <= 0) return false;
        outScreenRect = {tl.x, tl.y, br.x, br.y};
        return true;
    }

    POINT ComputeOverlayScreenPos() const {
        RECT clientScreen{};
        int cw = 0, ch = 0;
        if (!GetGameClientScreenRect(clientScreen, cw, ch)) return {0, 0};

        int localX = 0, localY = 0;
        if (settings_.posX < 0 || settings_.posY < 0) {
            int margin = static_cast<int>(std::lround(double(kDefaultRightMargin) * cw / kBaseClientWidth));
            localX = cw - bitmapWidth_ - margin;
            localY = static_cast<int>(std::lround(double(kDefaultTopBaseY) * ch / kBaseClientHeight));
        } else {
            localX = static_cast<int>(std::lround(double(settings_.posX) * cw / kBaseClientWidth));
            localY = static_cast<int>(std::lround(double(settings_.posY) * ch / kBaseClientHeight));
        }
        int maxLocalX = (std::max)(0, cw - bitmapWidth_);
        int maxLocalY = (std::max)(0, ch - bitmapHeight_);
        localX = std::clamp(localX, 0, maxLocalX);
        localY = std::clamp(localY, 0, maxLocalY);
        return {clientScreen.left + localX, clientScreen.top + localY};
    }

    HWND FindLowestGameMenuPopup(DWORD gameTid) const {
        HWND lowest = NULL;
        for (HWND w = FindWindowExW(NULL, NULL, L"#32768", NULL); w != NULL;
             w = FindWindowExW(NULL, w, L"#32768", NULL)) {
            if (IsWindowVisible(w) && GetWindowThreadProcessId(w, NULL) == gameTid) {
                lowest = w;
            }
        }
        return lowest;
    }

    bool IsGameMenuOpen(HWND* outLowestPopup = nullptr) const {
        if (outLowestPopup) *outLowestPopup = NULL;
        if (!IsWindow(gameHwnd_)) return false;
        DWORD gameTid = GetWindowThreadProcessId(gameHwnd_, NULL);
        if (!gameTid) return false;

        HWND lowestPopup = FindLowestGameMenuPopup(gameTid);
        if (outLowestPopup) *outLowestPopup = lowestPopup;
        if (lowestPopup != NULL) return true;

        GUITHREADINFO gti{sizeof(gti)};
        if (GetGUIThreadInfo(gameTid, &gti)) {
            constexpr DWORD kMenuFlags = GUI_INMENUMODE | GUI_POPUPMENUMODE | GUI_SYSTEMMENUMODE;
            if ((gti.flags & kMenuFlags) != 0 || gti.hwndMenuOwner != NULL) {
                return true;
            }
        }
        return false;
    }

    bool IsGameOrToolWindow(HWND w) const {
        if (!w) return false;
        if (w == gameHwnd_ || w == overlayHwnd_ || w == settingsHwnd_ || w == owner_) return true;
        HWND wOwner = GetWindow(w, GW_OWNER);
        if (wOwner && (wOwner == settingsHwnd_ || wOwner == owner_ || wOwner == gameHwnd_)) return true;
        if (gamePid_ != 0 && gamePid_ != GetCurrentProcessId()) {
            DWORD wPid = 0;
            GetWindowThreadProcessId(w, &wPid);
            if (wPid == gamePid_) return true;
        }
        return false;
    }

    bool IsGameChildDialog(HWND w) const {
        if (!w || w == gameHwnd_ || !gamePid_ || gamePid_ == GetCurrentProcessId()) return false;
        DWORD wPid = 0;
        GetWindowThreadProcessId(w, &wPid);
        return wPid == gamePid_;
    }

    void RecreateSettingsTopmostNoActivate() {
        if (!settingsHwnd_ || !IsWindow(settingsHwnd_)) return;
        RECT rc{};
        if (!GetWindowRect(settingsHwnd_, &rc)) return;
        HWND old = settingsHwnd_;
        settingsHwnd_ = NULL; // Prevent WM_DESTROY from reverting draft/settings
        DestroyWindow(old);
        HINSTANCE inst = GetModuleHandleW(NULL);
        settingsHwnd_ = CreateWindowExW(
            WS_EX_TOPMOST | WS_EX_DLGMODALFRAME, L"SeedPlus.OverlaySettingsDlg", L"残りターン固定の表示設定",
            WS_POPUP | WS_CAPTION | WS_SYSMENU,
            rc.left, rc.top, rc.right - rc.left, rc.bottom - rc.top,
            NULL, NULL, inst, &dialogCtx_);
        if (settingsHwnd_) {
            ShowWindow(settingsHwnd_, SW_SHOWNOACTIVATE);
            UpdateWindow(settingsHwnd_);
        }
    }

    void SyncSettingsWindowZOrder(bool menuOpen, HWND lowestMenuPopup, HWND fg, bool gameIsTopmost) {
        if (!settingsHwnd_ || !IsWindow(settingsHwnd_)) return;
        if (HasOwnedModalDialog(settingsHwnd_)) return;

        const bool unrelatedAppActive = (fg != NULL) && !IsGameOrToolWindow(fg);
        const bool gameChildDialogFg = IsGameChildDialog(fg);
        const bool gameMinimized = IsWindow(gameHwnd_) && IsIconic(gameHwnd_) != FALSE;
        bool dlgTopmost = (GetWindowLongPtrW(settingsHwnd_, GWL_EXSTYLE) & WS_EX_TOPMOST) != 0;

        if ((gameIsTopmost || (!unrelatedAppActive && !gameChildDialogFg)) && !gameMinimized) {
            if (!dlgTopmost) {
                SetWindowPos(settingsHwnd_, HWND_TOPMOST, 0, 0, 0, 0,
                             SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
                dlgTopmost = (GetWindowLongPtrW(settingsHwnd_, GWL_EXSTYLE) & WS_EX_TOPMOST) != 0;
                if (!dlgTopmost) {
                    RecreateSettingsTopmostNoActivate();
                    dlgTopmost = settingsHwnd_ && ((GetWindowLongPtrW(settingsHwnd_, GWL_EXSTYLE) & WS_EX_TOPMOST) != 0);
                }
            }
            if (menuOpen && lowestMenuPopup != NULL &&
                ((GetWindowLongPtrW(lowestMenuPopup, GWL_EXSTYLE) & WS_EX_TOPMOST) != 0)) {
                if (!IsBeforeInZOrder(lowestMenuPopup, settingsHwnd_)) {
                    SetWindowPos(settingsHwnd_, lowestMenuPopup, 0, 0, 0, 0,
                                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
                }
            } else if (IsWindow(gameHwnd_) && !IsBeforeInZOrder(settingsHwnd_, gameHwnd_)) {
                SetWindowPos(settingsHwnd_, HWND_TOPMOST, 0, 0, 0, 0,
                             SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
            }
        } else {
            if (IsWindow(gameHwnd_) && !gameMinimized) {
                HWND prev = GetWindow(gameHwnd_, GW_HWNDPREV);
                if (prev == overlayHwnd_) prev = GetWindow(overlayHwnd_, GW_HWNDPREV);
                if (prev != settingsHwnd_ || dlgTopmost) {
                    const bool prevIsTopmost = prev && ((GetWindowLongPtrW(prev, GWL_EXSTYLE) & WS_EX_TOPMOST) != 0);
                    HWND insertAfter = (!prev || prev == settingsHwnd_ || prevIsTopmost) ? HWND_NOTOPMOST : prev;
                    SetWindowPos(settingsHwnd_, insertAfter, 0, 0, 0, 0,
                                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
                }
            } else if (dlgTopmost) {
                SetWindowPos(settingsHwnd_, HWND_NOTOPMOST, 0, 0, 0, 0,
                             SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
            }
        }
    }

    void SyncZOrderAndPosition(bool show) {
        HWND lowestMenuPopup = NULL;
        const bool menuOpen = IsGameMenuOpen(&lowestMenuPopup);
        const HWND fg = GetForegroundWindow();
        const bool gameIsTopmost = IsWindow(gameHwnd_) && ((GetWindowLongPtrW(gameHwnd_, GWL_EXSTYLE) & WS_EX_TOPMOST) != 0);

        // Always keep settings dialog Z-order synced (even when overlay itself is hidden).
        SyncSettingsWindowZOrder(menuOpen, lowestMenuPopup, fg, gameIsTopmost);

        if (!IsWindow(overlayHwnd_)) return;
        if (!show) {
            if (IsWindowVisible(overlayHwnd_)) ShowWindow(overlayHwnd_, SW_HIDE);
            return;
        }
        POINT pt = ComputeOverlayScreenPos();
        RECT curRect{};
        bool visibleNow = IsWindowVisible(overlayHwnd_) != FALSE;
        bool haveRect = GetWindowRect(overlayHwnd_, &curRect) != FALSE;
        bool posUnchanged = visibleNow && haveRect &&
            curRect.left == pt.x && curRect.top == pt.y &&
            (curRect.right - curRect.left) == bitmapWidth_ &&
            (curRect.bottom - curRect.top) == bitmapHeight_;
        // A layered child is composed into the game's window capture. Its parent
        // also supplies clipping, minimization and Z-order relative to other apps,
        // menus and dialogs; never put this child in the desktop topmost band.
        if (!posUnchanged || GetWindow(gameHwnd_, GW_CHILD) != overlayHwnd_) {
            if (!ScreenToClient(gameHwnd_, &pt)) return;
            SetWindowPos(overlayHwnd_, HWND_TOP, pt.x, pt.y, bitmapWidth_, bitmapHeight_,
                         SWP_NOACTIVATE | SWP_SHOWWINDOW);
        }
    }

    bool ShouldShowOverlay() const {
        if (!settings_.visible || !remainingTurnsEnabled_) return false;
        if (!IsWindow(gameHwnd_) || !IsWindowVisible(gameHwnd_) || IsIconic(gameHwnd_)) return false;
        return IsInTargetDungeon(gameProcess_);
    }

    bool EnsureOverlayWindow() {
        if (IsWindow(overlayHwnd_)) return true;
        WNDCLASSEXW wc{sizeof(wc)};
        wc.lpfnWndProc = OverlayWndProc;
        wc.hInstance = GetModuleHandleW(NULL);
        wc.hCursor = LoadCursorW(NULL, MAKEINTRESOURCEW(32646)); // IDC_SIZEALL
        wc.lpszClassName = L"SeedPlus.GachinkoOverlay";
        RegisterClassExW(&wc);

        if (!IsWindow(gameHwnd_)) return false;
        // Keep the existing alpha-rendered text and mouse handling, but make it
        // part of the captured game window instead of an independent popup.
        overlayHwnd_ = CreateWindowExW(
            WS_EX_LAYERED | WS_EX_NOACTIVATE | WS_EX_NOPARENTNOTIFY,
            wc.lpszClassName, L"", WS_CHILD,
            0, 0, 16, 16, gameHwnd_, NULL, wc.hInstance, this);
        if (!overlayHwnd_) return false;
        if (UpdateOverlaySurface()) return true;
        DestroyWindow(overlayHwnd_);
        overlayHwnd_ = NULL;
        return false;
    }

    void InstallTrackingHooks() {
        UninstallTrackingHooks();
        if (!gamePid_ || !IsWindow(gameHwnd_)) return;
        active_ = this;
        DWORD gameTid = GetWindowThreadProcessId(gameHwnd_, NULL);
        locHook_ = SetWinEventHook(EVENT_SYSTEM_MOVESIZEEND, EVENT_OBJECT_LOCATIONCHANGE, NULL,
                                   OnWinEvent, gamePid_, gameTid, WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
        menuHook_ = SetWinEventHook(EVENT_SYSTEM_MENUSTART, EVENT_SYSTEM_MENUPOPUPEND, NULL,
                                    OnWinEvent, gamePid_, gameTid, WINEVENT_OUTOFCONTEXT);
        fgHook_ = SetWinEventHook(EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_MINIMIZEEND, NULL,
                                  OnWinEvent, 0, 0, WINEVENT_OUTOFCONTEXT);
    }

    void UninstallTrackingHooks() {
        if (locHook_) { UnhookWinEvent(locHook_); locHook_ = NULL; }
        if (menuHook_) { UnhookWinEvent(menuHook_); menuHook_ = NULL; }
        if (fgHook_) { UnhookWinEvent(fgHook_); fgHook_ = NULL; }
        if (active_ == this) active_ = nullptr;
    }

    static void CALLBACK OnWinEvent(HWINEVENTHOOK, DWORD event, HWND hwnd, LONG idObject, LONG, DWORD, DWORD) {
        auto* self = active_;
        if (!self || !IsWindow(self->gameHwnd_)) return;
        if (event == EVENT_OBJECT_LOCATIONCHANGE && (hwnd != self->gameHwnd_ || idObject != OBJID_WINDOW)) return;
        if (!self->dragging_) self->Refresh();
    }

    void FinishDrag(HWND hwnd) {
        if (!dragging_) return;
        dragging_ = false;
        RECT wr{}, clientScreen{};
        int cw = 0, ch = 0;
        if (GetWindowRect(hwnd, &wr) && GetGameClientScreenRect(clientScreen, cw, ch)) {
            int localX = std::clamp(int(wr.left - clientScreen.left), 0, (std::max)(0, cw - bitmapWidth_));
            int localY = std::clamp(int(wr.top - clientScreen.top), 0, (std::max)(0, ch - bitmapHeight_));
            settings_.posX = static_cast<int>(std::lround(double(localX) * kBaseClientWidth / cw));
            settings_.posY = static_cast<int>(std::lround(double(localY) * kBaseClientHeight / ch));
            SaveSettings(iniPath_, settings_);
            if (settingsHwnd_ && IsWindow(settingsHwnd_)) {
                dialogBeforeOpen_.posX = settings_.posX;
                dialogBeforeOpen_.posY = settings_.posY;
                dialogCtx_.draft.posX = settings_.posX;
                dialogCtx_.draft.posY = settings_.posY;
                InvalidateRect(settingsHwnd_, NULL, FALSE);
            }
        }
        Refresh();
    }

    static LRESULT CALLBACK OverlayWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
        OverlayManager* self = nullptr;
        if (msg == WM_NCCREATE) {
            auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
            self = static_cast<OverlayManager*>(cs->lpCreateParams);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        } else {
            self = reinterpret_cast<OverlayManager*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        }
        if (!self) return DefWindowProcW(hwnd, msg, wp, lp);

        switch (msg) {
        case WM_NCDESTROY:
            if (self->overlayHwnd_ == hwnd) {
                self->overlayHwnd_ = NULL;
                self->dragging_ = false;
            }
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
            break;
        case WM_MOUSEACTIVATE:
            return MA_NOACTIVATE;
        case WM_SETCURSOR:
            SetCursor(LoadCursorW(NULL, MAKEINTRESOURCEW(32646))); // IDC_SIZEALL
            return TRUE;
        case WM_LBUTTONDOWN: {
            self->dragOffset_ = {static_cast<int>(static_cast<short>(LOWORD(lp))),
                                 static_cast<int>(static_cast<short>(HIWORD(lp)))};
            self->dragging_ = true;
            SetCapture(hwnd);
            return 0;
        }
        case WM_MOUSEMOVE:
            if (self->dragging_) {
                POINT cur{static_cast<int>(static_cast<short>(LOWORD(lp))),
                          static_cast<int>(static_cast<short>(HIWORD(lp)))};
                ClientToScreen(hwnd, &cur);
                int newX = cur.x - self->dragOffset_.x;
                int newY = cur.y - self->dragOffset_.y;
                RECT clientScreen{};
                int cw = 0, ch = 0;
                if (self->GetGameClientScreenRect(clientScreen, cw, ch)) {
                    newX = std::clamp(newX, int(clientScreen.left), int(clientScreen.left) + (std::max)(0, cw - self->bitmapWidth_));
                    newY = std::clamp(newY, int(clientScreen.top), int(clientScreen.top) + (std::max)(0, ch - self->bitmapHeight_));
                }
                POINT childPos{newX, newY};
                if (ScreenToClient(self->gameHwnd_, &childPos)) {
                    SetWindowPos(hwnd, HWND_TOP, childPos.x, childPos.y, 0, 0,
                                 SWP_NOSIZE | SWP_NOACTIVATE);
                }
                return 0;
            }
            break;
        case WM_LBUTTONUP:
            if (self->dragging_) {
                if (GetCapture() == hwnd) ReleaseCapture();
                self->FinishDrag(hwnd);
                return 0;
            }
            break;
        case WM_CAPTURECHANGED:
            if (self->dragging_) {
                self->FinishDrag(hwnd);
                return 0;
            }
            break;
        }
        return DefWindowProcW(hwnd, msg, wp, lp);
    }

    // Settings dialog control IDs
    enum : int {
        kIdChkVisible    = 3101,
        kIdBtnInnerColor = 3102,
        kIdBtnOutColor   = 3103,
        kIdEditFontSize  = 3104,
        kIdSpinFontSize  = 3105,
        kIdBtnResetPos   = 3106,
        kIdPreviewBox    = 3107,
    };

    static void DrawSwatch(HDC dc, const RECT& r, COLORREF color) {
        HBRUSH br = CreateSolidBrush(color);
        FillRect(dc, &r, br);
        DeleteObject(br);
        FrameRect(dc, &r, static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH)));
    }

    static void DrawPreview(HDC dc, const RECT& r, const OverlaySettings& draft, bool gdiplusOk) {
        HBRUSH bg = CreateSolidBrush(RGB(42, 36, 28));
        FillRect(dc, &r, bg);
        DeleteObject(bg);
        FrameRect(dc, &r, static_cast<HBRUSH>(GetStockObject(GRAY_BRUSH)));
        if (!gdiplusOk || !draft.visible) return;

        Gdiplus::Graphics g(dc);
        g.SetClip(Gdiplus::Rect(r.left + 1, r.top + 1, (r.right - r.left) - 2, (r.bottom - r.top) - 2));
        g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHighQuality);

        Gdiplus::GraphicsPath path;
        float penWidth = 3.0f;
        Gdiplus::RectF bounds;
        BuildTextPath(path, draft.fontSize, penWidth, bounds);

        float dx = r.left + ((r.right - r.left) - bounds.Width) * 0.5f;
        float dy = r.top + ((r.bottom - r.top) - bounds.Height) * 0.5f;
        Gdiplus::Matrix shift;
        shift.Translate(dx, dy);
        path.Transform(&shift);

        Gdiplus::Pen outlinePen(ToGdipColor(draft.outlineColor, 255), penWidth);
        outlinePen.SetLineJoin(Gdiplus::LineJoinRound);
        g.DrawPath(&outlinePen, &path);

        Gdiplus::SolidBrush fillBrush(ToGdipColor(draft.innerColor, 255));
        g.FillPath(&fillBrush, &path);
    }

    static bool PickColor(HWND parent, COLORREF& ioColor, COLORREF (&custom)[16]) {
        CHOOSECOLORW cc{sizeof(cc)};
        cc.hwndOwner = parent;
        cc.rgbResult = ioColor;
        cc.lpCustColors = custom;
        cc.Flags = CC_FULLOPEN | CC_RGBINIT;
        if (!ChooseColorW(&cc)) return false;
        ioColor = cc.rgbResult;
        return true;
    }

    static LRESULT CALLBACK SettingsWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
        DialogContext* ctx = nullptr;
        if (msg == WM_NCCREATE) {
            auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
            ctx = static_cast<DialogContext*>(cs->lpCreateParams);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(ctx));
        } else {
            ctx = reinterpret_cast<DialogContext*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        }
        if (!ctx) return DefWindowProcW(hwnd, msg, wp, lp);

        switch (msg) {
        case WM_CREATE: {
            HINSTANCE inst = GetModuleHandleW(NULL);
            HWND chk = CreateWindowExW(0, L"BUTTON", L"「GachinkoTimeAttack」を表示する",
                WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX,
                18, 16, 330, 22, hwnd, reinterpret_cast<HMENU>(kIdChkVisible), inst, NULL);
            SendMessageW(chk, BM_SETCHECK, ctx->draft.visible ? BST_CHECKED : BST_UNCHECKED, 0);

            CreateWindowExW(0, L"STATIC", L"文字の内側の色:", WS_CHILD | WS_VISIBLE,
                18, 50, 115, 20, hwnd, NULL, inst, NULL);
            CreateWindowExW(0, L"BUTTON", L"色を選択...", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
                190, 46, 95, 24, hwnd, reinterpret_cast<HMENU>(kIdBtnInnerColor), inst, NULL);

            CreateWindowExW(0, L"STATIC", L"文字の縁の色:", WS_CHILD | WS_VISIBLE,
                18, 84, 115, 20, hwnd, NULL, inst, NULL);
            CreateWindowExW(0, L"BUTTON", L"色を選択...", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
                190, 80, 95, 24, hwnd, reinterpret_cast<HMENU>(kIdBtnOutColor), inst, NULL);

            CreateWindowExW(0, L"STATIC", L"フォントサイズ (Meiryo UI):", WS_CHILD | WS_VISIBLE,
                18, 118, 165, 20, hwnd, NULL, inst, NULL);
            HWND editFs = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
                WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_NUMBER | ES_RIGHT,
                190, 114, 60, 24, hwnd, reinterpret_cast<HMENU>(kIdEditFontSize), inst, NULL);
            SendMessageW(editFs, EM_SETLIMITTEXT, 2, 0);
            HWND spin = CreateWindowExW(0, UPDOWN_CLASSW, NULL,
                WS_CHILD | WS_VISIBLE | UDS_ALIGNRIGHT | UDS_SETBUDDYINT | UDS_ARROWKEYS | UDS_NOTHOUSANDS,
                0, 0, 0, 0, hwnd, reinterpret_cast<HMENU>(kIdSpinFontSize), inst, NULL);
            SendMessageW(spin, UDM_SETBUDDY, reinterpret_cast<WPARAM>(editFs), 0);
            SendMessageW(spin, UDM_SETRANGE32, kMinFontSize, kMaxFontSize);
            SendMessageW(spin, UDM_SETPOS32, 0, ctx->draft.fontSize);
            CreateWindowExW(0, L"STATIC", L"(8～48)", WS_CHILD | WS_VISIBLE,
                258, 118, 60, 20, hwnd, NULL, inst, NULL);

            CreateWindowExW(0, L"BUTTON", L"表示位置を初期位置（右上）に戻す",
                WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
                18, 150, 267, 25, hwnd, reinterpret_cast<HMENU>(kIdBtnResetPos), inst, NULL);

            CreateWindowExW(0, L"STATIC", L"プレビュー（実際の画面では文字をドラッグして移動できます）:",
                WS_CHILD | WS_VISIBLE, 18, 186, 344, 18, hwnd, NULL, inst, NULL);

            CreateWindowExW(0, L"BUTTON", L"OK", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_DEFPUSHBUTTON,
                182, 286, 88, 28, hwnd, reinterpret_cast<HMENU>(IDOK), inst, NULL);
            CreateWindowExW(0, L"BUTTON", L"キャンセル", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
                278, 286, 88, 28, hwnd, reinterpret_cast<HMENU>(IDCANCEL), inst, NULL);

            EnumChildWindows(hwnd, [](HWND child, LPARAM lp) -> BOOL {
                SendMessageW(child, WM_SETFONT, lp, TRUE);
                return TRUE;
            }, reinterpret_cast<LPARAM>(ctx->guiFont));
            return 0;
        }
        case WM_PAINT: {
            PAINTSTRUCT ps{};
            HDC dc = BeginPaint(hwnd, &ps);
            RECT innerSwatch{142, 48, 180, 68};
            RECT outSwatch{142, 82, 180, 102};
            RECT previewRect{18, 208, 366, 274};
            DrawSwatch(dc, innerSwatch, ctx->draft.innerColor);
            DrawSwatch(dc, outSwatch, ctx->draft.outlineColor);
            DrawPreview(dc, previewRect, ctx->draft, ctx->mgr->gdiplusOk_);
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_COMMAND: {
            const int id = LOWORD(wp);
            const int code = HIWORD(wp);
            if (id == kIdChkVisible && code == BN_CLICKED) {
                ctx->draft.visible = (IsDlgButtonChecked(hwnd, kIdChkVisible) == BST_CHECKED);
                InvalidateRect(hwnd, NULL, FALSE);
            } else if (id == kIdBtnInnerColor && code == BN_CLICKED) {
                if (PickColor(hwnd, ctx->draft.innerColor, ctx->draft.customColors)) {
                    InvalidateRect(hwnd, NULL, FALSE);
                }
            } else if (id == kIdBtnOutColor && code == BN_CLICKED) {
                if (PickColor(hwnd, ctx->draft.outlineColor, ctx->draft.customColors)) {
                    InvalidateRect(hwnd, NULL, FALSE);
                }
            } else if (id == kIdEditFontSize && code == EN_CHANGE) {
                BOOL translated = FALSE;
                UINT v = GetDlgItemInt(hwnd, kIdEditFontSize, &translated, FALSE);
                if (translated) {
                    ctx->draft.fontSize = std::clamp(static_cast<int>(v), kMinFontSize, kMaxFontSize);
                    InvalidateRect(hwnd, NULL, FALSE);
                }
            } else if (id == kIdBtnResetPos && code == BN_CLICKED) {
                ctx->draft.posX = -1;
                ctx->draft.posY = -1;
                ctx->mgr->settings_.posX = -1;
                ctx->mgr->settings_.posY = -1;
                ctx->mgr->Refresh();
            } else if (id == IDOK) {
                BOOL translated = FALSE;
                UINT v = GetDlgItemInt(hwnd, kIdEditFontSize, &translated, FALSE);
                if (!translated || v < kMinFontSize || v > kMaxFontSize) {
                    MessageBoxW(hwnd, L"フォントサイズは 8 ～ 48 の整数で指定してください。",
                                L"残りターン固定の表示設定", MB_OK | MB_ICONWARNING);
                    return 0;
                }
                ctx->draft.fontSize = static_cast<int>(v);
                // Preserve any live drag position update unless Reset Position was pressed
                if (ctx->draft.posX >= 0 && ctx->mgr->settings_.posX >= 0) {
                    ctx->draft.posX = ctx->mgr->settings_.posX;
                    ctx->draft.posY = ctx->mgr->settings_.posY;
                }
                ctx->mgr->ApplySettings(ctx->draft, true);
                ctx->accepted = true;
                DestroyWindow(hwnd);
                return 0;
            } else if (id == IDCANCEL) {
                DestroyWindow(hwnd);
                return 0;
            }
            break;
        }
        case WM_CLOSE:
            DestroyWindow(hwnd);
            return 0;
        case WM_DESTROY:
            if (ctx->mgr->settingsHwnd_ == hwnd) {
                ctx->mgr->settingsHwnd_ = NULL;
                if (!ctx->accepted && !ctx->shuttingDown) {
                    ctx->mgr->settings_ = ctx->mgr->dialogBeforeOpen_;
                    if (IsWindow(ctx->mgr->overlayHwnd_)) ctx->mgr->UpdateOverlaySurface();
                    ctx->mgr->Refresh();
                }
            }
            return 0;
        }
        return DefWindowProcW(hwnd, msg, wp, lp);
    }

public:
    void Initialize(HWND owner, const wchar_t* customIniPath = nullptr) {
        owner_ = owner;
        if (customIniPath && *customIniPath) wcscpy_s(iniPath_, customIniPath);
        else BuildDefaultIniPath(iniPath_);
        settings_ = LoadSettings(iniPath_);

        if (!gdiplusOk_) {
            Gdiplus::GdiplusStartupInput input;
            gdiplusOk_ = (Gdiplus::GdiplusStartup(&gdiplusToken_, &input, nullptr) == Gdiplus::Ok);
        }
        INITCOMMONCONTROLSEX icc{sizeof(icc), ICC_UPDOWN_CLASS | ICC_STANDARD_CLASSES};
        InitCommonControlsEx(&icc);
    }

    void AttachGame(DWORD pid, HWND gameHwnd) {
        if (pid != gamePid_ || gameHwnd != gameHwnd_) {
            // A child belongs to exactly one game window. Cancel capture before
            // destroying it so reattachment cannot save a position in the new game.
            dragging_ = false;
            if (overlayHwnd_ && GetCapture() == overlayHwnd_) ReleaseCapture();
            if (IsWindow(overlayHwnd_)) DestroyWindow(overlayHwnd_);
            overlayHwnd_ = NULL;
        }
        if (pid != gamePid_) {
            if (gameProcess_) { CloseHandle(gameProcess_); gameProcess_ = NULL; }
            gamePid_ = pid;
            if (pid) gameProcess_ = OpenProcess(PROCESS_VM_READ | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
        }
        if (gameHwnd != gameHwnd_) {
            gameHwnd_ = gameHwnd;
            if (IsWindow(gameHwnd_)) InstallTrackingHooks();
            else UninstallTrackingHooks();
        }
    }

    void SetRemainingTurnsEnabled(bool enabled) {
        remainingTurnsEnabled_ = enabled;
        Refresh();
    }

    const OverlaySettings& Settings() const { return settings_; }
    HWND OverlayWindow() const { return overlayHwnd_; }
    HWND SettingsWindow() const { return settingsHwnd_; }
    bool IsOverlayVisible() const { return IsWindow(overlayHwnd_) && IsWindowVisible(overlayHwnd_) != FALSE; }
    void BitmapSize(int& outW, int& outH) const { outW = bitmapWidth_; outH = bitmapHeight_; }

    void ApplySettings(const OverlaySettings& updated, bool saveToIni) {
        settings_ = updated;
        settings_.fontSize = std::clamp(settings_.fontSize, kMinFontSize, kMaxFontSize);
        if (saveToIni) SaveSettings(iniPath_, settings_);
        if (IsWindow(overlayHwnd_)) UpdateOverlaySurface();
        Refresh();
    }

    void Refresh() {
        if (dragging_) return;
        const bool show = ShouldShowOverlay();
        if (show) {
            if (!EnsureOverlayWindow()) return;
        }
        SyncZOrderAndPosition(show);
    }

    bool PreTranslateMessage(MSG* msg) {
        if (!msg || !settingsHwnd_ || !IsWindow(settingsHwnd_)) return false;
        if (msg->message == WM_KEYDOWN && msg->wParam == VK_ESCAPE &&
            (msg->hwnd == settingsHwnd_ || IsChild(settingsHwnd_, msg->hwnd))) {
            DestroyWindow(settingsHwnd_);
            return true;
        }
        return IsDialogMessageW(settingsHwnd_, msg) != FALSE;
    }

    void OpenSettingsDialog() {
        int x = CW_USEDEFAULT, y = CW_USEDEFAULT;
        const int dlgW = 392, dlgH = 362;
        RECT gr{};
        if (IsWindow(gameHwnd_) && !IsIconic(gameHwnd_) && GetWindowRect(gameHwnd_, &gr)) {
            x = gr.left + ((gr.right - gr.left) - dlgW) / 2;
            y = gr.top + ((gr.bottom - gr.top) - dlgH) / 2;
        }

        if (settingsHwnd_ && IsWindow(settingsHwnd_)) {
            if (IsIconic(settingsHwnd_)) ShowWindow(settingsHwnd_, SW_RESTORE);
            UINT posFlags = SWP_NOSIZE | SWP_SHOWWINDOW | (x == CW_USEDEFAULT ? SWP_NOMOVE : 0);
            SetWindowPos(settingsHwnd_, HWND_TOPMOST, x, y, dlgW, dlgH, posFlags);
            BringWindowToTop(settingsHwnd_);
            SetForegroundWindow(settingsHwnd_);
            return;
        }

        WNDCLASSEXW wc{sizeof(wc)};
        wc.lpfnWndProc = SettingsWndProc;
        wc.hInstance = GetModuleHandleW(NULL);
        wc.hCursor = LoadCursorW(NULL, MAKEINTRESOURCEW(32512)); // IDC_ARROW
        wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
        wc.lpszClassName = L"SeedPlus.OverlaySettingsDlg";
        RegisterClassExW(&wc);

        dialogBeforeOpen_ = settings_;
        dialogCtx_ = DialogContext{this, settings_, static_cast<HFONT>(GetStockObject(DEFAULT_GUI_FONT)), false, false};

        // Modeless topmost dialog (demoted automatically when switching to unrelated apps or opening game menus)
        // so it never slips behind the game window and menu re-selection always brings it forward.
        settingsHwnd_ = CreateWindowExW(
            WS_EX_TOPMOST | WS_EX_DLGMODALFRAME, wc.lpszClassName, L"残りターン固定の表示設定",
            WS_POPUP | WS_CAPTION | WS_SYSMENU,
            x, y, dlgW, dlgH, NULL, NULL, wc.hInstance, &dialogCtx_);
        if (!settingsHwnd_) return;

        SetWindowPos(settingsHwnd_, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW);
        UpdateWindow(settingsHwnd_);
        BringWindowToTop(settingsHwnd_);
        SetForegroundWindow(settingsHwnd_);
    }

    void CloseDialogsForExit() {
        if (settingsHwnd_ && IsWindow(settingsHwnd_)) {
            dialogCtx_.shuttingDown = true;
            // Close any nested ChooseColorW / MessageBoxW (#32770) owned by settingsHwnd_ first
            EnumThreadWindows(GetCurrentThreadId(), [](HWND wnd, LPARAM ownerLp) -> BOOL {
                if (GetWindow(wnd, GW_OWNER) == reinterpret_cast<HWND>(ownerLp)) {
                    EndDialog(wnd, IDCANCEL);
                }
                return TRUE;
            }, reinterpret_cast<LPARAM>(settingsHwnd_));
            DestroyWindow(settingsHwnd_);
            settingsHwnd_ = NULL;
        }
    }

    void Shutdown() {
        CloseDialogsForExit();
        UninstallTrackingHooks();
        dragging_ = false;
        if (overlayHwnd_ && GetCapture() == overlayHwnd_) ReleaseCapture();
        if (overlayHwnd_ && IsWindow(overlayHwnd_)) DestroyWindow(overlayHwnd_);
        overlayHwnd_ = NULL;
        if (gameProcess_) { CloseHandle(gameProcess_); gameProcess_ = NULL; }
        gamePid_ = 0;
        gameHwnd_ = NULL;
        remainingTurnsEnabled_ = false;
        if (gdiplusOk_) {
            Gdiplus::GdiplusShutdown(gdiplusToken_);
            gdiplusOk_ = false;
            gdiplusToken_ = 0;
        }
    }
};

} // namespace Gachinko
