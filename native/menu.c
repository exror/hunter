// Windows' own right-click menu for files and folders, and copying, deleting, dragging and renaming them through Windows,
// so everything behaves as in Explorer: deleted files go to the Recycle Bin, renames can be undone there, and it asks for
// administrator rights when needed. Lists of paths and names have a NUL after each one.
#include <windows.h>
#include <commctrl.h>
#include <shlobj.h>
#include <shellapi.h>
#include <windowsx.h>
#include <stdint.h>
#include <stdlib.h>

// Sent to the window as hotkeys, which also wakes its loop. The same numbers as in menu.blood.
enum { POINTED = 10, SELECTED = 11, RENAME = 12, DRAG = 13 };
// What the user chose. The same numbers as in menu.blood.
enum { NOTHING = 0, DONE = 1, REVEAL = 2, COPY_PATH = 3, GONE = 4 };
// What to do with files without showing a menu. The same numbers as in menu.blood.
enum { DO_COPY = 1, DO_CUT = 2, DO_PROPERTIES = 3, DO_RECYCLE = 4, DO_DELETE = 5 };

#define FIRST_SHELL 100
#define LAST_SHELL 0x7fff

static void ready(void) {
    // Copying files needs OLE, and it must stay up for as long as the window does.
    static BOOL done;
    if (!done) done = SUCCEEDED(OleInitialize(NULL));
}

static BOOL is_down(int key) { return GetAsyncKeyState(key) < 0; }

// The physical left button acts as the right one when the user swapped them.
static BOOL is_pressed(void) { return is_down(GetSystemMetrics(SM_SWAPBUTTON) ? VK_RBUTTON : VK_LBUTTON); }

// The UI toolkit doesn't report right clicks, the menu key, or the start of a drag to another program.
static LRESULT CALLBACK on_window(HWND window, UINT message, WPARAM w, LPARAM l, UINT_PTR id, DWORD_PTR data) {
    static POINT from;
    static BOOL held;
    (void)id; (void)data;
    if (message == WM_RBUTTONUP) {
        PostMessageW(window, WM_HOTKEY, POINTED, 0);
        return 0;
    }
    if ((message == WM_KEYDOWN && w == VK_APPS) || (message == WM_SYSKEYDOWN && w == VK_F10 && GetKeyState(VK_SHIFT) < 0)) {
        PostMessageW(window, WM_HOTKEY, SELECTED, 0);
        return 0;
    }
    if (message == WM_LBUTTONDOWN) {
        held = TRUE;
        from.x = GET_X_LPARAM(l);
        from.y = GET_Y_LPARAM(l);
    } else if (message == WM_LBUTTONUP) {
        held = FALSE;
    } else if (message == WM_MOUSEMOVE && held && (w & MK_LBUTTON)) {
        int x = GET_X_LPARAM(l) - from.x, y = GET_Y_LPARAM(l) - from.y;
        if (abs(x) > 2 * GetSystemMetrics(SM_CXDRAG) || abs(y) > 2 * GetSystemMetrics(SM_CYDRAG)) {
            held = FALSE;
            PostMessageW(window, WM_HOTKEY, DRAG, 0);
        }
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

// The files and folders that are still there, as one list for Windows. NULL when none is.
static IShellItemArray *items_of(const uint16_t *paths, uint64_t length) {
    size_t count = 0, kept = 0;
    for (uint64_t i = 0; i < length; i++) count += paths[i] == 0;
    PIDLIST_ABSOLUTE *ids = calloc(count ? count : 1, sizeof *ids);
    IShellItemArray *all = NULL;
    if (!ids) return NULL;
    for (uint64_t at = 0; at < length; at += (uint64_t)lstrlenW((PCWSTR)paths + at) + 1) {
        if (SUCCEEDED(SHParseDisplayName((PCWSTR)paths + at, NULL, &ids[kept], 0, NULL))) kept++;
    }
    if (kept && FAILED(SHCreateShellItemArrayFromIDLists((UINT)kept, (PCIDLIST_ABSOLUTE_ARRAY)ids, &all))) all = NULL;
    while (kept) CoTaskMemFree(ids[--kept]);
    free(ids);
    return all;
}

static void invoke(HWND window, IContextMenu *menu, UINT command, POINT at) {
    CMINVOKECOMMANDINFOEX call = { .cbSize = sizeof call, .hwnd = window, .nShow = SW_SHOWNORMAL, .ptInvoke = at };
    call.fMask = CMIC_MASK_UNICODE | CMIC_MASK_PTINVOKE;
    if (GetKeyState(VK_SHIFT) < 0) call.fMask |= CMIC_MASK_SHIFT_DOWN;
    if (GetKeyState(VK_CONTROL) < 0) call.fMask |= CMIC_MASK_CONTROL_DOWN;
    call.lpVerb = MAKEINTRESOURCEA(command);
    call.lpVerbW = MAKEINTRESOURCEW(command);
    IContextMenu_InvokeCommand(menu, (CMINVOKECOMMANDINFO *)&call);
}

static uint32_t run(HWND window, IContextMenu *menu, UINT command, POINT at) {
    WCHAR verb[64] = L"";
    IContextMenu_GetCommandString(menu, command, GCS_VERBW, NULL, (LPSTR)verb, ARRAYSIZE(verb));
    if (!lstrcmpiW(verb, L"rename")) {
        // Windows leaves this one to whoever shows the menu.
        PostMessageW(window, WM_HOTKEY, RENAME, 0);
        return NOTHING;
    }
    invoke(window, menu, command, at);
    // Keeps copied files on the clipboard after Hunter closes.
    if (!lstrcmpiW(verb, L"copy") || !lstrcmpiW(verb, L"cut")) OleFlushClipboard();
    return DONE;
}

// Show the menu for some items at the mouse, or at a place in the window when `x` isn't negative, and carry out the choice.
uint32_t hunter_menu_show(uint64_t owner, const uint16_t *paths, uint64_t length, int32_t x, int32_t y, uint32_t can_rename) {
    HWND window = (HWND)(uintptr_t)owner;
    IContextMenu *menu = NULL;
    uint32_t result = NOTHING;
    ready();
    IShellItemArray *items = items_of(paths, length);
    if (!items) return GONE;
    HMENU popup = CreatePopupMenu();
    if (popup && SUCCEEDED(IShellItemArray_BindToHandler(items, NULL, &BHID_SFUIObject, &IID_IContextMenu, (void **)&menu))) {
        UINT flags = CMF_NORMAL | CMF_ITEMMENU | (can_rename ? CMF_CANRENAME : 0) | (GetKeyState(VK_SHIFT) < 0 ? CMF_EXTENDEDVERBS : 0);
        DWORD count = 0;
        IShellItemArray_GetCount(items, &count);
        AppendMenuW(popup, MF_STRING, REVEAL, L"Show in Explorer\tCtrl+Enter");
        AppendMenuW(popup, MF_STRING, COPY_PATH, count > 1 ? L"Copy full paths\tCtrl+Shift+C" : L"Copy full path\tCtrl+Shift+C");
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
    IShellItemArray_Release(items);
    return result;
}

static uint32_t delete_items(HWND window, IShellItemArray *items, BOOL for_good) {
    IFileOperation *work = NULL;
    BOOL aborted = TRUE;
    uint32_t result = NOTHING;
    if (!for_good) {
        // The search box and the list are close together, so a stray press of Delete must not cost anyone a file.
        WCHAR text[600];
        DWORD count = 0;
        IShellItemArray_GetCount(items, &count);
        if (count == 1) {
            IShellItem *one = NULL;
            PWSTR name = NULL;
            if (SUCCEEDED(IShellItemArray_GetItemAt(items, 0, &one))) {
                IShellItem_GetDisplayName(one, SIGDN_NORMALDISPLAY, &name);
                IShellItem_Release(one);
            }
            wsprintfW(text, L"Move \"%.400s\" to the Recycle Bin?", name ? name : L"this item");
            CoTaskMemFree(name);
        } else {
            wsprintfW(text, L"Move these %u items to the Recycle Bin?", count);
        }
        if (MessageBoxW(window, text, L"Delete", MB_YESNO | MB_ICONQUESTION) != IDYES) return NOTHING;
    }
    if (FAILED(CoCreateInstance(&CLSID_FileOperation, NULL, CLSCTX_ALL, &IID_IFileOperation, (void **)&work))) return NOTHING;
    IFileOperation_SetOwnerWindow(work, window);
    // Windows asks by itself before it deletes for good.
    IFileOperation_SetOperationFlags(work, for_good ? FOF_WANTNUKEWARNING : FOF_ALLOWUNDO | FOF_NOCONFIRMATION | FOFX_ADDUNDORECORD | FOFX_RECYCLEONDELETE | FOF_WANTNUKEWARNING);
    if (SUCCEEDED(IFileOperation_DeleteItems(work, (IUnknown *)items)) && SUCCEEDED(IFileOperation_PerformOperations(work))) {
        IFileOperation_GetAnyOperationsAborted(work, &aborted);
        // Some may be gone even when the user stopped halfway.
        result = DONE;
    }
    IFileOperation_Release(work);
    return result;
}

// Copy, cut, delete or show the properties of some items.
uint32_t hunter_menu_do(uint64_t owner, const uint16_t *paths, uint64_t length, uint32_t what) {
    HWND window = (HWND)(uintptr_t)owner;
    uint32_t result = NOTHING;
    ready();
    IShellItemArray *items = items_of(paths, length);
    if (!items) return GONE;
    if (what == DO_RECYCLE || what == DO_DELETE) {
        result = delete_items(window, items, what == DO_DELETE);
    } else {
        IContextMenu *menu = NULL;
        HMENU popup = CreatePopupMenu();
        if (popup && SUCCEEDED(IShellItemArray_BindToHandler(items, NULL, &BHID_SFUIObject, &IID_IContextMenu, (void **)&menu))) {
            // A menu has to be filled before it carries anything out.
            IContextMenu_QueryContextMenu(menu, popup, 0, FIRST_SHELL, LAST_SHELL, CMF_NORMAL);
            CMINVOKECOMMANDINFO call = { .cbSize = sizeof call, .hwnd = window, .nShow = SW_SHOWNORMAL };
            call.lpVerb = what == DO_COPY ? "copy" : what == DO_CUT ? "cut" : "properties";
            if (SUCCEEDED(IContextMenu_InvokeCommand(menu, &call))) result = DONE;
            if (what == DO_COPY || what == DO_CUT) OleFlushClipboard();
        }
        if (menu) IContextMenu_Release(menu);
        if (popup) DestroyMenu(popup);
    }
    IShellItemArray_Release(items);
    return result;
}

// Drag some items to another program, until the user lets go of the mouse button.
uint32_t hunter_menu_drag(uint64_t owner, const uint16_t *paths, uint64_t length) {
    HWND window = (HWND)(uintptr_t)owner;
    IDataObject *data = NULL;
    uint32_t result = NOTHING;
    ready();
    // Without a pressed button, Windows would drop the files right away, on whatever is under the mouse.
    if (!is_pressed()) return NOTHING;
    IShellItemArray *items = items_of(paths, length);
    if (!items) return GONE;
    if (SUCCEEDED(IShellItemArray_BindToHandler(items, NULL, &BHID_DataObject, &IID_IDataObject, (void **)&data)) && is_pressed()) {
        DWORD effect = DROPEFFECT_NONE;
        if (SHDoDragDrop(window, data, NULL, DROPEFFECT_COPY | DROPEFFECT_MOVE | DROPEFFECT_LINK, &effect) == DRAGDROP_S_DROP) result = DONE;
        // The window never saw the button go up.
        PostMessageW(window, WM_LBUTTONUP, 0, -1);
    }
    if (data) IDataObject_Release(data);
    IShellItemArray_Release(items);
    return result;
}

// Give items other names, as one step that can be undone. Windows shows its own message when that fails.
// Returns how many were asked for, or 0 when the user stopped it or nothing was renamed.
uint32_t hunter_rename(uint64_t owner, const uint16_t *paths, uint64_t length, const uint16_t *names, uint64_t names_length) {
    IFileOperation *work = NULL;
    uint32_t asked = 0;
    ready();
    if (FAILED(CoCreateInstance(&CLSID_FileOperation, NULL, CLSCTX_ALL, &IID_IFileOperation, (void **)&work))) return 0;
    IFileOperation_SetOwnerWindow(work, (HWND)(uintptr_t)owner);
    IFileOperation_SetOperationFlags(work, FOF_ALLOWUNDO | FOFX_ADDUNDORECORD);
    uint64_t name = 0;
    for (uint64_t at = 0; at < length && name < names_length; at += (uint64_t)lstrlenW((PCWSTR)paths + at) + 1) {
        IShellItem *item = NULL;
        if (SUCCEEDED(SHCreateItemFromParsingName((PCWSTR)paths + at, NULL, &IID_IShellItem, (void **)&item))) {
            if (SUCCEEDED(IFileOperation_RenameItem(work, item, (PCWSTR)names + name, NULL))) asked++;
            IShellItem_Release(item);
        }
        name += (uint64_t)lstrlenW((PCWSTR)names + name) + 1;
    }
    BOOL aborted = TRUE;
    if (!asked || FAILED(IFileOperation_PerformOperations(work)) || FAILED(IFileOperation_GetAnyOperationsAborted(work, &aborted)) || (aborted && asked == 1)) asked = 0;
    IFileOperation_Release(work);
    return asked;
}
