#include <WebView2.h>
#include <cmath>
#include <combaseapi.h>
#include <dcomp.h>
#include <dwmapi.h>
#include <nlohmann/json.hpp>
#include <string>
#include <wil/com.h>
#include <windows.h>
#include <windowsx.h>
#include <winuser.h>
#include <wrl.h>

#pragma comment(lib, "dcomp.lib")
#pragma comment(lib, "dwmapi.lib")

using Microsoft::WRL::Callback;
using Microsoft::WRL::ComPtr;
using json = nlohmann::json;

constexpr UINT_PTR TIMER_ID_MOVE_WEBVIEW2_DRAW_NATIVE_TITLEBAR = 1;

namespace
{
constexpr wchar_t kWebView2DrawNativeTitlebarWindowClassName[] =
    L"WebView2DrawNativeTitlebarWindow";
constexpr wchar_t kWebView2DrawNativeTitlebarWindowTitle[] =
    L"WebView2 Draw Native Titlebar";
constexpr int kWebView2DrawNativeTitlebarWindowWidth = 980;
constexpr int kWebView2DrawNativeTitlebarWindowHeight = 720;
constexpr wchar_t kWebView2DrawNativeTitlebarHostName[] =
    L"webview2drawnativetitlebar";
constexpr wchar_t kWebView2DrawNativeTitlebarHtmlFolderPath[] =
    L"C:"
    L"\\Users\\sonnycalcr\\EDisk\\CppCodes\\DraftCodes\\webview2_draw_"
    L"nativetitlebar\\html";

HWND g_hwnd = nullptr;
ComPtr<ICoreWebView2Controller> g_controller;
ComPtr<ICoreWebView2CompositionController> g_compositionController;
ComPtr<ICoreWebView2> g_webview;
ComPtr<IDCompositionDevice> g_dcompDevice;
ComPtr<IDCompositionTarget> g_dcompTarget;
ComPtr<IDCompositionVisual> g_dcompRootVisual;
RECT g_maximizeButtonRect{};
bool g_hasMaximizeButtonRect = false;
bool g_isMaximizeButtonHover = false;

std::wstring GetWebView2DrawNativeTitlebarPageUrl()
{
    return std::wstring(L"https://") + kWebView2DrawNativeTitlebarHostName +
           L"/index.html";
}

std::string WideToUtf8(const std::wstring &value)
{
    if (value.empty())
    {
        return {};
    }

    const int size = WideCharToMultiByte(CP_UTF8, 0, value.c_str(), -1, nullptr,
                                         0, nullptr, nullptr);
    if (size <= 1)
    {
        return {};
    }

    std::string result(static_cast<size_t>(size - 1), '\0');
    WideCharToMultiByte(CP_UTF8, 0, value.c_str(), -1, result.data(), size,
                        nullptr, nullptr);
    return result;
}

std::wstring Utf8ToWide(const std::string &value)
{
    if (value.empty())
    {
        return {};
    }

    const int size =
        MultiByteToWideChar(CP_UTF8, 0, value.c_str(), -1, nullptr, 0);
    if (size <= 1)
    {
        return {};
    }

    std::wstring result(static_cast<size_t>(size - 1), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, value.c_str(), -1, result.data(), size);
    return result;
}

bool IsPointInMaximizeButton(HWND hwnd, POINT screenPoint)
{
    if (!g_hasMaximizeButtonRect)
    {
        return false;
    }

    POINT clientPoint = screenPoint;
    ScreenToClient(hwnd, &clientPoint);
    return PtInRect(&g_maximizeButtonRect, clientPoint) != FALSE;
}

void PostMaximizeButtonEvent(const char *eventName)
{
    if (!g_webview || !eventName)
    {
        return;
    }

    nlohmann::json payload = {{"type", "maxButtonEvent"},
                              {"data", {{"event", eventName}}}};

    const std::wstring message = Utf8ToWide(payload.dump());
    g_webview->PostWebMessageAsJson(message.c_str());
}

std::wstring GetUserDataFolderPath()
{
    wchar_t tempPath[MAX_PATH]{};
    const DWORD length = GetTempPathW(MAX_PATH, tempPath);
    if (length == 0 || length >= MAX_PATH)
    {
        return L".\\webview2-user-data";
    }

    std::wstring root(tempPath);
    root += L"Win32WebviewTemplate";
    CreateDirectoryW(root.c_str(), nullptr);

    std::wstring path = root + L"\\WebView2";
    CreateDirectoryW(path.c_str(), nullptr);
    return path;
}

void ShowWebViewError(HWND hwnd, const wchar_t *message, HRESULT hr = S_OK)
{
    wchar_t buffer[512]{};
    if (SUCCEEDED(hr))
    {
        swprintf_s(buffer, L"%ls", message);
    }
    else
    {
        swprintf_s(buffer, L"%ls\nHRESULT: 0x%08X", message,
                   static_cast<unsigned int>(hr));
    }

    MessageBoxW(hwnd, buffer, L"WebView2", MB_OK | MB_ICONERROR);
}

void ResizeWebView(HWND hwnd)
{
    if (!g_controller)
    {
        return;
    }

    RECT bounds{};
    GetClientRect(hwnd, &bounds);
    g_controller->put_Bounds(bounds);
}

HRESULT EnsureCompositionVisualTree(HWND hwnd)
{
    if (g_dcompDevice && g_dcompTarget && g_dcompRootVisual)
    {
        return S_OK;
    }

    HRESULT hr = DCompositionCreateDevice(
        nullptr, __uuidof(IDCompositionDevice),
        reinterpret_cast<void **>(g_dcompDevice.GetAddressOf()));
    if (FAILED(hr))
    {
        return hr;
    }

    hr = g_dcompDevice->CreateTargetForHwnd(hwnd, TRUE, &g_dcompTarget);
    if (FAILED(hr))
    {
        return hr;
    }

    hr = g_dcompDevice->CreateVisual(&g_dcompRootVisual);
    if (FAILED(hr))
    {
        return hr;
    }

    hr = g_dcompTarget->SetRoot(g_dcompRootVisual.Get());
    if (FAILED(hr))
    {
        return hr;
    }

    return g_dcompDevice->Commit();
}

UINT32 GetMouseVirtualKeys(WPARAM wParam)
{
    UINT32 keys = COREWEBVIEW2_MOUSE_EVENT_VIRTUAL_KEYS_NONE;
    if (wParam & MK_LBUTTON)
    {
        keys |= COREWEBVIEW2_MOUSE_EVENT_VIRTUAL_KEYS_LEFT_BUTTON;
    }
    if (wParam & MK_RBUTTON)
    {
        keys |= COREWEBVIEW2_MOUSE_EVENT_VIRTUAL_KEYS_RIGHT_BUTTON;
    }
    if (wParam & MK_MBUTTON)
    {
        keys |= COREWEBVIEW2_MOUSE_EVENT_VIRTUAL_KEYS_MIDDLE_BUTTON;
    }
    if (wParam & MK_SHIFT)
    {
        keys |= COREWEBVIEW2_MOUSE_EVENT_VIRTUAL_KEYS_SHIFT;
    }
    if (wParam & MK_CONTROL)
    {
        keys |= COREWEBVIEW2_MOUSE_EVENT_VIRTUAL_KEYS_CONTROL;
    }
    if (wParam & MK_XBUTTON1)
    {
        keys |= COREWEBVIEW2_MOUSE_EVENT_VIRTUAL_KEYS_X_BUTTON1;
    }
    if (wParam & MK_XBUTTON2)
    {
        keys |= COREWEBVIEW2_MOUSE_EVENT_VIRTUAL_KEYS_X_BUTTON2;
    }
    return keys;
}

bool ForwardMouseMessageToWebView(HWND hwnd, UINT message, WPARAM wParam,
                                  LPARAM lParam)
{
    if (!g_compositionController)
    {
        return false;
    }

    COREWEBVIEW2_MOUSE_EVENT_KIND kind{};
    UINT32 mouseData = 0;
    bool handled = true;

    switch (message)
    {
    case WM_MOUSEMOVE:
        kind = COREWEBVIEW2_MOUSE_EVENT_KIND_MOVE;
        break;
    case WM_LBUTTONDOWN:
        kind = COREWEBVIEW2_MOUSE_EVENT_KIND_LEFT_BUTTON_DOWN;
        SetFocus(hwnd);
        break;
    case WM_LBUTTONUP:
        kind = COREWEBVIEW2_MOUSE_EVENT_KIND_LEFT_BUTTON_UP;
        break;
    case WM_LBUTTONDBLCLK:
        kind = COREWEBVIEW2_MOUSE_EVENT_KIND_LEFT_BUTTON_DOUBLE_CLICK;
        SetFocus(hwnd);
        break;
    case WM_RBUTTONDOWN:
        kind = COREWEBVIEW2_MOUSE_EVENT_KIND_RIGHT_BUTTON_DOWN;
        SetFocus(hwnd);
        break;
    case WM_RBUTTONUP:
        kind = COREWEBVIEW2_MOUSE_EVENT_KIND_RIGHT_BUTTON_UP;
        break;
    case WM_RBUTTONDBLCLK:
        kind = COREWEBVIEW2_MOUSE_EVENT_KIND_RIGHT_BUTTON_DOUBLE_CLICK;
        SetFocus(hwnd);
        break;
    case WM_MBUTTONDOWN:
        kind = COREWEBVIEW2_MOUSE_EVENT_KIND_MIDDLE_BUTTON_DOWN;
        SetFocus(hwnd);
        break;
    case WM_MBUTTONUP:
        kind = COREWEBVIEW2_MOUSE_EVENT_KIND_MIDDLE_BUTTON_UP;
        break;
    case WM_MBUTTONDBLCLK:
        kind = COREWEBVIEW2_MOUSE_EVENT_KIND_MIDDLE_BUTTON_DOUBLE_CLICK;
        SetFocus(hwnd);
        break;
    case WM_XBUTTONDOWN:
        kind = COREWEBVIEW2_MOUSE_EVENT_KIND_X_BUTTON_DOWN;
        mouseData = GET_XBUTTON_WPARAM(wParam);
        SetFocus(hwnd);
        break;
    case WM_XBUTTONUP:
        kind = COREWEBVIEW2_MOUSE_EVENT_KIND_X_BUTTON_UP;
        mouseData = GET_XBUTTON_WPARAM(wParam);
        break;
    case WM_XBUTTONDBLCLK:
        kind = COREWEBVIEW2_MOUSE_EVENT_KIND_X_BUTTON_DOUBLE_CLICK;
        mouseData = GET_XBUTTON_WPARAM(wParam);
        SetFocus(hwnd);
        break;
    case WM_MOUSEWHEEL:
        kind = COREWEBVIEW2_MOUSE_EVENT_KIND_WHEEL;
        mouseData = static_cast<UINT32>(GET_WHEEL_DELTA_WPARAM(wParam));
        break;
    case WM_MOUSEHWHEEL:
        kind = COREWEBVIEW2_MOUSE_EVENT_KIND_HORIZONTAL_WHEEL;
        mouseData = static_cast<UINT32>(GET_WHEEL_DELTA_WPARAM(wParam));
        break;
    case WM_MOUSELEAVE:
        kind = COREWEBVIEW2_MOUSE_EVENT_KIND_LEAVE;
        break;
    default:
        handled = false;
        break;
    }

    if (!handled)
    {
        return false;
    }

    POINT point{};
    if (message == WM_MOUSEWHEEL || message == WM_MOUSEHWHEEL)
    {
        point.x = GET_X_LPARAM(lParam);
        point.y = GET_Y_LPARAM(lParam);
        ScreenToClient(hwnd, &point);
    }
    else
    {
        point.x = GET_X_LPARAM(lParam);
        point.y = GET_Y_LPARAM(lParam);
    }

    if (message == WM_MOUSEMOVE)
    {
        TRACKMOUSEEVENT tme{};
        tme.cbSize = sizeof(tme);
        tme.dwFlags = TME_LEAVE;
        tme.hwndTrack = hwnd;
        TrackMouseEvent(&tme);
    }

    g_compositionController->SendMouseInput(
        kind,
        static_cast<COREWEBVIEW2_MOUSE_EVENT_VIRTUAL_KEYS>(
            GetMouseVirtualKeys(wParam)),
        mouseData, point);
    return true;
}

HRESULT OnControllerCreated(HWND hwnd, HRESULT result,
                            ICoreWebView2CompositionController *controller)
{
    if (FAILED(result) || !controller)
    {
        ShowWebViewError(
            hwnd, L"Failed to create the WebView2 composition controller.",
            result);
        return FAILED(result) ? result : E_FAIL;
    }

    g_compositionController = controller;
    if (FAILED(g_compositionController.As(&g_controller)))
    {
        ShowWebViewError(hwnd, L"Failed to get the base WebView2 controller.");
        return E_NOINTERFACE;
    }

    g_controller->get_CoreWebView2(g_webview.GetAddressOf());
    if (!g_webview)
    {
        ShowWebViewError(hwnd, L"Failed to get the CoreWebView2 instance.");
        return E_FAIL;
    }

    ComPtr<ICoreWebView2_3> webview3;
    if (FAILED(g_webview.As(&webview3)))
    {
        ShowWebViewError(hwnd, L"Failed to get ICoreWebView2_3.");
        return E_FAIL;
    }

    const HRESULT mappingResult = webview3->SetVirtualHostNameToFolderMapping(
        kWebView2DrawNativeTitlebarHostName,
        kWebView2DrawNativeTitlebarHtmlFolderPath,
        COREWEBVIEW2_HOST_RESOURCE_ACCESS_KIND_ALLOW);
    if (FAILED(mappingResult))
    {
        ShowWebViewError(hwnd, L"Failed to map the webview2 dist folder.",
                         mappingResult);
        return mappingResult;
    }

    const HRESULT compositionResult = EnsureCompositionVisualTree(hwnd);
    if (FAILED(compositionResult))
    {
        ShowWebViewError(hwnd, L"Failed to initialize DirectComposition.",
                         compositionResult);
        return compositionResult;
    }

    const HRESULT rootVisualResult =
        g_compositionController->put_RootVisualTarget(g_dcompRootVisual.Get());
    if (FAILED(rootVisualResult))
    {
        ShowWebViewError(hwnd, L"Failed to attach the WebView root visual.",
                         rootVisualResult);
        return rootVisualResult;
    }

    g_dcompDevice->Commit();
    ResizeWebView(hwnd);

    const HRESULT navigateResult =
        g_webview->Navigate(GetWebView2DrawNativeTitlebarPageUrl().c_str());
    if (FAILED(navigateResult))
    {
        ShowWebViewError(hwnd, L"Failed to navigate to the webview2 page.",
                         navigateResult);
        return navigateResult;
    }

    /* 处理 js 发过来的消息 */
    g_webview->add_WebMessageReceived(
        Microsoft::WRL::Callback<ICoreWebView2WebMessageReceivedEventHandler>(
            [hwnd](ICoreWebView2 *sender,
                   ICoreWebView2WebMessageReceivedEventArgs *args) -> HRESULT {
                wil::unique_cotaskmem_string message;
                HRESULT hr = args->TryGetWebMessageAsString(&message);
                if (SUCCEEDED(hr) && message.get())
                {
                    std::wstring msg(message.get());
                    // 解析 msg，执行相应操作
                    json val = json::parse(WideToUtf8(msg));
                    std::string type = val.at("type").get<std::string>();
                    /* 使窗口可拖动 */
                    if (type == "dragStart")
                    {
                        ReleaseCapture();
                        PostMessage(hwnd, WM_NCLBUTTONDOWN, HTCAPTION, 0);
                    }
                    else if (type == "resizeHitTest" || type == "resizeStart")
                    {
                        std::string hit = val.at("data").get<std::string>();
                        int hitTest = HTCLIENT;
                        if (hit == "left")
                        {
                            hitTest = HTLEFT;
                        }
                        else if (hit == "right")
                        {
                            hitTest = HTRIGHT;
                        }
                        else if (hit == "top")
                        {
                            hitTest = HTTOP;
                        }
                        else if (hit == "bottom")
                        {
                            hitTest = HTBOTTOM;
                        }
                        else if (hit == "left-top")
                        {
                            hitTest = HTTOPLEFT;
                        }
                        else if (hit == "right-top")
                        {
                            hitTest = HTTOPRIGHT;
                        }
                        else if (hit == "left-bottom")
                        {
                            hitTest = HTBOTTOMLEFT;
                        }
                        else if (hit == "right-bottom")
                        {
                            hitTest = HTBOTTOMRIGHT;
                        }
                        if (hitTest != HTCLIENT)
                        {
                            ReleaseCapture();
                            PostMessage(hwnd, WM_NCLBUTTONDOWN, hitTest, 0);
                        }
                    }
                    else if (type == "focus")
                    {
                        BringWindowToTop(hwnd);
                        SetForegroundWindow(hwnd);
                        SetActiveWindow(hwnd);
                        SetFocus(hwnd);
                    }
                    else if (type == "windowControl")
                    {
                        std::string value = val.at("data").get<std::string>();
                        if (value == "minimize")
                        {
                            ShowWindow(hwnd, SW_MINIMIZE);
                        }
                        else if (value == "maximize")
                        {
                            ShowWindow(hwnd, SW_MAXIMIZE);
                        }
                        else if (value == "restore")
                        {
                            ShowWindow(hwnd, SW_RESTORE);
                        }
                        else if (value == "close")
                        {
                            PostMessage(hwnd, WM_CLOSE, 0, 0);
                        }
                    }
                    else if (type == "maximizeButtonRect")
                    {
                        if (!val.contains("data"))
                        {
                            return S_OK;
                        }

                        const auto &data = val.at("data");
                        const double x = data.value("x", 0.0);
                        const double y = data.value("y", 0.0);
                        const double width = data.value("width", 0.0);
                        const double height = data.value("height", 0.0);
                        double scale = data.value("dpr", 0.0);
                        if (scale <= 0.0)
                        {
                            scale = static_cast<double>(GetDpiForWindow(hwnd)) /
                                    96.0;
                        }

                        const int left =
                            static_cast<int>(std::lround(x * scale));
                        const int top =
                            static_cast<int>(std::lround(y * scale));
                        const int right =
                            static_cast<int>(std::lround((x + width) * scale));
                        const int bottom =
                            static_cast<int>(std::lround((y + height) * scale));

                        g_maximizeButtonRect = {left, top, right, bottom};
                        g_hasMaximizeButtonRect = true;
                    }
                }
                return S_OK;
            })
            .Get(),
        nullptr);

    return S_OK;
}

void InitWebView(HWND hwnd)
{
    const std::wstring userDataFolder = GetUserDataFolderPath();
    CreateCoreWebView2EnvironmentWithOptions(
        nullptr, userDataFolder.c_str(), nullptr,
        Callback<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler>(
            [hwnd](HRESULT result, ICoreWebView2Environment *env) -> HRESULT {
                if (FAILED(result) || !env)
                {
                    ShowWebViewError(
                        hwnd, L"Failed to create the WebView2 environment.",
                        result);
                    return FAILED(result) ? result : E_FAIL;
                }

                ComPtr<ICoreWebView2Environment3> env3;
                if (FAILED(env->QueryInterface(IID_PPV_ARGS(&env3))) || !env3)
                {
                    ShowWebViewError(hwnd,
                                     L"Failed to get ICoreWebView2Environment3 "
                                     L"for composition.");
                    return E_NOINTERFACE;
                }

                return env3->CreateCoreWebView2CompositionController(
                    hwnd,
                    Callback<
                        ICoreWebView2CreateCoreWebView2CompositionControllerCompletedHandler>(
                        [hwnd](HRESULT controllerResult,
                               ICoreWebView2CompositionController *controller)
                            -> HRESULT {
                            return OnControllerCreated(hwnd, controllerResult,
                                                       controller);
                        })
                        .Get());
            })
            .Get());
}

int GetTopNcInsetForWindow(HWND hwnd)
{
    const UINT dpi = GetDpiForWindow(hwnd);
    const DWORD style = static_cast<DWORD>(GetWindowLongPtr(hwnd, GWL_STYLE));
    const DWORD exStyle =
        static_cast<DWORD>(GetWindowLongPtr(hwnd, GWL_EXSTYLE));

    RECT withCaption{0, 0, 0, 0};
    RECT withoutCaption{0, 0, 0, 0};

    AdjustWindowRectExForDpi(&withCaption, style, FALSE, exStyle, dpi);
    AdjustWindowRectExForDpi(&withoutCaption, style & ~WS_CAPTION, FALSE,
                             exStyle, dpi);

    const int captionInset = withoutCaption.top - withCaption.top;
    const int frameInset = GetSystemMetricsForDpi(SM_CYSIZEFRAME, dpi) +
                           GetSystemMetricsForDpi(SM_CXPADDEDBORDER, dpi);

    return captionInset + frameInset;
}

void PostWebView2DrawNativeTitlebarWindowState(HWND hwnd)
{
    if (!::g_webview)
    {
        return;
    }

    nlohmann::json payload = {
        {"type", "windowState"},
        {"data", {{"isMaximized", IsZoomed(hwnd) != FALSE}}}};

    const std::wstring message = Utf8ToWide(payload.dump());
    ::g_webview->PostWebMessageAsJson(message.c_str());
}

LRESULT CALLBACK WndProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam)
{
    switch (message)
    {
    case WM_CREATE:
        InitWebView(hwnd);
        return 0;

    case WM_TIMER: {
        if (wParam == TIMER_ID_MOVE_WEBVIEW2_DRAW_NATIVE_TITLEBAR)
        {
            KillTimer(hwnd, TIMER_ID_MOVE_WEBVIEW2_DRAW_NATIVE_TITLEBAR);
            if (::g_webview)
            {
                // 移动窗口
                SetWindowPos( //
                    hwnd,     //
                    0,        //
                    300,      //
                    300,      //
                    1400,     //
                    1080,     //
                    SWP_SHOWWINDOW);
                break;
            }
            else
            {
                // 如果 webview 还没准备好，再等一会
                SetTimer(hwnd, TIMER_ID_MOVE_WEBVIEW2_DRAW_NATIVE_TITLEBAR, 100,
                         nullptr);
            }
        }
        break;
    }

    case WM_NCCALCSIZE: {
        if (wParam)
        {
            NCCALCSIZE_PARAMS *params =
                reinterpret_cast<NCCALCSIZE_PARAMS *>(lParam);
            const LRESULT defResult =
                DefWindowProc(hwnd, message, wParam, lParam);

            if (!IsZoomed(hwnd))
            {
                params->rgrc[0].top -= GetTopNcInsetForWindow(hwnd);
            }
            else
            {
                params->rgrc[0].top -= GetSystemMetrics(SM_CYCAPTION);
            }

            return defResult;
        }
        break;
    }

    case WM_NCHITTEST: {
        const LRESULT result = DefWindowProcW(hwnd, message, wParam, lParam);
        if (result == HTCLIENT && g_hasMaximizeButtonRect)
        {
            POINT screenPoint{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
            if (IsPointInMaximizeButton(hwnd, screenPoint))
            {
                return HTMAXBUTTON;
            }
        }
        return result;
    }

    case WM_SIZE: {
        if (::g_webview)
        {
            ResizeWebView(hwnd);
            PostWebView2DrawNativeTitlebarWindowState(hwnd);
        }
        break;
    }

    case WM_MOVE:
    case WM_MOVING:
    case WM_WINDOWPOSCHANGED:
        if (g_controller)
        {
            g_controller->NotifyParentWindowPositionChanged();
        }
        break;

    case WM_SETFOCUS:
        if (g_controller)
        {
            g_controller->MoveFocus(
                COREWEBVIEW2_MOVE_FOCUS_REASON_PROGRAMMATIC);
        }
        break;

    case WM_MOUSEMOVE:
    case WM_MOUSELEAVE:
    case WM_LBUTTONDOWN:
    case WM_LBUTTONUP:
    case WM_LBUTTONDBLCLK:
    case WM_RBUTTONDOWN:
    case WM_RBUTTONUP:
    case WM_RBUTTONDBLCLK:
    case WM_MBUTTONDOWN:
    case WM_MBUTTONUP:
    case WM_MBUTTONDBLCLK:
    case WM_XBUTTONDOWN:
    case WM_XBUTTONUP:
    case WM_XBUTTONDBLCLK:
    case WM_MOUSEWHEEL:
    case WM_MOUSEHWHEEL:
        if (ForwardMouseMessageToWebView(hwnd, message, wParam, lParam))
        {
            if (message == WM_XBUTTONDOWN || message == WM_XBUTTONUP ||
                message == WM_XBUTTONDBLCLK)
            {
                return TRUE;
            }
            return 0;
        }
        break;

    case WM_SETCURSOR:
        if (g_compositionController && LOWORD(lParam) == HTCLIENT)
        {
            UINT32 cursorId = 0;
            if (SUCCEEDED(
                    g_compositionController->get_SystemCursorId(&cursorId)) &&
                cursorId != 0)
            {
                SetCursor(LoadCursorW(nullptr, MAKEINTRESOURCEW(cursorId)));
                return TRUE;
            }
        }
        break;

    case WM_NCMOUSEMOVE: {
        POINT screenPoint{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
        if (IsPointInMaximizeButton(hwnd, screenPoint))
        {
            if (!g_isMaximizeButtonHover)
            {
                g_isMaximizeButtonHover = true;
                PostMaximizeButtonEvent("enter");
            }

            TRACKMOUSEEVENT tme{};
            tme.cbSize = sizeof(tme);
            tme.dwFlags = TME_LEAVE | TME_NONCLIENT;
            tme.hwndTrack = hwnd;
            TrackMouseEvent(&tme);
            return 0;
        }
        break;
    }

    case WM_NCMOUSELEAVE:
        if (g_isMaximizeButtonHover)
        {
            g_isMaximizeButtonHover = false;
            PostMaximizeButtonEvent("leave");
        }
        break;

    case WM_NCLBUTTONDOWN: {
        POINT screenPoint{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
        if (IsPointInMaximizeButton(hwnd, screenPoint))
        {
            PostMaximizeButtonEvent("down");
            return 0;
        }
        break;
    }

    case WM_NCLBUTTONUP: {
        POINT screenPoint{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
        if (IsPointInMaximizeButton(hwnd, screenPoint))
        {
            PostMaximizeButtonEvent("up");
            return 0;
        }
        break;
    }

    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }

    return DefWindowProcW(hwnd, message, wParam, lParam);
}
} // namespace

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int showCommand)
{
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    const HRESULT comResult = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    if (FAILED(comResult))
    {
        ShowWebViewError(nullptr, L"Failed to initialize COM.", comResult);
        return 1;
    }

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = WndProc;
    wc.hInstance = instance;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = kWebView2DrawNativeTitlebarWindowClassName;
    wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
    if (!RegisterClassExW(&wc))
    {
        CoUninitialize();
        return 1;
    }

    g_hwnd = CreateWindowExW(                       //
        WS_EX_DLGMODALFRAME,                        //
        kWebView2DrawNativeTitlebarWindowClassName, //
        kWebView2DrawNativeTitlebarWindowTitle,     //
        WS_OVERLAPPEDWINDOW,                        //
        CW_USEDEFAULT,                              //
        CW_USEDEFAULT,                              //
        kWebView2DrawNativeTitlebarWindowWidth,     //
        kWebView2DrawNativeTitlebarWindowHeight,    //
        nullptr,                                    //
        nullptr,                                    //
        instance,                                   //
        nullptr);
    if (!g_hwnd)
    {
        CoUninitialize();
        return 1;
    }

    BOOL dark = TRUE;
    DwmSetWindowAttribute(g_hwnd, DWMWA_USE_IMMERSIVE_DARK_MODE, &dark,
                          sizeof(dark));

    MARGINS margins = {0, 0, 0, 0};
    DwmExtendFrameIntoClientArea(g_hwnd, &margins);

    DWM_WINDOW_CORNER_PREFERENCE corner = DWMWCP_ROUND;
    DwmSetWindowAttribute(g_hwnd, DWMWA_WINDOW_CORNER_PREFERENCE, &corner,
                          sizeof(corner));

    DWM_SYSTEMBACKDROP_TYPE backdrop = DWMSBT_MAINWINDOW;
    DwmSetWindowAttribute(g_hwnd, DWMWA_SYSTEMBACKDROP_TYPE, &backdrop,
                          sizeof(backdrop));

    COLORREF color = RGB(32, 32, 32);
    DwmSetWindowAttribute(g_hwnd, DWMWA_CAPTION_COLOR, &color, sizeof(color));

    ShowWindow(g_hwnd, showCommand);
    UpdateWindow(g_hwnd);

    SetTimer(g_hwnd, TIMER_ID_MOVE_WEBVIEW2_DRAW_NATIVE_TITLEBAR, 200, nullptr);

    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0) > 0)
    {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    CoUninitialize();
    return static_cast<int>(msg.wParam);
}
