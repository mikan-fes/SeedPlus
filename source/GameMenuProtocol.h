#pragma once
#include <windows.h>
namespace GameMenu {
inline constexpr wchar_t kOwnerProperty[] = L"SeedPlus.GameMenu.Owner.v1";
inline constexpr wchar_t kPopupProperty[] = L"SeedPlus.GameMenu.Popup.v1";
inline constexpr wchar_t kMenuCaption[] = L"乱数設定(&R)";
inline constexpr wchar_t kUnfixedCaption[] = L"乱数非固定";
inline constexpr wchar_t kFixedCaption[] = L"新・乱数固定";
inline constexpr wchar_t kExitCaption[] = L"ツールの終了";
inline constexpr UINT kUnfixedMessage = WM_APP + 71;
inline constexpr UINT kFixedMessage = WM_APP + 73;
inline constexpr UINT kExitToolMessage = WM_APP + 72;
inline constexpr UINT kProcessExitedMessage = WM_APP + 74;
inline constexpr UINT kRemainingTurnsMessage = WM_APP + 75;
inline constexpr UINT kOverlaySettingsMessage = WM_APP + 76;
inline constexpr wchar_t kRemainingTurnsCaption[] = L"残りターン固定";
inline constexpr wchar_t kOverlaySettingsCaption[] = L"残りターン固定の表示設定...";
inline constexpr UINT_PTR kMonitorTimer = 0x5350;
inline constexpr UINT_PTR kOverlayRefreshTimer = 0x5351;
}
