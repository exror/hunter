// Hunter's icon next to the clock, its menu, and the unseen window through which another copy of Hunter asks this one
// to show itself. Windows sends all of these straight to a window procedure, which is why this part is C.
// Choices are posted to one of Hunter's own windows as hotkeys, which also wakes its loop.
#include <windows.h>
#include <shellapi.h>
#include <windowsx.h>
#include <stdint.h>

// The same numbers as in panel.blood.
enum { QUICK = 1, OPEN = 2, SIGN_IN = 3, QUIT = 4 };

#define WM_TRAY (WM_APP + 1)
#define WM_SHOW_YOURSELF (WM_APP + 2)
#define RETRY_TIMER 1

static const WCHAR CLASS_NAME[] = L"bloodtools.Hunter.Tray";
// Posted to `g_target`, or kept in `g_waiting` until there is one.
static HWND g_window, g_target;
static WPARAM g_waiting;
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

static void choose(WPARAM what) {
    if (g_target) PostMessageW(g_target, WM_HOTKEY, what, 0);
    else g_waiting = what;
}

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
    if (message == WM_SHOW_YOURSELF) {
        choose(OPEN);
        return 0;
    }
    if (message == WM_TIMER && w == RETRY_TIMER) {
        put_icon();
        return 0;
    }
    if (message == g_taskbar_created && g_taskbar_created) {
        // Explorer restarted and forgot every icon.
        if (g_added) {
            g_added = FALSE;
            put_icon();
        }
        return 0;
    }
    return DefWindowProcW(window, message, w, l);
}

// Become the copy that others ask. Call this and the functions below on the thread that runs Hunter's windows.
void hunter_host_start(void) {
    if (g_window) return;
    WNDCLASSEXW c = { .cbSize = sizeof c, .lpfnWndProc = on_message, .hInstance = GetModuleHandleW(NULL), .lpszClassName = CLASS_NAME };
    if (!RegisterClassExW(&c)) return;
    g_taskbar_created = RegisterWindowMessageW(L"TaskbarCreated");
    // An ordinary window that is never shown: message-only ones don't hear about a new taskbar.
    g_window = CreateWindowExW(WS_EX_TOOLWINDOW, CLASS_NAME, L"Hunter tray", WS_POPUP, 0, 0, 0, 0, NULL, NULL, c.hInstance, NULL);
}

// Send choices to this window from now on.
void hunter_host_target(uint64_t window) {
    g_target = (HWND)(uintptr_t)window;
    if (g_target && g_waiting) {
        choose(g_waiting);
        g_waiting = 0;
    }
}

// Ask a running copy to show its window. 0: none answers. 1: it was this same program. 2: it is another copy, which wasn't asked.
uint32_t hunter_host_ask(const uint16_t *exe) {
    uint32_t found = 0;
    for (HWND w = NULL; (w = FindWindowExW(NULL, w, CLASS_NAME, NULL));) {
        DWORD process = 0;
        GetWindowThreadProcessId(w, &process);
        if (process == GetCurrentProcessId()) continue;
        static WCHAR path[32768];
        DWORD length = ARRAYSIZE(path);
        HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, process);
        BOOL known = h && QueryFullProcessImageNameW(h, 0, path, &length);
        if (h) CloseHandle(h);
        found = 2;
        if (!known || lstrcmpiW(path, (const WCHAR *)exe)) continue;
        // The user started this process, so only it may let the other one come to the front.
        AllowSetForegroundWindow(process);
        if (PostMessageW(w, WM_SHOW_YOURSELF, 0, 0)) return 1;
    }
    return found;
}

// Show the icon, or update it.
void hunter_tray_show(uint32_t hotkey_works, const uint16_t *keys) {
    g_hotkey_works = hotkey_works != 0;
    lstrcpynW(g_keys, (const WCHAR *)keys, ARRAYSIZE(g_keys));
    if (g_window) put_icon();
}

void hunter_tray_hide(void) {
    if (!g_window) return;
    NOTIFYICONDATAW d = { .cbSize = sizeof d, .hWnd = g_window, .uID = 1 };
    KillTimer(g_window, RETRY_TIMER);
    if (g_added) Shell_NotifyIconW(NIM_DELETE, &d);
    g_added = FALSE;
}
