// Windows' own right-click menu for a file or folder, and renaming through Windows, so both behave as in Explorer:
// deleted files go to the Recycle Bin, renames can be undone there, and it asks for administrator rights when needed.
#include <windows.h>
#include <commctrl.h>
#include <shlobj.h>
#include <shellapi.h>
#include <windowsx.h>
#include <stdint.h>

// Sent to the window as hotkeys, which also wakes its loop. The same numbers as in menu.blood.
enum { POINTED = 10, SELECTED = 11, RENAME = 12 };
// What the user chose. The same numbers as in menu.blood.
enum { NOTHING = 0, DONE = 1, REVEAL = 2, COPY_PATH = 3, GONE = 4 };

#define FIRST_SHELL 100
#define LAST_SHELL 0x7fff

static void ready(void) {
    // Copying files needs OLE, and it must stay up for as long as the window does.
    static BOOL done;
    if (!done) done = SUCCEEDED(OleInitialize(NULL));
}

// The UI toolkit doesn't report right clicks or the menu key.
static LRESULT CALLBACK on_window(HWND window, UINT message, WPARAM w, LPARAM l, UINT_PTR id, DWORD_PTR data) {
    (void)id; (void)data;
    if (message == WM_RBUTTONUP) {
        PostMessageW(window, WM_HOTKEY, POINTED, 0);
        return 0;
    }
    if ((message == WM_KEYDOWN && w == VK_APPS) || (message == WM_SYSKEYDOWN && w == VK_F10 && GetKeyState(VK_SHIFT) < 0)) {
        PostMessageW(window, WM_HOTKEY, SELECTED, 0);
        return 0;
    }
    return DefSubclassProc(window, message, w, l);
}

void hunter_menu_attach(uint64_t window) { SetWindowSubclass((HWND)(uintptr_t)window, on_window, 1, 0); }

// Submenus such as "Open with" fill and draw themselves through these messages.
static LRESULT CALLBACK on_menu(HWND window, UINT message, WPARAM w, LPARAM l, UINT_PTR id, DWORD_PTR data) {
    (void)id;
    if (message == WM_INITMENUPOPUP || message == WM_DRAWITEM || message == WM_MEASUREITEM || message == WM_MENUCHAR) {
        IUnknown *menu = (IUnknown *)data;
        IContextMenu3 *three = NULL;
        IContextMenu2 *two = NULL;
        LRESULT result = 0;
        HRESULT ok = E_NOINTERFACE;
        if (SUCCEEDED(IUnknown_QueryInterface(menu, &IID_IContextMenu3, (void **)&three))) {
            ok = IContextMenu3_HandleMenuMsg2(three, message, w, l, &result);
            IContextMenu3_Release(three);
        } else if (SUCCEEDED(IUnknown_QueryInterface(menu, &IID_IContextMenu2, (void **)&two))) {
            ok = IContextMenu2_HandleMenuMsg(two, message, w, l);
            IContextMenu2_Release(two);
        }
        if (SUCCEEDED(ok)) return message == WM_MENUCHAR ? result : message == WM_INITMENUPOPUP ? 0 : TRUE;
    }
    return DefSubclassProc(window, message, w, l);
}

static uint32_t run(HWND window, IContextMenu *menu, UINT command, POINT at) {
    WCHAR verb[64] = L"";
    IContextMenu_GetCommandString(menu, command, GCS_VERBW, NULL, (LPSTR)verb, ARRAYSIZE(verb));
    if (!lstrcmpiW(verb, L"rename")) {
        // Windows leaves this one to whoever shows the menu.
        PostMessageW(window, WM_HOTKEY, RENAME, 0);
        return NOTHING;
    }
    CMINVOKECOMMANDINFOEX call = { .cbSize = sizeof call, .hwnd = window, .nShow = SW_SHOWNORMAL, .ptInvoke = at };
    call.fMask = CMIC_MASK_UNICODE | CMIC_MASK_PTINVOKE;
    if (GetKeyState(VK_SHIFT) < 0) call.fMask |= CMIC_MASK_SHIFT_DOWN;
    if (GetKeyState(VK_CONTROL) < 0) call.fMask |= CMIC_MASK_CONTROL_DOWN;
    call.lpVerb = MAKEINTRESOURCEA(command);
    call.lpVerbW = MAKEINTRESOURCEW(command);
    IContextMenu_InvokeCommand(menu, (CMINVOKECOMMANDINFO *)&call);
    // Keeps copied files on the clipboard after Hunter closes.
    if (!lstrcmpiW(verb, L"copy") || !lstrcmpiW(verb, L"cut")) OleFlushClipboard();
    return DONE;
}

// Show the menu for one item at the mouse, or at a place in the window when `x` isn't negative, and carry out the choice.
uint32_t hunter_menu_show(uint64_t owner, const uint16_t *path, int32_t x, int32_t y, uint32_t can_rename) {
    HWND window = (HWND)(uintptr_t)owner;
    IShellItem *item = NULL;
    IContextMenu *menu = NULL;
    uint32_t result = NOTHING;
    ready();
    if (FAILED(SHCreateItemFromParsingName((PCWSTR)path, NULL, &IID_IShellItem, (void **)&item))) return GONE;
    HMENU popup = CreatePopupMenu();
    if (popup && SUCCEEDED(IShellItem_BindToHandler(item, NULL, &BHID_SFUIObject, &IID_IContextMenu, (void **)&menu))) {
        UINT flags = CMF_NORMAL | CMF_ITEMMENU | (can_rename ? CMF_CANRENAME : 0) | (GetKeyState(VK_SHIFT) < 0 ? CMF_EXTENDEDVERBS : 0);
        AppendMenuW(popup, MF_STRING, REVEAL, L"Show in Explorer\tCtrl+Enter");
        AppendMenuW(popup, MF_STRING, COPY_PATH, L"Copy full path\tCtrl+Shift+C");
        AppendMenuW(popup, MF_SEPARATOR, 0, NULL);
        IContextMenu_QueryContextMenu(menu, popup, GetMenuItemCount(popup), FIRST_SHELL, LAST_SHELL, flags);
        POINT at;
        if (x < 0) {
            GetCursorPos(&at);
        } else {
            UINT dpi = GetDpiForWindow(window);
            at.x = MulDiv(x, dpi, 96);
            at.y = MulDiv(y, dpi, 96);
            ClientToScreen(window, &at);
        }
        SetWindowSubclass(window, on_menu, 2, (DWORD_PTR)menu);
        int chosen = TrackPopupMenuEx(popup, TPM_RETURNCMD | TPM_RIGHTBUTTON, at.x, at.y, window, NULL);
        RemoveWindowSubclass(window, on_menu, 2);
        result = chosen >= FIRST_SHELL ? run(window, menu, (UINT)chosen - FIRST_SHELL, at) : (uint32_t)chosen;
    }
    if (menu) IContextMenu_Release(menu);
    if (popup) DestroyMenu(popup);
    IShellItem_Release(item);
    return result;
}

// Give an item another name. Windows shows its own message when that fails. 0 when it kept its name.
uint32_t hunter_rename(uint64_t owner, const uint16_t *path, const uint16_t *name) {
    IShellItem *item = NULL;
    IFileOperation *work = NULL;
    uint32_t done = 0;
    ready();
    if (FAILED(SHCreateItemFromParsingName((PCWSTR)path, NULL, &IID_IShellItem, (void **)&item))) return 0;
    if (SUCCEEDED(CoCreateInstance(&CLSID_FileOperation, NULL, CLSCTX_ALL, &IID_IFileOperation, (void **)&work))) {
        BOOL aborted = TRUE;
        IFileOperation_SetOwnerWindow(work, (HWND)(uintptr_t)owner);
        IFileOperation_SetOperationFlags(work, FOF_ALLOWUNDO | FOFX_ADDUNDORECORD);
        if (SUCCEEDED(IFileOperation_RenameItem(work, item, (PCWSTR)name, NULL)) && SUCCEEDED(IFileOperation_PerformOperations(work))
            && SUCCEEDED(IFileOperation_GetAnyOperationsAborted(work, &aborted)) && !aborted) done = 1;
        IFileOperation_Release(work);
    }
    IShellItem_Release(item);
    return done;
}
