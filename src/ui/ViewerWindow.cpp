#include "ui/ViewerWindow.h"
#include "ui/WindowSizing.h"
#include "config/SettingsStore.h"
#include "config/AppPaths.h"
#include "diagnostics/Logger.h"

#include <algorithm>
#include <cmath>
#include <shellscalingapi.h>
#include <commctrl.h>
#include <windowsx.h>

#define fwprintf TeeFwprintf

const VideoPresetInfo& CurrentVideoPreset();
int RelativeScaleForMonitor(HMONITOR monitor);

namespace {
AppSettings* viewerSettings = nullptr;
ViewerWindowState* viewerState = nullptr;
std::atomic<bool>* fullscreenState = nullptr;
std::atomic<uint64_t>* outputGeneration = nullptr;
std::atomic<TransientHudContent>* hudContent = nullptr;
std::atomic<uint64_t>* hudUntilMs = nullptr;
std::atomic<uint64_t>* overlayGeneration = nullptr;
AppSettings& ViewerSettings() { return *viewerSettings; }
ViewerWindowState& ViewerState() { return *viewerState; }
}

void InitializeViewerWindow(AppSettings& settings, ViewerWindowState& state,
                            std::atomic<bool>& fullscreen,
                            std::atomic<uint64_t>& outputConfigurationGeneration,
                            std::atomic<TransientHudContent>& transient,
                            std::atomic<uint64_t>& volumeHudUntil,
                            std::atomic<uint64_t>& overlay) {
    viewerSettings = &settings;
    viewerState = &state;
    fullscreenState = &fullscreen; outputGeneration = &outputConfigurationGeneration;
    hudContent = &transient; hudUntilMs = &volumeHudUntil; overlayGeneration = &overlay;
}

// Window interaction state belongs to the viewer rather than application-wide
// globals. It is intentionally used only on the UI thread.
static constexpr int kWindowSnapDistanceDip = 20;
static constexpr int kWindowSnapReleaseDip = 20;

void ResetWindowSnapState() {
    ViewerState().snap = {};
}

UINT EffectiveMonitorDpi(HMONITOR monitor, HWND fallbackWindow) {
    UINT dpiX = 0;
    UINT dpiY = 0;
    if (monitor && SUCCEEDED(GetDpiForMonitor(
                       monitor, MDT_EFFECTIVE_DPI, &dpiX, &dpiY)) && dpiX) {
        return dpiX;
    }
    const UINT windowDpi = fallbackWindow ? GetDpiForWindow(fallbackWindow) : 0;
    return windowDpi ? windowDpi : USER_DEFAULT_SCREEN_DPI;
}

SIZE DesiredClientPixelsForMonitor(HMONITOR monitor) {
    const auto& video = CurrentVideoPreset();
    MONITORINFO info{sizeof(info)};
    if (!monitor || !GetMonitorInfoW(monitor, &info)) {
        return CalculateClientPixels(ViewerSettings(), video, SIZE{}, 0);
    }
    return CalculateClientPixels(
        ViewerSettings(), video,
        SIZE{info.rcMonitor.right - info.rcMonitor.left,
             info.rcMonitor.bottom - info.rcMonitor.top},
        RelativeScaleForMonitor(monitor));
}

SIZE InitialClientPixelsForMonitor(HMONITOR monitor) {
    const auto& video = CurrentVideoPreset();
    // Monitor-relative sizing is independent from Pixel-perfect. When it is
    // enabled, restore the same monitor-relative scale that was used before
    // shutdown, including when the saved monitor is a smaller display.
    if (ViewerSettings().relativeWindowSize) {
        return DesiredClientPixelsForMonitor(monitor);
    }
    if (ViewerSettings().pixelPerfect) return SIZE{video.width, video.height};
    return DesiredClientPixelsForMonitor(monitor);
}

SIZE DesiredWindowOuterSize(HWND hwnd, HMONITOR monitor, UINT dpi) {
    const SIZE client = DesiredClientPixelsForMonitor(monitor);
    const DWORD style =
        static_cast<DWORD>(GetWindowLongPtrW(hwnd, GWL_STYLE));
    const DWORD exStyle =
        static_cast<DWORD>(GetWindowLongPtrW(hwnd, GWL_EXSTYLE));
    return OuterSizeForClientPixels(client.cx, client.cy,
                                    style, exStyle, dpi);
}

void NormalizeWindowSize(HWND hwnd, bool clampToWorkArea) {
    // Only strict pixel-perfect without monitor-relative behavior is fixed.
    // When both options are enabled, relative sizing is allowed to change the
    // size programmatically as the window crosses monitors.
    if (!hwnd || !ViewerSettings().pixelPerfect ||
        ViewerSettings().relativeWindowSize || ViewerState().fullscreen) return;
    RECT current{};
    if (!GetWindowRect(hwnd, &current)) return;
    const HMONITOR currentMonitor =
        MonitorFromRect(&current, MONITOR_DEFAULTTONEAREST);
    const UINT dpi = EffectiveMonitorDpi(currentMonitor, hwnd);
    const SIZE desired = DesiredWindowOuterSize(
        hwnd, currentMonitor, dpi);
    int x = current.left;
    int y = current.top;
    if (clampToWorkArea) {
        MONITORINFO info{sizeof(info)};
        const HMONITOR monitor =
            MonitorFromRect(&current, MONITOR_DEFAULTTONEAREST);
        if (monitor && GetMonitorInfoW(monitor, &info)) {
            const int maximumX =
                (std::max)(info.rcWork.left, info.rcWork.right - desired.cx);
            const int maximumY =
                (std::max)(info.rcWork.top, info.rcWork.bottom - desired.cy);
            x = std::clamp(x, static_cast<int>(info.rcWork.left), maximumX);
            y = std::clamp(y, static_cast<int>(info.rcWork.top), maximumY);
        }
    }

    const int currentWidth = current.right - current.left;
    const int currentHeight = current.bottom - current.top;
    if (currentWidth != desired.cx || currentHeight != desired.cy ||
        current.left != x || current.top != y) {
        SetWindowPos(hwnd, nullptr, x, y, desired.cx, desired.cy,
                     SWP_NOZORDER | SWP_NOACTIVATE);
    }
}

void RememberRelativeScaleFromWindow(HWND hwnd) {
    if (!hwnd || !ViewerSettings().relativeWindowSize ||
        ViewerSettings().pixelPerfect) return;
    RECT client{};
    if (!GetClientRect(hwnd, &client)) return;
    const HMONITOR monitor =
        MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
    MONITORINFO info{sizeof(info)};
    if (!monitor || !GetMonitorInfoW(monitor, &info)) return;
    const int clientWidth = client.right - client.left;
    const int clientHeight = client.bottom - client.top;
    const int monitorWidth = info.rcMonitor.right - info.rcMonitor.left;
    const int monitorHeight = info.rcMonitor.bottom - info.rcMonitor.top;
    if (clientWidth <= 0 || clientHeight <= 0 ||
        monitorWidth <= 0 || monitorHeight <= 0) return;
    const int widthScale = static_cast<int>(
        static_cast<int64_t>(clientWidth) * kRelativeScaleUnit /
        monitorWidth);
    const int heightScale = static_cast<int>(
        static_cast<int64_t>(clientHeight) * kRelativeScaleUnit /
        monitorHeight);
    ViewerSettings().relativeWindowScalePpm = std::clamp(
        (std::max)(widthScale, heightScale),
        kRelativeScaleUnit / 4, kRelativeScaleUnit);
}

void ApplyRelativeSizeForMonitor(HWND hwnd, HMONITOR monitor,
                                        const POINT& cursor,
                                        RECT& movingRect) {
    if (!ViewerSettings().relativeWindowSize || !monitor ||
        monitor == ViewerState().relativeMoveMonitor) {
        return;
    }
    const int oldWidth = movingRect.right - movingRect.left;
    const int oldHeight = movingRect.bottom - movingRect.top;
    if (oldWidth <= 0 || oldHeight <= 0) return;

    const UINT dpi = EffectiveMonitorDpi(monitor, hwnd);
    const SIZE desired = DesiredWindowOuterSize(hwnd, monitor, dpi);
    const double cursorRatioX = std::clamp(
        static_cast<double>(cursor.x - movingRect.left) / oldWidth,
        0.0, 1.0);
    const double cursorRatioY = std::clamp(
        static_cast<double>(cursor.y - movingRect.top) / oldHeight,
        0.0, 1.0);
    movingRect.left = cursor.x -
        static_cast<int>(std::lround(cursorRatioX * desired.cx));
    movingRect.top = cursor.y -
        static_cast<int>(std::lround(cursorRatioY * desired.cy));
    movingRect.right = movingRect.left + desired.cx;
    movingRect.bottom = movingRect.top + desired.cy;
    fwprintf(stderr,
             L"[video] monitor-relative move: outer %ld x %ld at %u dpi\n",
             desired.cx, desired.cy, dpi);
    ViewerState().relativeMoveMonitor = monitor;
}

struct MonitorLookup {
    std::wstring wantedDevice;
    HMONITOR match = nullptr;
    MONITORINFOEXW info{};
};

static BOOL CALLBACK FindMonitorCallback(HMONITOR monitor, HDC, LPRECT,
                                         LPARAM contextValue) {
    auto* context = reinterpret_cast<MonitorLookup*>(contextValue);
    MONITORINFOEXW info{};
    info.cbSize = sizeof(info);
    if (GetMonitorInfoW(monitor, &info) &&
        _wcsicmp(info.szDevice, context->wantedDevice.c_str()) == 0) {
        context->match = monitor;
        context->info = info;
        return FALSE;
    }
    return TRUE;
}

bool RestoredWindowOrigin(const SIZE& outerSize, POINT& origin) {
    if (!ViewerSettings().hasWindowPosition) return false;
    MONITORINFOEXW monitorInfo{};
    monitorInfo.cbSize = sizeof(monitorInfo);
    HMONITOR monitor = nullptr;
    if (!ViewerSettings().monitorDevice.empty()) {
        MonitorLookup lookup{};
        lookup.wantedDevice = ViewerSettings().monitorDevice;
        EnumDisplayMonitors(nullptr, nullptr, FindMonitorCallback,
                            reinterpret_cast<LPARAM>(&lookup));
        monitor = lookup.match;
        if (monitor) monitorInfo = lookup.info;
    }
    if (!monitor) {
        const POINT saved{ViewerSettings().windowX, ViewerSettings().windowY};
        monitor = MonitorFromPoint(saved, MONITOR_DEFAULTTONULL);
        if (monitor) GetMonitorInfoW(monitor, &monitorInfo);
    }
    if (!monitor) {
        monitor = MonitorFromPoint(POINT{0, 0}, MONITOR_DEFAULTTOPRIMARY);
        GetMonitorInfoW(monitor, &monitorInfo);
        origin.x = monitorInfo.rcWork.left +
                   ((monitorInfo.rcWork.right - monitorInfo.rcWork.left) -
                    outerSize.cx) / 2;
        origin.y = monitorInfo.rcWork.top +
                   ((monitorInfo.rcWork.bottom - monitorInfo.rcWork.top) -
                    outerSize.cy) / 2;
        return true;
    }

    const RECT work = monitorInfo.rcWork;
    const int maximumX = (std::max)(work.left, work.right - outerSize.cx);
    const int maximumY = (std::max)(work.top, work.bottom - outerSize.cy);
    origin.x = std::clamp(ViewerSettings().windowX,
                          static_cast<int>(work.left), maximumX);
    origin.y = std::clamp(ViewerSettings().windowY,
                          static_cast<int>(work.top), maximumY);
    return true;
}

void PersistWindowPosition(HWND hwnd) {
    RECT rect{};
    if (ViewerState().fullscreen && ViewerState().hasLastWindowedRect) {
        rect = ViewerState().lastWindowedRect;
    } else if (!GetWindowRect(hwnd, &rect)) {
        return;
    }
    const HMONITOR monitor =
        MonitorFromRect(&rect, MONITOR_DEFAULTTONEAREST);
    MONITORINFOEXW monitorInfo{};
    monitorInfo.cbSize = sizeof(monitorInfo);
    GetMonitorInfoW(monitor, &monitorInfo);
    ViewerSettings().hasWindowPosition = true;
    ViewerSettings().windowX = rect.left;
    ViewerSettings().windowY = rect.top;
    ViewerSettings().monitorDevice = monitorInfo.szDevice;

    EnsureUserDataDirectory();
    const std::wstring path = SettingsPath();
    wchar_t value[32]{};
    swprintf_s(value, L"%d", ViewerSettings().windowX);
    WritePrivateProfileStringW(L"Window", L"X", value, path.c_str());
    swprintf_s(value, L"%d", ViewerSettings().windowY);
    WritePrivateProfileStringW(L"Window", L"Y", value, path.c_str());
    WritePrivateProfileStringW(L"Window", L"Monitor",
                               ViewerSettings().monitorDevice.c_str(),
                               path.c_str());
}

void ApplyWindowEdgeSnap(HWND hwnd, RECT& movingRect) {
    if (!ViewerSettings().windowSnap || ViewerState().fullscreen ||
        (GetAsyncKeyState(VK_SHIFT) & 0x8000) != 0) {
        ResetWindowSnapState();
        return;
    }

    POINT cursor{};
    if (!GetCursorPos(&cursor)) return;
    const HMONITOR monitor =
        MonitorFromPoint(cursor, MONITOR_DEFAULTTONEAREST);
    MONITORINFO monitorInfo{sizeof(monitorInfo)};
    if (!monitor || !GetMonitorInfoW(monitor, &monitorInfo)) return;

    const UINT dpi = EffectiveMonitorDpi(monitor, hwnd);
    const int snapDistance =
        (std::max)(1, MulDiv(kWindowSnapDistanceDip, dpi,
                            USER_DEFAULT_SCREEN_DPI));
    const int releaseDistance =
        (std::max)(1, MulDiv(kWindowSnapReleaseDip, dpi,
                            USER_DEFAULT_SCREEN_DPI));
    const int width = movingRect.right - movingRect.left;
    const int height = movingRect.bottom - movingRect.top;
    const RECT work = monitorInfo.rcWork;
    bool horizontalReleased = false;
    if (ViewerState().snap.horizontal == HorizontalSnapEdge::Left) {
        const int cursorDelta =
            cursor.x - ViewerState().snap.horizontalCursorAnchor;
        const bool release = std::abs(cursorDelta) >= releaseDistance;
        if (release) {
            ViewerState().snap.horizontal = HorizontalSnapEdge::None;
            ViewerState().snap.suppressHorizontal = true;
            horizontalReleased = true;
        } else {
            movingRect.left = ViewerState().snap.horizontalSnapCoordinate;
            movingRect.right = movingRect.left + width;
        }
    } else if (ViewerState().snap.horizontal == HorizontalSnapEdge::Right) {
        const int cursorDelta =
            cursor.x - ViewerState().snap.horizontalCursorAnchor;
        const bool release = std::abs(cursorDelta) >= releaseDistance;
        if (release) {
            ViewerState().snap.horizontal = HorizontalSnapEdge::None;
            ViewerState().snap.suppressHorizontal = true;
            horizontalReleased = true;
        } else {
            movingRect.right = ViewerState().snap.horizontalSnapCoordinate;
            movingRect.left = movingRect.right - width;
        }
    }

    if (ViewerState().snap.horizontal == HorizontalSnapEdge::None) {
        const bool outsideHorizontalZone =
            std::abs(movingRect.left - work.left) > snapDistance &&
            std::abs(movingRect.right - work.right) > snapDistance;
        if (ViewerState().snap.suppressHorizontal) {
            if (outsideHorizontalZone) {
                ViewerState().snap.suppressHorizontal = false;
            }
        } else if (!horizontalReleased) {
            if (std::abs(movingRect.left - work.left) <= snapDistance) {
                movingRect.left = work.left;
                movingRect.right = movingRect.left + width;
                ViewerState().snap.horizontal = HorizontalSnapEdge::Left;
                ViewerState().snap.horizontalCursorAnchor = cursor.x;
                ViewerState().snap.horizontalSnapCoordinate = work.left;
            } else if (std::abs(movingRect.right - work.right) <= snapDistance) {
                movingRect.right = work.right;
                movingRect.left = movingRect.right - width;
                ViewerState().snap.horizontal = HorizontalSnapEdge::Right;
                ViewerState().snap.horizontalCursorAnchor = cursor.x;
                ViewerState().snap.horizontalSnapCoordinate = work.right;
            }
        }
    }

    bool verticalReleased = false;
    if (ViewerState().snap.vertical == VerticalSnapEdge::Top) {
        const int cursorDelta =
            cursor.y - ViewerState().snap.verticalCursorAnchor;
        const bool release = std::abs(cursorDelta) >= releaseDistance;
        if (release) {
            ViewerState().snap.vertical = VerticalSnapEdge::None;
            ViewerState().snap.suppressVertical = true;
            verticalReleased = true;
        } else {
            movingRect.top = ViewerState().snap.verticalSnapCoordinate;
            movingRect.bottom = movingRect.top + height;
        }
    } else if (ViewerState().snap.vertical == VerticalSnapEdge::Bottom) {
        const int cursorDelta =
            cursor.y - ViewerState().snap.verticalCursorAnchor;
        const bool release = std::abs(cursorDelta) >= releaseDistance;
        if (release) {
            ViewerState().snap.vertical = VerticalSnapEdge::None;
            ViewerState().snap.suppressVertical = true;
            verticalReleased = true;
        } else {
            movingRect.bottom = ViewerState().snap.verticalSnapCoordinate;
            movingRect.top = movingRect.bottom - height;
        }
    }

    if (ViewerState().snap.vertical == VerticalSnapEdge::None) {
        const bool outsideVerticalZone =
            std::abs(movingRect.top - work.top) > snapDistance &&
            std::abs(movingRect.bottom - work.bottom) > snapDistance;
        if (ViewerState().snap.suppressVertical) {
            if (outsideVerticalZone) {
                ViewerState().snap.suppressVertical = false;
            }
        } else if (!verticalReleased) {
            if (std::abs(movingRect.top - work.top) <= snapDistance) {
                movingRect.top = work.top;
                movingRect.bottom = movingRect.top + height;
                ViewerState().snap.vertical = VerticalSnapEdge::Top;
                ViewerState().snap.verticalCursorAnchor = cursor.y;
                ViewerState().snap.verticalSnapCoordinate = work.top;
            } else if (std::abs(movingRect.bottom - work.bottom) <= snapDistance) {
                movingRect.bottom = work.bottom;
                movingRect.top = movingRect.bottom - height;
                ViewerState().snap.vertical = VerticalSnapEdge::Bottom;
                ViewerState().snap.verticalCursorAnchor = cursor.y;
                ViewerState().snap.verticalSnapCoordinate = work.bottom;
            }
        }
    }
}

void ConstrainWindowRectToVideoAspect(HWND hwnd, RECT& sizingRect,
                                             UINT sizingEdge) {
    if (!hwnd || ViewerState().fullscreen || ViewerSettings().pixelPerfect) return;
    const auto& video = CurrentVideoPreset();
    if (video.width <= 0 || video.height <= 0) return;

    const UINT dpi = GetDpiForWindow(hwnd);
    const DWORD style =
        static_cast<DWORD>(GetWindowLongPtrW(hwnd, GWL_STYLE));
    const DWORD exStyle =
        static_cast<DWORD>(GetWindowLongPtrW(hwnd, GWL_EXSTYLE));
    RECT frame{0, 0, 0, 0};
    if (!AdjustWindowRectExForDpi(&frame, style, FALSE, exStyle, dpi)) {
        AdjustWindowRectEx(&frame, style, FALSE, exStyle);
    }
    const int frameWidth = static_cast<int>(frame.right - frame.left);
    const int frameHeight = static_cast<int>(frame.bottom - frame.top);
    constexpr int kMinimumClientWidth = 320;
    constexpr int kMinimumClientHeight = 180;
    const int minimumOuterWidth = frameWidth + kMinimumClientWidth;
    const int minimumOuterHeight = frameHeight + kMinimumClientHeight;
    const int proposedWidth = (std::max)(
        minimumOuterWidth,
        static_cast<int>(sizingRect.right - sizingRect.left));
    const int proposedHeight = (std::max)(
        minimumOuterHeight,
        static_cast<int>(sizingRect.bottom - sizingRect.top));

    auto heightFromWidth = [&](int outerWidth) {
        const int clientWidth =
            (std::max)(kMinimumClientWidth, outerWidth - frameWidth);
        return frameHeight + MulDiv(clientWidth, video.height, video.width);
    };
    auto widthFromHeight = [&](int outerHeight) {
        const int clientHeight =
            (std::max)(kMinimumClientHeight, outerHeight - frameHeight);
        return frameWidth + MulDiv(clientHeight, video.width, video.height);
    };

    const bool verticalEdge =
        sizingEdge == WMSZ_TOP || sizingEdge == WMSZ_BOTTOM;
    const bool horizontalEdge =
        sizingEdge == WMSZ_LEFT || sizingEdge == WMSZ_RIGHT;
    int outerWidth = proposedWidth;
    int outerHeight = proposedHeight;
    if (verticalEdge) {
        outerWidth = widthFromHeight(proposedHeight);
    } else if (horizontalEdge) {
        outerHeight = heightFromWidth(proposedWidth);
    } else {
        const int widthDrivenHeight = heightFromWidth(proposedWidth);
        const int heightDrivenWidth = widthFromHeight(proposedHeight);
        if (std::abs(widthDrivenHeight - proposedHeight) <=
            std::abs(heightDrivenWidth - proposedWidth)) {
            outerHeight = widthDrivenHeight;
        } else {
            outerWidth = heightDrivenWidth;
        }
    }

    const LONG left = sizingRect.left;
    const LONG top = sizingRect.top;
    const LONG right = sizingRect.right;
    const LONG bottom = sizingRect.bottom;
    switch (sizingEdge) {
    case WMSZ_LEFT:
        sizingRect.left = right - outerWidth;
        sizingRect.bottom = top + outerHeight;
        break;
    case WMSZ_RIGHT:
        sizingRect.right = left + outerWidth;
        sizingRect.bottom = top + outerHeight;
        break;
    case WMSZ_TOP:
        sizingRect.top = bottom - outerHeight;
        sizingRect.right = left + outerWidth;
        break;
    case WMSZ_BOTTOM:
        sizingRect.bottom = top + outerHeight;
        sizingRect.right = left + outerWidth;
        break;
    case WMSZ_TOPLEFT:
        sizingRect.left = right - outerWidth;
        sizingRect.top = bottom - outerHeight;
        break;
    case WMSZ_TOPRIGHT:
        sizingRect.right = left + outerWidth;
        sizingRect.top = bottom - outerHeight;
        break;
    case WMSZ_BOTTOMLEFT:
        sizingRect.left = right - outerWidth;
        sizingRect.bottom = top + outerHeight;
        break;
    case WMSZ_BOTTOMRIGHT:
        sizingRect.right = left + outerWidth;
        sizingRect.bottom = top + outerHeight;
        break;
    default:
        break;
    }
}

LRESULT BorderlessHitTest(HWND hwnd, LPARAM lParam) {
    RECT windowRect{};
    if (!GetWindowRect(hwnd, &windowRect)) return HTCLIENT;
    const POINT cursor{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
    if (!ViewerSettings().pixelPerfect) {
        const UINT dpi = GetDpiForWindow(hwnd);
        const int grip = (std::max)(6, MulDiv(8, dpi, 96));
        const bool left = cursor.x >= windowRect.left &&
                          cursor.x < windowRect.left + grip;
        const bool right = cursor.x < windowRect.right &&
                           cursor.x >= windowRect.right - grip;
        const bool top = cursor.y >= windowRect.top &&
                         cursor.y < windowRect.top + grip;
        const bool bottom = cursor.y < windowRect.bottom &&
                            cursor.y >= windowRect.bottom - grip;
        if (left && top) return HTTOPLEFT;
        if (right && top) return HTTOPRIGHT;
        if (left && bottom) return HTBOTTOMLEFT;
        if (right && bottom) return HTBOTTOMRIGHT;
        if (left) return HTLEFT;
        if (right) return HTRIGHT;
        if (top) return HTTOP;
        if (bottom) return HTBOTTOM;
    }
    return HTCAPTION;
}

LRESULT CALLBACK VideoHostSubclassProc(
    HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam,
    UINT_PTR, DWORD_PTR) {
    if (msg == WM_NCHITTEST) {
        const HWND parent = GetParent(hwnd);
        if (parent && ViewerSettings().borderlessWindow && !ViewerState().fullscreen) {
            // Let the same-thread parent perform the hit test. Returning an
            // edge code from the child would try to resize the child instead.
            return HTTRANSPARENT;
        }
    }
    if (msg == WM_NCDESTROY) {
        RemoveWindowSubclass(hwnd, VideoHostSubclassProc, 1);
    }
    return DefSubclassProc(hwnd, msg, wParam, lParam);
}

void ToggleFullscreen(HWND hwnd, bool automaticStartup, bool updateOutput) {
    if (!ViewerState().fullscreen) {
        GetWindowRect(hwnd, &ViewerState().lastWindowedRect);
        ViewerState().hasLastWindowedRect = true;
        ViewerState().previousStyle = GetWindowLongPtrW(hwnd, GWL_STYLE);
        GetWindowPlacement(hwnd, &ViewerState().previousPlacement);

        MONITORINFO mi{ sizeof(mi) };
        GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), &mi);

        SetWindowLongPtrW(hwnd, GWL_STYLE, ViewerState().previousStyle & ~WS_OVERLAPPEDWINDOW);
        SetWindowPos(hwnd, HWND_TOP,
                     mi.rcMonitor.left, mi.rcMonitor.top,
                     mi.rcMonitor.right - mi.rcMonitor.left,
                     mi.rcMonitor.bottom - mi.rcMonitor.top,
                     SWP_FRAMECHANGED | SWP_NOOWNERZORDER);
        ShowCursor(FALSE);
        ViewerState().fullscreen = true;
        fullscreenState->store(true, std::memory_order_release);
        ViewerState().autoFullscreen = automaticStartup;
    } else {
        SetWindowLongPtrW(hwnd, GWL_STYLE, ViewerState().previousStyle);
        SetWindowPlacement(hwnd, &ViewerState().previousPlacement);
        SetWindowPos(hwnd, nullptr, 0, 0, 0, 0,
                     SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE |
                     SWP_NOZORDER | SWP_NOOWNERZORDER);
        ShowCursor(TRUE);
        ViewerState().fullscreen = false;
        fullscreenState->store(false, std::memory_order_release);
        ViewerState().autoFullscreen = false;
    }
    if (updateOutput) outputGeneration->fetch_add(1, std::memory_order_acq_rel);
}

bool SelectedResolutionMatchesMonitor(HMONITOR monitor) {
    MONITORINFO monitorInfo{sizeof(monitorInfo)};
    if (!monitor || !GetMonitorInfoW(monitor, &monitorInfo)) return false;

    const auto& video = CurrentVideoPreset();
    const int monitorWidth = monitorInfo.rcMonitor.right - monitorInfo.rcMonitor.left;
    const int monitorHeight = monitorInfo.rcMonitor.bottom - monitorInfo.rcMonitor.top;
    return video.width == monitorWidth && video.height == monitorHeight;
}

void RestoreOneToOneWindow(HWND hwnd) {
    if (!hwnd) return;
    const auto& video = CurrentVideoPreset();
    const HMONITOR monitor = MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
    MONITORINFO info{sizeof(info)};
    if (!monitor || !GetMonitorInfoW(monitor, &info)) return;
    if (SelectedResolutionMatchesMonitor(monitor)) {
        if (!ViewerState().fullscreen) ToggleFullscreen(hwnd);
        hudContent->store(TransientHudContent::OneToOne, std::memory_order_release);
    } else {
        const DWORD style = static_cast<DWORD>(ViewerState().fullscreen ? ViewerState().previousStyle : GetWindowLongPtrW(hwnd, GWL_STYLE));
        const SIZE outer = OuterSizeForClientPixels(video.width, video.height, style,
            static_cast<DWORD>(GetWindowLongPtrW(hwnd, GWL_EXSTYLE)), EffectiveMonitorDpi(monitor, hwnd));
        const int workWidth = info.rcWork.right - info.rcWork.left;
        const int workHeight = info.rcWork.bottom - info.rcWork.top;
        if (outer.cx <= workWidth && outer.cy <= workHeight) {
            if (ViewerState().fullscreen) ToggleFullscreen(hwnd, false, false);
            SetWindowPos(hwnd, nullptr, info.rcWork.left + (workWidth - outer.cx) / 2,
                         info.rcWork.top + (workHeight - outer.cy) / 2, outer.cx, outer.cy,
                         SWP_NOZORDER | SWP_NOACTIVATE);
            outputGeneration->fetch_add(1, std::memory_order_acq_rel);
            hudContent->store(TransientHudContent::OneToOne, std::memory_order_release);
        } else {
            hudContent->store(TransientHudContent::OneToOneUnavailable, std::memory_order_release);
        }
    }
    hudUntilMs->store(GetTickCount64() + 1500, std::memory_order_release);
    overlayGeneration->fetch_add(1, std::memory_order_relaxed);
}
