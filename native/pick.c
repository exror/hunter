// Windows' own dialog for choosing a folder, network places included.
#include <windows.h>
#include <shobjidl.h>
#include <stdint.h>

// Writes the chosen folder to `out`. 0 when the user cancelled or Windows couldn't show the dialog.
uint32_t hunter_pick_folder(uint64_t owner, uint16_t *out, uint32_t room) {
    HRESULT ready = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    uint32_t done = 0;
    IFileOpenDialog *dialog = NULL;
    if (SUCCEEDED(CoCreateInstance(&CLSID_FileOpenDialog, NULL, CLSCTX_INPROC_SERVER, &IID_IFileOpenDialog, (void **)&dialog))) {
        DWORD options = 0;
        IShellItem *item = NULL;
        PWSTR path = NULL;
        IFileOpenDialog_GetOptions(dialog, &options);
        IFileOpenDialog_SetOptions(dialog, options | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM | FOS_DONTADDTORECENT);
        IFileOpenDialog_SetTitle(dialog, L"Choose a folder");
        if (SUCCEEDED(IFileOpenDialog_Show(dialog, (HWND)(uintptr_t)owner)) && SUCCEEDED(IFileOpenDialog_GetResult(dialog, &item))) {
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
        IFileOpenDialog_Release(dialog);
    }
    if (SUCCEEDED(ready)) CoUninitialize();
    return done;
}
