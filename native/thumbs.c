// Small pictures of files, as Explorer draws them, made on threads of their own because a large film or a slow disk can
// take seconds. The window hears about a finished one through a hotkey message, which also wakes its loop.
#include <windows.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <stdint.h>
#include <stdlib.h>

// The same number as in thumbs.blood.
enum { READY = 20 };
enum { THREADS = 3, ONLINE_ONLY = 0x441000, HEAD = 16384 };

// The same layout as `Details` in inside.blood and native/read.c.
typedef struct Details { uint32_t width, height, depth, track; uint16_t texts[5][256]; } Details;
uint32_t hunter_file_details(const uint16_t *path, Details *out);

// What the preview shows besides the picture: the file's details and its first bytes.
typedef struct More { Details details; uint32_t length; uint8_t head[HEAD]; } More;

typedef struct Work {
    struct Work *next;
    uint64_t ticket;
    HWND window;
    uint32_t size, width, height;
    uint8_t *pixels;
    More *more;
    WCHAR path[];
} Work;

static SRWLOCK lock = SRWLOCK_INIT;
static CONDITION_VARIABLE wake = CONDITION_VARIABLE_INIT;
static Work *wanted, *finished;

static void drop(Work *w) {
    free(w->pixels);
    free(w->more);
    free(w);
}

// Turn Windows' bitmap into plain RGBA, top row first.
static BOOL unpack(Work *w, HBITMAP bitmap) {
    BITMAP shape;
    if (!GetObjectW(bitmap, sizeof shape, &shape) || shape.bmWidth <= 0 || shape.bmHeight <= 0 || shape.bmWidth > 4096 || shape.bmHeight > 4096) return FALSE;
    BITMAPINFO info = { .bmiHeader = { .biSize = sizeof info.bmiHeader, .biWidth = shape.bmWidth, .biHeight = -shape.bmHeight, .biPlanes = 1, .biBitCount = 32, .biCompression = BI_RGB } };
    size_t count = (size_t)shape.bmWidth * (size_t)shape.bmHeight;
    uint8_t *p = malloc(count * 4);
    HDC screen = GetDC(NULL);
    BOOL ok = p && GetDIBits(screen, bitmap, 0, (UINT)shape.bmHeight, p, &info, DIB_RGB_COLORS);
    ReleaseDC(NULL, screen);
    if (!ok) {
        free(p);
        return FALSE;
    }
    // A picture without any opacity at all simply doesn't use that channel.
    BOOL see_through = FALSE;
    for (size_t i = 0; i < count && !see_through; i++) see_through = p[i * 4 + 3] != 0;
    for (size_t i = 0; i < count; i++) {
        uint8_t *q = p + i * 4, blue = q[0], alpha = see_through ? q[3] : 255;
        q[0] = q[2];
        q[2] = blue;
        q[3] = alpha;
        // Colors come multiplied by their opacity.
        if (alpha && alpha < 255) for (int c = 0; c < 3; c++) q[c] = (uint8_t)min(255, q[c] * 255 / alpha);
    }
    w->pixels = p;
    w->width = (uint32_t)shape.bmWidth;
    w->height = (uint32_t)shape.bmHeight;
    return TRUE;
}

static void draw(Work *w) {
    IShellItemImageFactory *maker = NULL;
    HBITMAP bitmap = NULL;
    SIZE size = { (LONG)w->size, (LONG)w->size };
    DWORD attributes = GetFileAttributesW(w->path);
    // A file that is only online would be downloaded for its picture.
    SIIGBF how = attributes != INVALID_FILE_ATTRIBUTES && (attributes & ONLINE_ONLY) ? SIIGBF_ICONONLY : SIIGBF_RESIZETOFIT;
    if (w->more && how != SIIGBF_ICONONLY && attributes != INVALID_FILE_ATTRIBUTES && !(attributes & FILE_ATTRIBUTE_DIRECTORY)) {
        hunter_file_details((const uint16_t *)w->path, &w->more->details);
        HANDLE file = CreateFileW(w->path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
        if (file != INVALID_HANDLE_VALUE) {
            DWORD got = 0;
            if (ReadFile(file, w->more->head, HEAD, &got, NULL)) w->more->length = got;
            CloseHandle(file);
        }
    }
    if (FAILED(SHCreateItemFromParsingName(w->path, NULL, &IID_IShellItemImageFactory, (void **)&maker))) return;
    // Windows answers "not yet" while it is still fetching an icon elsewhere, and can fail when several are asked for at once.
    for (int tries = 0; tries < 20; tries++) {
        HRESULT got = IShellItemImageFactory_GetImage(maker, size, how, &bitmap);
        if (SUCCEEDED(got) && bitmap) break;
        if (got != E_PENDING && tries >= 2) how = SIIGBF_ICONONLY;
        Sleep(50);
    }
    if (bitmap) {
        unpack(w, bitmap);
        DeleteObject(bitmap);
    }
    IShellItemImageFactory_Release(maker);
}

static DWORD WINAPI work(void *unused) {
    (void)unused;
    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
    for (;;) {
        AcquireSRWLockExclusive(&lock);
        while (!wanted) SleepConditionVariableSRW(&wake, &lock, INFINITE, 0);
        Work *w = wanted;
        wanted = w->next;
        ReleaseSRWLockExclusive(&lock);
        draw(w);
        AcquireSRWLockExclusive(&lock);
        // One without pixels also counts: it says not to ask again.
        w->next = finished;
        finished = w;
        ReleaseSRWLockExclusive(&lock);
        PostMessageW(w->window, WM_HOTKEY, READY, 0);
    }
}

// Ask for one picture, and for the details too when `more` is set. They are made in the order they were asked for.
void hunter_thumb_want(uint64_t window, uint64_t ticket, const uint16_t *path, uint32_t size, uint32_t more) {
    static BOOL started;
    size_t length = (size_t)lstrlenW((PCWSTR)path) + 1;
    Work *w = calloc(1, sizeof *w + length * sizeof(WCHAR));
    if (!w) return;
    w->ticket = ticket;
    w->window = (HWND)(uintptr_t)window;
    w->size = size;
    if (more) w->more = calloc(1, sizeof *w->more);
    memcpy(w->path, path, length * sizeof(WCHAR));
    if (!started) {
        started = TRUE;
        for (int i = 0; i < THREADS; i++) {
            HANDLE thread = CreateThread(NULL, 0, work, NULL, 0, NULL);
            if (thread) CloseHandle(thread);
        }
    }
    AcquireSRWLockExclusive(&lock);
    Work **end = &wanted;
    while (*end) end = &(*end)->next;
    *end = w;
    ReleaseSRWLockExclusive(&lock);
    WakeConditionVariable(&wake);
}

// Forget what was asked for but not started: the user has scrolled on.
void hunter_thumb_forget(void) {
    AcquireSRWLockExclusive(&lock);
    Work *w = wanted;
    wanted = NULL;
    ReleaseSRWLockExclusive(&lock);
    while (w) {
        Work *next = w->next;
        drop(w);
        w = next;
    }
}

// The same layout as `Made` in thumbs.blood.
typedef struct Made { uint64_t ticket; uint32_t width, height, has_more, unused; } Made;

// Look at a finished picture without taking it. FALSE when there is none.
uint32_t hunter_thumb_next(Made *out) {
    AcquireSRWLockExclusive(&lock);
    Work *w = finished;
    if (w) *out = (Made){ w->ticket, w->pixels ? w->width : 0, w->pixels ? w->height : 0, w->more != NULL, 0 };
    ReleaseSRWLockExclusive(&lock);
    return w != NULL;
}

// Take that picture out, into room for exactly its size, with its details if it has any.
// Only the window's own thread takes any, but others may add one in between.
void hunter_thumb_take(uint64_t ticket, uint8_t *out, uint64_t room, More *more) {
    AcquireSRWLockExclusive(&lock);
    Work **at = &finished;
    while (*at && (*at)->ticket != ticket) at = &(*at)->next;
    Work *w = *at;
    if (w) *at = w->next;
    ReleaseSRWLockExclusive(&lock);
    if (!w) return;
    if (w->pixels && room == (uint64_t)w->width * w->height * 4) memcpy(out, w->pixels, room);
    if (w->more) *more = *w->more;
    drop(w);
}
