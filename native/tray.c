// Hunter's icon next to the clock, its menu, and the unseen window through which another copy of Hunter asks this one
// to show itself. Windows sends all of these straight to a window procedure, which is why this part is C.
// Choices are posted to one of Hunter's own windows as hotkeys, which also wakes its loop.
#include <windows.h>
#include <shellapi.h>
#include <windowsx.h>
#include <stdint.h>
#include <stdlib.h>

// The same numbers as in tray.blood.
enum { QUICK = 1, OPEN = 2, SIGN_IN = 3, QUIT = 4, WAKE = 5 };

#define WM_TRAY (WM_APP + 1)
#define WM_SHOW_YOURSELF (WM_APP + 2)
// Marks a search sent from another copy of Hunter.
#define SEARCH_FOR 0x48554e54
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

// Another thread, or another program, has something for the main loop to do.
void hunter_wake(void) {
    HWND target = g_target;
    if (target) PostMessageW(target, WM_HOTKEY, WAKE, 0);
}

// A search that another copy was started with, until the main loop takes it.
static WCHAR g_search[2048];
static BOOL g_has_search;

uint32_t hunter_host_search(uint16_t *out, uint32_t room) {
    if (!g_has_search) return 0;
    lstrcpynW((WCHAR *)out, g_search, (int)room);
    g_has_search = FALSE;
    return 1;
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
    if (message == WM_COPYDATA) {
        const COPYDATASTRUCT *data = (const COPYDATASTRUCT *)l;
        if (data->dwData != SEARCH_FOR || data->cbData >= sizeof g_search) return FALSE;
        memset(g_search, 0, sizeof g_search);
        memcpy(g_search, data->lpData, data->cbData);
        g_has_search = TRUE;
        choose(OPEN);
        return TRUE;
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

// Ask a running copy to show its window, with a search when that isn't empty.
// 0: none answers. 1: it was this same program. 2: it is another copy, which wasn't asked.
uint32_t hunter_host_ask(const uint16_t *exe, const uint16_t *search) {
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
        if (search[0]) {
            COPYDATASTRUCT data = { SEARCH_FOR, (DWORD)(lstrlenW((const WCHAR *)search) * sizeof(WCHAR)), (void *)(uintptr_t)search };
            DWORD_PTR answer = 0;
            if (SendMessageTimeoutW(w, WM_COPYDATA, 0, (LPARAM)&data, SMTO_ABORTIFHUNG, 5000, &answer) && answer) return 1;
        } else if (PostMessageW(w, WM_SHOW_YOURSELF, 0, 0)) return 1;
    }
    return found;
}

// ---- For programs made for Everything --------------------------------------------------------------------------------
// They look for a window of its class and send it searches. The numbers are from voidtools' published everything_ipc.h.

typedef struct Letter { struct Letter *next; uint32_t kind, length; uint8_t bytes[]; } Letter;

static HWND g_ipc;
static Letter *g_letters;
static BOOL g_loaded;

static LRESULT CALLBACK on_ipc(HWND window, UINT message, WPARAM w, LPARAM l) {
    if (message == WM_USER) {
        switch (w) {
            // The version Hunter behaves like.
            case 0: return 1;
            case 1: return 4;
            case 2: return 1;
            case 3: return 1026;
            case 4: choose(QUIT); return 1;
            // 64-bit.
            case 5: return 2;
            case 304: return starts_at_sign_in();
            case 400: return 1;
            case 401: return g_loaded;
            // Every sort works and every fact is in the index.
            case 410: case 411: return 1;
        }
        return 0;
    }
    if (message == WM_COMMAND && (LOWORD(w) == 40001 || LOWORD(w) == 40007 || LOWORD(w) == 40008)) {
        choose(OPEN);
        return 0;
    }
    if (message == WM_COPYDATA) {
        const COPYDATASTRUCT *data = (const COPYDATASTRUCT *)l;
        // 19 to 22 read and set run counts, which need an answer on the spot.
        if (data->dwData > 24 || (data->dwData >= 19 && data->dwData <= 22) || data->cbData > 1 << 20) return FALSE;
        Letter *letter = malloc(sizeof *letter + data->cbData);
        if (!letter) return FALSE;
        letter->next = NULL;
        letter->kind = (uint32_t)data->dwData;
        letter->length = data->cbData;
        memcpy(letter->bytes, data->lpData, data->cbData);
        Letter **end = &g_letters;
        while (*end) end = &(*end)->next;
        *end = letter;
        hunter_wake();
        return TRUE;
    }
    return DefWindowProcW(window, message, w, l);
}

void hunter_ipc_stop(void) {
    if (g_ipc) DestroyWindow(g_ipc);
    g_ipc = NULL;
    while (g_letters) {
        Letter *next = g_letters->next;
        free(g_letters);
        g_letters = next;
    }
}

// Start answering, as the main Everything or, with a name, as one of its instances. 0 when that one is running already.
uint32_t hunter_ipc_start(const uint16_t *instance) {
    WCHAR class_name[300] = L"EVERYTHING_TASKBAR_NOTIFICATION";
    if (instance[0]) wsprintfW(class_name, L"EVERYTHING_TASKBAR_NOTIFICATION_(%.200s)", (const WCHAR *)instance);
    hunter_ipc_stop();
    if (FindWindowW(class_name, NULL)) return 0;
    WNDCLASSEXW c = { .cbSize = sizeof c, .lpfnWndProc = on_ipc, .hInstance = GetModuleHandleW(NULL), .lpszClassName = class_name };
    if (!RegisterClassExW(&c) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) return 0;
    g_ipc = CreateWindowExW(WS_EX_TOOLWINDOW, class_name, L"", WS_POPUP, 0, 0, 0, 0, NULL, NULL, c.hInstance, NULL);
    if (!g_ipc) return 0;
    // Programs that were waiting for Everything listen for this.
    PostMessageW(HWND_BROADCAST, RegisterWindowMessageW(L"EVERYTHING_IPC_CREATED"), 0, 0);
    return 1;
}

void hunter_ipc_loaded(uint32_t loaded) { g_loaded = loaded != 0; }

// The size and kind of the oldest message, or FALSE when there is none.
uint32_t hunter_ipc_next(uint32_t *kind, uint32_t *length) {
    if (!g_letters) return 0;
    *kind = g_letters->kind;
    *length = g_letters->length;
    return 1;
}

// Take that message out.
void hunter_ipc_take(uint8_t *out, uint64_t room) {
    Letter *letter = g_letters;
    if (!letter) return;
    memcpy(out, letter->bytes, room < letter->length ? room : letter->length);
    g_letters = letter->next;
    free(letter);
}

// Send results back to the window that asked. A program that hangs only costs a moment.
void hunter_ipc_reply(uint32_t window, uint32_t message, const uint8_t *bytes, uint64_t length) {
    COPYDATASTRUCT data = { message, (DWORD)length, (void *)(uintptr_t)bytes };
    DWORD_PTR answer = 0;
    SendMessageTimeoutW((HWND)(uintptr_t)window, WM_COPYDATA, (WPARAM)g_ipc, (LPARAM)&data, SMTO_ABORTIFHUNG, 10000, &answer);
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
