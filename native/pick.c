// Windows' own dialogs for choosing a folder, opening a file list and saving results, network places included.
#include <windows.h>
#include <shobjidl.h>
#include <stdint.h>

// The same numbers as in page.blood.
enum { FOLDER = 0, OPEN_LIST = 1, SAVE = 2 };

// Writes the chosen path to `out`. 0 when the user cancelled or Windows couldn't show the dialog.
uint32_t hunter_pick(uint64_t owner, uint32_t what, uint16_t *out, uint32_t room) {
    static const COMDLG_FILTERSPEC lists[] = { { L"File lists (*.efu)", L"*.efu" }, { L"All files", L"*.*" } };
    static const COMDLG_FILTERSPEC kinds[] = { { L"Table (*.csv)", L"*.csv" }, { L"Everything file list (*.efu)", L"*.efu" }, { L"Paths as text (*.txt)", L"*.txt" } };
    HRESULT ready = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    uint32_t done = 0;
    IFileDialog *dialog = NULL;
    if (SUCCEEDED(CoCreateInstance(what == SAVE ? &CLSID_FileSaveDialog : &CLSID_FileOpenDialog, NULL, CLSCTX_INPROC_SERVER, &IID_IFileDialog, (void **)&dialog))) {
        DWORD options = 0;
        IShellItem *item = NULL;
        PWSTR path = NULL;
        IFileDialog_GetOptions(dialog, &options);
        options |= FOS_FORCEFILESYSTEM | FOS_DONTADDTORECENT;
        if (what == FOLDER) options |= FOS_PICKFOLDERS;
        IFileDialog_SetOptions(dialog, options);
        if (what == OPEN_LIST) IFileDialog_SetFileTypes(dialog, ARRAYSIZE(lists), lists);
        if (what == SAVE) {
            IFileDialog_SetFileTypes(dialog, ARRAYSIZE(kinds), kinds);
            IFileDialog_SetDefaultExtension(dialog, L"csv");
            IFileDialog_SetFileName(dialog, L"Hunter results");
        }
        IFileDialog_SetTitle(dialog, what == SAVE ? L"Save results" : what == OPEN_LIST ? L"Choose a file list" : L"Choose a folder");
        if (SUCCEEDED(IFileDialog_Show(dialog, (HWND)(uintptr_t)owner)) && SUCCEEDED(IFileDialog_GetResult(dialog, &item))) {
            if (SUCCEEDED(IShellItem_GetDisplayName(item, SIGDN_FILESYSPATH, &path))) {
                size_t len = wcslen(path);
                if (len < room) {
                    memcpy(out, path, (len + 1) * sizeof *path);
                    done = 1;
                }
                CoTaskMemFree(path);
            }
            IShellItem_Release(item);
        }
        IFileDialog_Release(dialog);
    }
    if (SUCCEEDED(ready)) CoUninitialize();
    return done;
}
