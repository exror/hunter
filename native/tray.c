// Hunter's icon next to the clock, and its menu. Windows sends clicks on it straight to a window procedure,
// which is why this part is C. Choices are posted to the quick search panel as hotkeys, which also wakes its loop.
#include <windows.h>
#include <shellapi.h>
#include <windowsx.h>
#include <stdint.h>

// The same numbers as in panel.blood.
enum { QUICK = 1, OPEN = 2, SIGN_IN = 3, QUIT = 4 };

#define WM_TRAY (WM_APP + 1)
#define RETRY_TIMER 1

static HWND g_window, g_panel;
static UINT g_taskbar_created;
static BOOL g_added, g_hotkey_works;
// The shortcut as shown to the user, such as "Ctrl+Space".
static WCHAR g_keys[32];

static BOOL starts_at_sign_in(void) {
    return RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Run", L"Hunter",
                        RRF_RT_REG_SZ, NULL, NULL, NULL) == ERROR_SUCCESS;
}

static void put_icon(void) {
    NOTIFYICONDATAW d = { .cbSize = sizeof d, .hWnd = g_window, .uID = 1 };
    d.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP | NIF_SHOWTIP;
    d.uCallbackMessage = WM_TRAY;
    // Shared, so it needs no cleanup. The build embeds it as icon 1.
    d.hIcon = LoadImageW(GetModuleHandleW(NULL), MAKEINTRESOURCEW(1), IMAGE_ICON,
                         GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), LR_SHARED);
    if (!d.hIcon) d.hIcon = LoadIconW(NULL, IDI_APPLICATION);
    wsprintfW(d.szTip, g_hotkey_works ? L"Hunter: press %s to search" : L"Hunter: another app is using %s", g_keys);
    if (g_added) {
        Shell_NotifyIconW(NIM_MODIFY, &d);
        return;
    }
    g_added = Shell_NotifyIconW(NIM_ADD, &d);
    if (g_added) {
        d.uVersion = NOTIFYICON_VERSION_4;
        Shell_NotifyIconW(NIM_SETVERSION, &d);
        KillTimer(g_window, RETRY_TIMER);
    } else {
        // Right after sign-in the taskbar may not be ready yet.
        SetTimer(g_window, RETRY_TIMER, 2000, NULL);
    }
}

static void choose(WPARAM what) { PostMessageW(g_panel, WM_HOTKEY, what, 0); }

static void show_menu(int x, int y) {
    HMENU menu = CreatePopupMenu();
    if (!menu) return;
    WCHAR quick[80];
    wsprintfW(quick, g_hotkey_works ? L"Quick &search\t%s" : L"Quick &search (%s is taken)", g_keys);
    AppendMenuW(menu, MF_STRING, OPEN, L"&Open Hunter");
    AppendMenuW(menu, MF_STRING, QUICK, quick);
    AppendMenuW(menu, MF_SEPARATOR, 0, NULL);
    AppendMenuW(menu, MF_STRING | (starts_at_sign_in() ? MF_CHECKED : 0), SIGN_IN, L"Start when I sign &in");
    AppendMenuW(menu, MF_SEPARATOR, 0, NULL);
    AppendMenuW(menu, MF_STRING, QUIT, L"&Quit Hunter");
    SetMenuDefaultItem(menu, OPEN, FALSE);
    // Without these two steps the menu would stay open after a click elsewhere.
    SetForegroundWindow(g_window);
    UINT side = GetSystemMetrics(SM_MENUDROPALIGNMENT) ? TPM_RIGHTALIGN : TPM_LEFTALIGN;
    int what = TrackPopupMenu(menu, side | TPM_BOTTOMALIGN | TPM_RIGHTBUTTON | TPM_RETURNCMD | TPM_NONOTIFY, x, y, 0, g_window, NULL);
    PostMessageW(g_window, WM_NULL, 0, 0);
    DestroyMenu(menu);
    if (what) choose((WPARAM)what);
}

static LRESULT CALLBACK on_message(HWND window, UINT message, WPARAM w, LPARAM l) {
    if (message == WM_TRAY) {
        switch (LOWORD(l)) {
            case NIN_SELECT:
            case NIN_KEYSELECT: choose(OPEN); break;
            case WM_CONTEXTMENU: show_menu(GET_X_LPARAM(w), GET_Y_LPARAM(w)); break;
        }
        return 0;
    }
    if (message == WM_TIMER && w == RETRY_TIMER) {
        put_icon();
        return 0;
    }
    if (message == g_taskbar_created && g_taskbar_created) {
        // Explorer restarted and forgot every icon.
        g_added = FALSE;
        put_icon();
        return 0;
    }
    return DefWindowProcW(window, message, w, l);
}

// Show the icon, or update it. Call it on the thread that runs the panel. 0 on failure.
uint32_t hunter_tray_show(uint64_t panel, uint32_t hotkey_works, const uint16_t *keys) {
    g_panel = (HWND)(uintptr_t)panel;
    g_hotkey_works = hotkey_works != 0;
    lstrcpynW(g_keys, (const WCHAR *)keys, ARRAYSIZE(g_keys));
    if (!g_window) {
        WNDCLASSEXW c = { .cbSize = sizeof c, .lpfnWndProc = on_message, .hInstance = GetModuleHandleW(NULL), .lpszClassName = L"bloodtools.Hunter.Tray" };
        if (!RegisterClassExW(&c)) return 0;
        g_taskbar_created = RegisterWindowMessageW(L"TaskbarCreated");
        // An ordinary window that is never shown: message-only ones don't hear about a new taskbar.
        g_window = CreateWindowExW(WS_EX_TOOLWINDOW, c.lpszClassName, L"Hunter tray", WS_POPUP, 0, 0, 0, 0, NULL, NULL, c.hInstance, NULL);
        if (!g_window) return 0;
    }
    put_icon();
    return 1;
}

void hunter_tray_remove(void) {
    if (!g_window) return;
    NOTIFYICONDATAW d = { .cbSize = sizeof d, .hWnd = g_window, .uID = 1 };
    if (g_added) Shell_NotifyIconW(NIM_DELETE, &d);
    g_added = FALSE;
    DestroyWindow(g_window);
    g_window = NULL;
}
