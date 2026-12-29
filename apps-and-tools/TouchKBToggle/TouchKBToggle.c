#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <objbase.h>
#include <shellapi.h>

// Custom CRT-free memset/memcpy in case optimizer emits calls under /NODEFAULTLIB
#pragma function(memset, memcpy)
void * __cdecl memset(void *dst, int val, size_t count) {
    unsigned char *p = (unsigned char *)dst;
    while (count--) *p++ = (unsigned char)val;
    return dst;
}
void * __cdecl memcpy(void *dst, const void *src, size_t count) {
    unsigned char *d = (unsigned char *)dst;
    const unsigned char *s = (const unsigned char *)src;
    while (count--) *d++ = *s++;
    return dst;
}

// CLSID_UIHostNoLaunch = {4CE576FA-83DC-4F88-951C-9D0782B4E376}
static const GUID CLSID_UIHostNoLaunch_ = {
    0x4CE576FA, 0x83DC, 0x4F88, { 0x95, 0x1C, 0x9D, 0x07, 0x82, 0xB4, 0xE3, 0x76 }
};
// IID_ITipInvocation = {37C994E7-432B-4834-A2F7-DCE1F13B834B}
static const GUID IID_ITipInvocation_ = {
    0x37C994E7, 0x432B, 0x4834, { 0xA2, 0xF7, 0xDC, 0xE1, 0xF1, 0x3B, 0x83, 0x4B }
};

typedef struct ITipInvocation ITipInvocation;
typedef struct ITipInvocationVtbl {
    HRESULT (STDMETHODCALLTYPE *QueryInterface)(ITipInvocation *This, REFIID riid, void **ppvObject);
    ULONG   (STDMETHODCALLTYPE *AddRef)(ITipInvocation *This);
    ULONG   (STDMETHODCALLTYPE *Release)(ITipInvocation *This);
    HRESULT (STDMETHODCALLTYPE *Toggle)(ITipInvocation *This, HWND hwnd);
} ITipInvocationVtbl;
struct ITipInvocation {
    const ITipInvocationVtbl *lpVtbl;
};

static const WCHAR g_TabTipPath[] = L"C:\\Program Files\\Common Files\\microsoft shared\\ink\\TabTip.exe";
static const WCHAR g_ClassName[]  = L"SiliciumTouchKBPillWnd";
static const WCHAR g_MutexName[]  = L"Local\\SiliciumTouchKBToggle";

#define CMD_TOGGLE   1001
#define CMD_SETTINGS 1002
#define CMD_EXIT     1003

static void ToggleModernTouchKeyboard(void) {
    HRESULT hrCo = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    ITipInvocation *tip = NULL;
    HRESULT hr = CoCreateInstance(
        &CLSID_UIHostNoLaunch_,
        NULL,
        CLSCTX_INPROC_HANDLER | CLSCTX_LOCAL_SERVER,
        &IID_ITipInvocation_,
        (void **)&tip
    );
    if (FAILED(hr) || !tip) {
        ShellExecuteW(NULL, L"open", g_TabTipPath, NULL, NULL, SW_SHOWNORMAL);
        Sleep(300);
        hr = CoCreateInstance(
            &CLSID_UIHostNoLaunch_,
            NULL,
            CLSCTX_INPROC_HANDLER | CLSCTX_LOCAL_SERVER,
            &IID_ITipInvocation_,
            (void **)&tip
        );
    }
    if (SUCCEEDED(hr) && tip) {
        tip->lpVtbl->Toggle(tip, GetDesktopWindow());
        tip->lpVtbl->Release(tip);
    }
    if (SUCCEEDED(hrCo)) {
        CoUninitialize();
    }
}

static BOOL CmdHasFloatFlag(const WCHAR *cmd) {
    if (!cmd) return FALSE;
    const WCHAR *needle = L"--float";
    for (const WCHAR *p = cmd; *p; p++) {
        int i = 0;
        while (needle[i]) {
            WCHAR a = p[i];
            WCHAR b = needle[i];
            if (a >= L'A' && a <= L'Z') a += 32;
            if (a != b) break;
            i++;
        }
        if (!needle[i]) {
            WCHAR next = p[i];
            if (next == 0 || next == L' ' || next == L'\t' || next == L'"') {
                return TRUE;
            }
        }
    }
    return FALSE;
}

static int g_BtnSize = 48;
static BOOL g_Dragging = FALSE;
static BOOL g_Moved = FALSE;
static POINT g_StartCursor = { 0, 0 };
static POINT g_StartWnd = { 0, 0 };

static void ClampToWorkArea(int *px, int *py, int sz) {
    RECT wa;
    if (!SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0)) {
        wa.left = 0;
        wa.top = 0;
        wa.right = GetSystemMetrics(SM_CXSCREEN);
        wa.bottom = GetSystemMetrics(SM_CYSCREEN);
    }
    if (*px < wa.left + 4) *px = wa.left + 4;
    if (*py < wa.top + 4) *py = wa.top + 4;
    if (*px + sz > wa.right - 4) *px = wa.right - sz - 4;
    if (*py + sz > wa.bottom - 4) *py = wa.bottom - sz - 4;
}

static void PositionDefaultCorner(HWND hwnd) {
    RECT wa;
    if (!SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0)) {
        wa.left = 0;
        wa.top = 0;
        wa.right = GetSystemMetrics(SM_CXSCREEN);
        wa.bottom = GetSystemMetrics(SM_CYSCREEN);
    }
    int margin = (g_BtnSize * 20) / 100;
    int x = wa.right - g_BtnSize - margin;
    int y = wa.bottom - g_BtnSize - margin;
    ClampToWorkArea(&x, &y, g_BtnSize);
    SetWindowPos(hwnd, HWND_TOPMOST, x, y, g_BtnSize, g_BtnSize,
        SWP_NOACTIVATE | SWP_SHOWWINDOW);
}

static void DrawKeyboardGlyph(HDC hdc, int w, int h) {
    RECT rc = { 0, 0, w, h };
    HBRUSH bgBrush = CreateSolidBrush(RGB(26, 28, 34));
    FillRect(hdc, &rc, bgBrush);
    DeleteObject(bgBrush);

    // Outer subtle border
    int rad = (w * 28) / 100;
    HPEN borderPen = CreatePen(PS_SOLID, 1, RGB(90, 98, 115));
    HGDIOBJ oldPen = SelectObject(hdc, borderPen);
    HGDIOBJ oldBrush = SelectObject(hdc, GetStockObject(NULL_BRUSH));
    RoundRect(hdc, 1, 1, w - 1, h - 1, rad, rad);
    SelectObject(hdc, oldBrush);
    SelectObject(hdc, oldPen);
    DeleteObject(borderPen);

    // Keyboard body rectangle
    int kbL = (w * 18) / 100;
    int kbR = w - kbL;
    int kbT = (h * 28) / 100;
    int kbB = h - kbT;
    HPEN kbPen = CreatePen(PS_SOLID, (w >= 64) ? 2 : 1, RGB(240, 244, 252));
    oldPen = SelectObject(hdc, kbPen);
    oldBrush = SelectObject(hdc, GetStockObject(NULL_BRUSH));
    RoundRect(hdc, kbL, kbT, kbR, kbB, (w * 12) / 100, (w * 12) / 100);
    SelectObject(hdc, oldBrush);
    SelectObject(hdc, oldPen);
    DeleteObject(kbPen);

    // Key dots inside the keyboard
    HBRUSH keyBrush = CreateSolidBrush(RGB(240, 244, 252));
    int innerL = kbL + (w * 8) / 100;
    int innerR = kbR - (w * 8) / 100;
    int innerW = innerR - innerL;
    int innerH = kbB - kbT;
    int keyH = (innerH * 15) / 100;
    if (keyH < 2) keyH = 2;

    // Row 1 (5 keys)
    int y1 = kbT + (innerH * 22) / 100;
    int colW = innerW / 5;
    int keyW = (colW * 70) / 100;
    if (keyW < 2) keyW = 2;
    for (int i = 0; i < 5; i++) {
        int kx = innerL + i * colW + (colW - keyW) / 2;
        RECT kr = { kx, y1, kx + keyW, y1 + keyH };
        FillRect(hdc, &kr, keyBrush);
    }

    // Row 2 (4 keys)
    int y2 = kbT + (innerH * 46) / 100;
    int colW2 = innerW / 4;
    int keyW2 = (colW2 * 70) / 100;
    if (keyW2 < 2) keyW2 = 2;
    for (int i = 0; i < 4; i++) {
        int kx = innerL + i * colW2 + (colW2 - keyW2) / 2;
        RECT kr = { kx, y2, kx + keyW2, y2 + keyH };
        FillRect(hdc, &kr, keyBrush);
    }

    // Spacebar row
    int y3 = kbT + (innerH * 70) / 100;
    int spL = innerL + (innerW * 20) / 100;
    int spR = innerR - (innerW * 20) / 100;
    RECT sr = { spL, y3, spR, y3 + keyH };
    FillRect(hdc, &sr, keyBrush);

    DeleteObject(keyBrush);
}

static void ShowButtonMenu(HWND hwnd, int sx, int sy) {
    HMENU menu = CreatePopupMenu();
    if (!menu) return;
    AppendMenuW(menu, MF_STRING, CMD_TOGGLE,
        L"\u041E\u0442\u043A\u0440\u044B\u0442\u044C/\u0441\u043A\u0440\u044B\u0442\u044C \u043A\u043B\u0430\u0432\u0438\u0430\u0442\u0443\u0440\u0443");
    AppendMenuW(menu, MF_STRING, CMD_SETTINGS,
        L"\u041D\u0430\u0441\u0442\u0440\u043E\u0439\u043A\u0438 \u043A\u043B\u0430\u0432\u0438\u0430\u0442\u0443\u0440\u044B");
    AppendMenuW(menu, MF_SEPARATOR, 0, NULL);
    AppendMenuW(menu, MF_STRING, CMD_EXIT,
        L"\u0421\u043A\u0440\u044B\u0442\u044C \u043A\u043D\u043E\u043F\u043A\u0443 (\u0412\u044B\u0445\u043E\u0434)");

    UINT cmd = TrackPopupMenu(menu, TPM_RIGHTBUTTON | TPM_NONOTIFY | TPM_RETURNCMD, sx, sy, 0, hwnd, NULL);
    DestroyMenu(menu);
    if (cmd == CMD_TOGGLE) {
        ToggleModernTouchKeyboard();
    } else if (cmd == CMD_SETTINGS) {
        ShellExecuteW(NULL, L"open", L"ms-settings:typing", NULL, NULL, SW_SHOWNORMAL);
    } else if (cmd == CMD_EXIT) {
        PostQuitMessage(0);
    }
}

static LRESULT CALLBACK PillWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
    case WM_MOUSEACTIVATE:
        return MA_NOACTIVATE;

    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hwnd, &ps);
        RECT cr;
        GetClientRect(hwnd, &cr);
        DrawKeyboardGlyph(hdc, cr.right, cr.bottom);
        EndPaint(hwnd, &ps);
        return 0;
    }

    case WM_LBUTTONDOWN: {
        POINT pt;
        GetCursorPos(&pt);
        RECT wr;
        GetWindowRect(hwnd, &wr);
        g_StartCursor = pt;
        g_StartWnd.x = wr.left;
        g_StartWnd.y = wr.top;
        g_Dragging = TRUE;
        g_Moved = FALSE;
        SetCapture(hwnd);
        return 0;
    }

    case WM_MOUSEMOVE:
        if (g_Dragging) {
            POINT pt;
            GetCursorPos(&pt);
            int dx = pt.x - g_StartCursor.x;
            int dy = pt.y - g_StartCursor.y;
            if (!g_Moved && ((dx < 0 ? -dx : dx) > 10 || (dy < 0 ? -dy : dy) > 10)) {
                g_Moved = TRUE;
            }
            if (g_Moved) {
                int nx = g_StartWnd.x + dx;
                int ny = g_StartWnd.y + dy;
                ClampToWorkArea(&nx, &ny, g_BtnSize);
                SetWindowPos(hwnd, HWND_TOPMOST, nx, ny, 0, 0, SWP_NOSIZE | SWP_NOACTIVATE);
            }
        }
        return 0;

    case WM_LBUTTONUP:
        if (g_Dragging) {
            g_Dragging = FALSE;
            ReleaseCapture();
            if (!g_Moved) {
                ToggleModernTouchKeyboard();
            }
        }
        return 0;

    case WM_RBUTTONUP: {
        POINT pt;
        GetCursorPos(&pt);
        ShowButtonMenu(hwnd, pt.x, pt.y);
        return 0;
    }

    case WM_CONTEXTMENU: {
        POINT pt;
        pt.x = (short)LOWORD(lParam);
        pt.y = (short)HIWORD(lParam);
        if (pt.x == -1 && pt.y == -1) {
            RECT wr;
            GetWindowRect(hwnd, &wr);
            pt.x = wr.left;
            pt.y = wr.top;
        }
        ShowButtonMenu(hwnd, pt.x, pt.y);
        return 0;
    }

    case WM_DISPLAYCHANGE:
    case WM_SETTINGCHANGE:
        PositionDefaultCorner(hwnd);
        return 0;

    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

void WINAPI WinMainEntry(void) {
    SetProcessDpiAwarenessContext((DPI_AWARENESS_CONTEXT)-4);

    if (!CmdHasFloatFlag(GetCommandLineW())) {
        ToggleModernTouchKeyboard();
        ExitProcess(0);
    }

    HANDLE hMutex = CreateMutexW(NULL, FALSE, g_MutexName);
    if (!hMutex || GetLastError() == ERROR_ALREADY_EXISTS) {
        if (hMutex) CloseHandle(hMutex);
        ExitProcess(0);
    }

    UINT dpi = GetDpiForSystem();
    if (dpi < 96) dpi = 96;
    g_BtnSize = (48 * (int)dpi) / 96;
    if (g_BtnSize < 44) g_BtnSize = 44;

    HINSTANCE hInst = GetModuleHandleW(NULL);
    WNDCLASSEXW wc;
    memset(&wc, 0, sizeof(wc));
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = PillWndProc;
    wc.hInstance = hInst;
    wc.hCursor = LoadCursorW(NULL, IDC_ARROW);
    wc.lpszClassName = g_ClassName;
    if (!RegisterClassExW(&wc)) {
        CloseHandle(hMutex);
        ExitProcess(1);
    }

    HWND hwnd = CreateWindowExW(
        WS_EX_TOPMOST | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW | WS_EX_LAYERED,
        g_ClassName,
        L"",
        WS_POPUP,
        0, 0, g_BtnSize, g_BtnSize,
        NULL, NULL, hInst, NULL
    );
    if (!hwnd) {
        CloseHandle(hMutex);
        ExitProcess(1);
    }

    int rad = (g_BtnSize * 28) / 100;
    HRGN rgn = CreateRoundRectRgn(0, 0, g_BtnSize + 1, g_BtnSize + 1, rad, rad);
    if (rgn) {
        SetWindowRgn(hwnd, rgn, FALSE);
    }
    SetLayeredWindowAttributes(hwnd, 0, 215, LWA_ALPHA);
    PositionDefaultCorner(hwnd);

    MSG msg;
    while (GetMessageW(&msg, NULL, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    CloseHandle(hMutex);
    ExitProcess(0);
}
