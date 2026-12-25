// What only a file itself can tell: the text inside documents, and the details Windows shows in a file's properties.
// Windows' own filters and handlers read these, the same ones its search uses, so any type it understands works here too.
#include <windows.h>
#include <filter.h>
#include <filterr.h>
#include <ntquery.h>
#include <propkey.h>
#include <propsys.h>
#include <propvarutil.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <stdint.h>
#include <stdlib.h>

// Every thread that reads files needs COM for itself. On the main thread this changes nothing; see `hunter_main_thread`.
static void ready(void) {
    static _Thread_local BOOL done;
    if (!done) CoInitializeEx(NULL, COINIT_MULTITHREADED | COINIT_DISABLE_OLE1DDE);
    done = TRUE;
}

// Call this first on the thread that owns the windows. Menus, dialogs, the clipboard and dragging only work when that thread
// handles messages while it waits for Windows, and the first call that sets COM up decides about that for good.
void hunter_main_thread(void) { OleInitialize(NULL); }

// The shell and many filters don't take paths that start with \\?\. Returns the ordinary form, in `room` when it has to be put together.
static PCWSTR ordinary(PCWSTR path, WCHAR room[MAX_PATH]) {
    if (wcsncmp(path, L"\\\\?\\", 4) || lstrlenW(path) >= MAX_PATH) return path;
    if (wcsncmp(path + 4, L"UNC\\", 4)) return path + 4;
    room[0] = L'\\';
    lstrcpynW(room + 1, path + 7, MAX_PATH - 1);
    return room;
}

typedef struct Document {
    IFilter *filter;
    BOOL in_chunk;
    // Text that a filter gave but that didn't fit in the caller's room yet.
    WCHAR wide[4096];
    ULONG count, from;
} Document;

// Open a document for its text. 0 when Windows has no filter for it.
uint64_t hunter_doc_open(const uint16_t *path) {
    ready();
    IFilter *filter = NULL;
    WCHAR room[MAX_PATH];
    if (FAILED(LoadIFilter(ordinary((PCWSTR)path, room), NULL, (void **)&filter)) || !filter) return 0;
    ULONG flags = 0;
    SCODE ok = IFilter_Init(filter, IFILTER_INIT_CANON_PARAGRAPHS | IFILTER_INIT_HARD_LINE_BREAKS | IFILTER_INIT_CANON_HYPHENS | IFILTER_INIT_CANON_SPACES
                                | IFILTER_INIT_APPLY_INDEX_ATTRIBUTES | IFILTER_INIT_INDEXING_ONLY, 0, NULL, &flags);
    Document *doc = SUCCEEDED(ok) ? calloc(1, sizeof *doc) : NULL;
    if (!doc) {
        IFilter_Release(filter);
        return 0;
    }
    doc->filter = filter;
    return (uint64_t)(uintptr_t)doc;
}

// Fetch the next stretch of text. FALSE at the end.
static BOOL more(Document *doc) {
    // A broken document could offer endless chunks without any text in them.
    for (int empty = 0; empty < 100000; empty++) {
        if (!doc->in_chunk) {
            STAT_CHUNK chunk = { 0 };
            SCODE got = IFilter_GetChunk(doc->filter, &chunk);
            if (got == FILTER_E_EMBEDDING_UNAVAILABLE || got == FILTER_E_LINK_UNAVAILABLE) continue;
            if (FAILED(got)) return FALSE;
            if (!(chunk.flags & CHUNK_TEXT)) continue;
            doc->in_chunk = TRUE;
            // Chunks are separate words unless the filter says otherwise.
            if (chunk.breakType != CHUNK_NO_BREAK) {
                doc->wide[0] = L' ';
                doc->count = 1;
                doc->from = 0;
                return TRUE;
            }
        }
        ULONG room = ARRAYSIZE(doc->wide) - 1;
        SCODE got = IFilter_GetText(doc->filter, &room, doc->wide);
        if (FAILED(got) || got == FILTER_S_LAST_TEXT) doc->in_chunk = FALSE;
        if (FAILED(got) || !room) continue;
        doc->count = room < ARRAYSIZE(doc->wide) ? room : ARRAYSIZE(doc->wide) - 1;
        doc->from = 0;
        return TRUE;
    }
    return FALSE;
}

// Fill `out` with text in UTF-8. Returns how many bytes that were; 0 at the end.
uint64_t hunter_doc_read(uint64_t handle, uint8_t *out, uint64_t room) {
    Document *doc = (Document *)(uintptr_t)handle;
    uint64_t used = 0;
    // Three bytes for each UTF-16 unit are always enough.
    while (room - used >= 3 * ARRAYSIZE(doc->wide)) {
        if (doc->from == doc->count && !more(doc)) break;
        int n = WideCharToMultiByte(CP_UTF8, 0, doc->wide + doc->from, (int)(doc->count - doc->from), (char *)out + used, (int)(room - used), NULL, NULL);
        doc->from = doc->count;
        used += n > 0 ? (uint64_t)n : 0;
    }
    return used;
}

void hunter_doc_close(uint64_t handle) {
    Document *doc = (Document *)(uintptr_t)handle;
    IFilter_Release(doc->filter);
    free(doc);
}

// What Windows calls this type of file, from its name alone. Returns its length.
uint32_t hunter_file_type(const uint16_t *name, uint32_t folder, uint16_t *out, uint32_t room) {
    SHFILEINFOW info = { 0 };
    ready();
    if (!SHGetFileInfoW((PCWSTR)name, folder ? FILE_ATTRIBUTE_DIRECTORY : FILE_ATTRIBUTE_NORMAL, &info, sizeof info, SHGFI_TYPENAME | SHGFI_USEFILEATTRIBUTES)) return 0;
    lstrcpynW((PWSTR)out, info.szTypeName, (int)room);
    return (uint32_t)lstrlenW((PCWSTR)out);
}

// Where one of Windows' known folders is, by the name `shell:` knows it by. Returns the path's length, 0 when there is none.
uint32_t hunter_known_folder(const uint16_t *name, uint16_t *out, uint32_t room) {
    static IKnownFolderManager *all;
    IKnownFolder *folder = NULL;
    PWSTR path = NULL;
    uint32_t length = 0;
    ready();
    if (!all && FAILED(CoCreateInstance(&CLSID_KnownFolderManager, NULL, CLSCTX_INPROC_SERVER, &IID_IKnownFolderManager, (void **)&all))) return 0;
    if (FAILED(IKnownFolderManager_GetFolderByName(all, (PCWSTR)name, &folder))) return 0;
    if (SUCCEEDED(IKnownFolder_GetPath(folder, KF_FLAG_DONT_VERIFY, &path)) && (uint32_t)lstrlenW(path) < room) {
        lstrcpyW((PWSTR)out, path);
        length = (uint32_t)lstrlenW(path);
    }
    CoTaskMemFree(path);
    IKnownFolder_Release(folder);
    return length;
}

// The same layout as `Details` in inside.blood.
typedef struct Details { uint32_t width, height, depth, track; uint16_t artist[256], album[256], title[256], comment[256], genre[256]; } Details;

static uint32_t number(IPropertyStore *store, const PROPERTYKEY *first, const PROPERTYKEY *second) {
    ULONG value = 0;
    for (int i = 0; i < 2 && !value; i++) {
        const PROPERTYKEY *key = i ? second : first;
        PROPVARIANT v;
        if (!key || FAILED(IPropertyStore_GetValue(store, key, &v))) continue;
        PropVariantToUInt32(&v, &value);
        PropVariantClear(&v);
    }
    return value;
}

static void words(IPropertyStore *store, const PROPERTYKEY *key, uint16_t *out) {
    PROPVARIANT v;
    if (FAILED(IPropertyStore_GetValue(store, key, &v))) return;
    // Several artists or genres come out separated by semicolons.
    PropVariantToString(&v, (PWSTR)out, 256);
    PropVariantClear(&v);
}

// Read the tags and measures of a picture, song or film. FALSE when Windows can't.
uint32_t hunter_file_details(const uint16_t *path, Details *out) {
    IPropertyStore *store = NULL;
    WCHAR room[MAX_PATH];
    ready();
    ZeroMemory(out, sizeof *out);
    if (FAILED(SHGetPropertyStoreFromParsingName(ordinary((PCWSTR)path, room), NULL, GPS_DEFAULT, &IID_IPropertyStore, (void **)&store))) return 0;
    out->width = number(store, &PKEY_Image_HorizontalSize, &PKEY_Video_FrameWidth);
    out->height = number(store, &PKEY_Image_VerticalSize, &PKEY_Video_FrameHeight);
    out->depth = number(store, &PKEY_Image_BitDepth, NULL);
    out->track = number(store, &PKEY_Music_TrackNumber, NULL);
    words(store, &PKEY_Author, out->artist);
    if (!out->artist[0]) words(store, &PKEY_Music_Artist, out->artist);
    words(store, &PKEY_Music_AlbumTitle, out->album);
    words(store, &PKEY_Title, out->title);
    words(store, &PKEY_Comment, out->comment);
    words(store, &PKEY_Music_Genre, out->genre);
    IPropertyStore_Release(store);
    return 1;
}
