// Connections from browsers and FTP programs. Threads here only move bytes: every request is handed to Hunter's main loop,
// which knows the files, and the thread waits for the answer. See serve.blood.
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <stdint.h>
#include <stdlib.h>
#include <stdio.h>

// The same numbers as in serve.blood.
enum { HTTP = 0, FTP = 1, KINDS = 2 };
enum { LINE = 0, OPENED = 1, GONE = 2 };
enum { CLOSE = 1, TRANSFER = 2, PASSIVE = 4, PASSIVE_6 = 8, SLOW = 16 };
enum { MOST_REQUEST = 16384, MOST_LINE = 4096, MOST_CONNECTIONS = 32, ANSWER_MS = 60000, HTTP_MS = 15000, FTP_MS = 300000, TRANSFER_MS = 30000 };

typedef struct Ask {
    struct Ask *next;
    uint64_t ticket, session;
    uint32_t kind, what, length, taken;
    HANDLE done;
    char *text;
    uint8_t *reply, *data;
    uint64_t reply_length, data_length, from, count;
    WCHAR *file;
    uint32_t flags;
} Ask;

typedef struct Connection { SOCKET socket, waiting; uint32_t kind, turn; uint64_t session; } Connection;

void hunter_wake(void);

static CRITICAL_SECTION lock;
static Ask *asked;
static uint64_t last_ticket;
static volatile LONG connections[KINDS], turns[KINDS];
static SOCKET listeners[KINDS] = { INVALID_SOCKET, INVALID_SOCKET };

static void drop(Ask *a) {
    CloseHandle(a->done);
    free(a->text);
    free(a->reply);
    free(a->data);
    free(a->file);
    free(a);
}

static void unlink_ask(Ask *a) {
    for (Ask **at = &asked; *at; at = &(*at)->next) {
        if (*at == a) {
            *at = a->next;
            return;
        }
    }
}

// Hand a request to the main loop and wait for its answer. NULL when none came in time.
static Ask *ask(const Connection *c, uint32_t what, const char *text, uint32_t length) {
    Ask *a = calloc(1, sizeof *a);
    if (!a) return NULL;
    a->done = CreateEventW(NULL, TRUE, FALSE, NULL);
    a->text = malloc(length ? length : 1);
    if (!a->done || !a->text) {
        if (a->done) CloseHandle(a->done);
        free(a->text);
        free(a);
        return NULL;
    }
    memcpy(a->text, text, length);
    a->length = length;
    a->kind = c->kind;
    a->what = what;
    a->session = c->session;
    EnterCriticalSection(&lock);
    a->ticket = ++last_ticket;
    Ask **end = &asked;
    while (*end) end = &(*end)->next;
    *end = a;
    LeaveCriticalSection(&lock);
    hunter_wake();
    BOOL answered = WaitForSingleObject(a->done, ANSWER_MS) == WAIT_OBJECT_0;
    EnterCriticalSection(&lock);
    unlink_ask(a);
    LeaveCriticalSection(&lock);
    if (answered) return a;
    drop(a);
    return NULL;
}

static BOOL send_all(SOCKET s, const void *bytes, uint64_t length) {
    const char *at = bytes;
    while (length) {
        int n = send(s, at, length > 1 << 20 ? 1 << 20 : (int)length, 0);
        if (n <= 0) return FALSE;
        at += n;
        length -= (uint64_t)n;
    }
    return TRUE;
}

static BOOL send_file(SOCKET s, const WCHAR *path, uint64_t from, uint64_t count) {
    // Without downloading files that are only online.
    HANDLE file = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, FILE_FLAG_OPEN_NO_RECALL | FILE_FLAG_SEQUENTIAL_SCAN, NULL);
    if (file == INVALID_HANDLE_VALUE) return FALSE;
    LARGE_INTEGER start = { .QuadPart = (LONGLONG)from };
    char *buffer = malloc(1 << 18);
    BOOL ok = buffer && SetFilePointerEx(file, start, NULL, FILE_BEGIN);
    while (ok && count) {
        DWORD got = 0;
        ok = ReadFile(file, buffer, count > 1 << 18 ? 1 << 18 : (DWORD)count, &got, NULL) && got && send_all(s, buffer, got);
        count -= got;
    }
    free(buffer);
    CloseHandle(file);
    return ok;
}

static BOOL send_body(SOCKET s, const Ask *a) {
    if (a->data_length && !send_all(s, a->data, a->data_length)) return FALSE;
    return !a->file || send_file(s, a->file, a->from, a->count);
}

static void set_timeouts(SOCKET s, DWORD ms) {
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, (const char *)&ms, sizeof ms);
    setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, (const char *)&ms, sizeof ms);
}

static void serve_http(Connection *c) {
    char *text = malloc(MOST_REQUEST);
    uint32_t length = 0;
    BOOL whole = FALSE;
    set_timeouts(c->socket, HTTP_MS);
    ULONGLONG until = GetTickCount64() + HTTP_MS;
    while (text && !whole && length < MOST_REQUEST && GetTickCount64() < until) {
        int n = recv(c->socket, text + length, (int)(MOST_REQUEST - length), 0);
        if (n <= 0) break;
        length += (uint32_t)n;
        for (uint32_t i = 3; i < length && !whole; i++) whole = !memcmp(text + i - 3, "\r\n\r\n", 4);
    }
    Ask *a = whole ? ask(c, LINE, text, length) : NULL;
    if (a) {
        if (a->flags & SLOW) Sleep(1000);
        if (send_all(c->socket, a->reply, a->reply_length)) send_body(c->socket, a);
        drop(a);
        // Let the other side read everything before the connection goes.
        shutdown(c->socket, SD_SEND);
        char rest[512];
        DWORD brief = 2000;
        setsockopt(c->socket, SOL_SOCKET, SO_RCVTIMEO, (const char *)&brief, sizeof brief);
        for (int i = 0; i < 64 && recv(c->socket, rest, sizeof rest, 0) > 0; i++) {}
    }
    free(text);
}

static BOOL same_address(const struct sockaddr_storage *a, const struct sockaddr_storage *b) {
    if (a->ss_family != b->ss_family) return FALSE;
    if (a->ss_family == AF_INET) return ((const struct sockaddr_in *)a)->sin_addr.s_addr == ((const struct sockaddr_in *)b)->sin_addr.s_addr;
    return !memcmp(&((const struct sockaddr_in6 *)a)->sin6_addr, &((const struct sockaddr_in6 *)b)->sin6_addr, sizeof(struct in6_addr));
}

static void close_waiting(Connection *c) {
    if (c->waiting != INVALID_SOCKET) closesocket(c->waiting);
    c->waiting = INVALID_SOCKET;
}

// Open a port for the next transfer, on the address the client already talks to.
static void open_passive(Connection *c, BOOL extended) {
    struct sockaddr_storage here;
    int size = sizeof here;
    char text[128] = "425 Can't open a port.\r\n";
    DWORD both = 0;
    close_waiting(c);
    if (!getsockname(c->socket, (struct sockaddr *)&here, &size)) {
        BOOL six = here.ss_family == AF_INET6;
        const uint8_t *ip = six ? ((struct sockaddr_in6 *)&here)->sin6_addr.s6_addr + 12 : (const uint8_t *)&((struct sockaddr_in *)&here)->sin_addr;
        BOOL four = !six || IN6_IS_ADDR_V4MAPPED(&((struct sockaddr_in6 *)&here)->sin6_addr);
        if (six) ((struct sockaddr_in6 *)&here)->sin6_port = 0; else ((struct sockaddr_in *)&here)->sin_port = 0;
        SOCKET s = socket(here.ss_family, SOCK_STREAM, IPPROTO_TCP);
        if (s != INVALID_SOCKET && six) setsockopt(s, IPPROTO_IPV6, IPV6_V6ONLY, (const char *)&both, sizeof both);
        uint8_t address[4];
        memcpy(address, ip, 4);
        size = sizeof here;
        if (s != INVALID_SOCKET && (extended || four) && !bind(s, (struct sockaddr *)&here, six ? sizeof(struct sockaddr_in6) : sizeof(struct sockaddr_in)) && !listen(s, 1) && !getsockname(s, (struct sockaddr *)&here, &size)) {
            unsigned port = ntohs(six ? ((struct sockaddr_in6 *)&here)->sin6_port : ((struct sockaddr_in *)&here)->sin_port);
            c->waiting = s;
            if (extended) snprintf(text, sizeof text, "229 Entering Extended Passive Mode (|||%u|)\r\n", port);
            else snprintf(text, sizeof text, "227 Entering Passive Mode. (%u,%u,%u,%u,%u,%u)\r\n", address[0], address[1], address[2], address[3], port >> 8, port & 255);
        } else if (s != INVALID_SOCKET) {
            closesocket(s);
        }
    }
    send_all(c->socket, text, strlen(text));
}

// Send a file or listing over a connection of its own.
static BOOL transfer(Connection *c, const Ask *a) {
    static const char none[] = "425 Use PASV or EPSV first.\r\n", failed[] = "426 The transfer was cut short.\r\n", good[] = "226 Transfer complete.\r\n";
    if (c->waiting == INVALID_SOCKET) return send_all(c->socket, none, sizeof none - 1);
    if (!send_all(c->socket, a->reply, a->reply_length)) return FALSE;
    fd_set set;
    struct timeval patience = { 15, 0 };
    struct sockaddr_storage peer, caller;
    int size = sizeof peer, caller_size = sizeof caller;
    BOOL ok = FALSE;
    FD_ZERO(&set);
    FD_SET(c->waiting, &set);
    SOCKET s = select(0, &set, NULL, NULL, &patience) == 1 ? accept(c->waiting, (struct sockaddr *)&caller, &caller_size) : INVALID_SOCKET;
    close_waiting(c);
    // Only the computer that asked gets the file.
    if (s != INVALID_SOCKET && !getpeername(c->socket, (struct sockaddr *)&peer, &size) && same_address(&peer, &caller)) {
        set_timeouts(s, TRANSFER_MS);
        ok = send_body(s, a);
        shutdown(s, SD_SEND);
    }
    if (s != INVALID_SOCKET) closesocket(s);
    return ok ? send_all(c->socket, good, sizeof good - 1) : send_all(c->socket, failed, sizeof failed - 1);
}

static void serve_ftp(Connection *c) {
    char *text = malloc(MOST_LINE);
    uint32_t length = 0;
    set_timeouts(c->socket, FTP_MS);
    Ask *a = text ? ask(c, OPENED, "", 0) : NULL;
    BOOL on = a && send_all(c->socket, a->reply, a->reply_length);
    if (a) drop(a);
    while (on && c->turn == (uint32_t)turns[FTP]) {
        char *end = length ? memchr(text, '\n', length) : NULL;
        if (!end) {
            if (length == MOST_LINE) break;
            int n = recv(c->socket, text + length, (int)(MOST_LINE - length), 0);
            if (n <= 0) break;
            length += (uint32_t)n;
            continue;
        }
        uint32_t line = (uint32_t)(end - text);
        a = ask(c, LINE, text, line && text[line - 1] == '\r' ? line - 1 : line);
        length -= line + 1;
        memmove(text, end + 1, length);
        if (!a) break;
        if (a->flags & SLOW) Sleep(1000);
        if (a->flags & (PASSIVE | PASSIVE_6)) open_passive(c, (a->flags & PASSIVE_6) != 0);
        else if (a->flags & TRANSFER) on = transfer(c, a);
        else on = send_all(c->socket, a->reply, a->reply_length);
        if (a->flags & CLOSE) on = FALSE;
        drop(a);
    }
    a = ask(c, GONE, "", 0);
    if (a) drop(a);
    close_waiting(c);
    free(text);
}

static DWORD WINAPI serve(void *argument) {
    Connection *c = argument;
    if (c->kind == HTTP) serve_http(c); else serve_ftp(c);
    closesocket(c->socket);
    InterlockedDecrement(&connections[c->kind]);
    free(c);
    return 0;
}

typedef struct Door { SOCKET listener; uint32_t kind, turn; } Door;

static DWORD WINAPI wait_at_door(void *argument) {
    Door *d = argument;
    static volatile LONG64 sessions;
    for (;;) {
        SOCKET s = accept(d->listener, NULL, NULL);
        // Closing the listener is how this thread is told to end.
        if (d->turn != (uint32_t)turns[d->kind]) {
            if (s != INVALID_SOCKET) closesocket(s);
            break;
        }
        if (s == INVALID_SOCKET) {
            Sleep(100);
            continue;
        }
        Connection *c = calloc(1, sizeof *c);
        if (!c || InterlockedIncrement(&connections[d->kind]) > MOST_CONNECTIONS) {
            if (c) InterlockedDecrement(&connections[d->kind]);
            free(c);
            closesocket(s);
            continue;
        }
        *c = (Connection){ s, INVALID_SOCKET, d->kind, d->turn, (uint64_t)InterlockedIncrement64(&sessions) };
        HANDLE thread = CreateThread(NULL, 0, serve, c, 0, NULL);
        if (thread) {
            CloseHandle(thread);
        } else {
            InterlockedDecrement(&connections[d->kind]);
            closesocket(s);
            free(c);
        }
    }
    free(d);
    return 0;
}

void hunter_serve_stop(uint32_t kind) {
    if (listeners[kind] == INVALID_SOCKET) return;
    InterlockedIncrement(&turns[kind]);
    closesocket(listeners[kind]);
    listeners[kind] = INVALID_SOCKET;
}

// Listen on a port, for this computer only or for everyone on the network. 0 when it works, or else Windows' error code.
uint32_t hunter_serve_start(uint32_t kind, uint32_t port, uint32_t everyone) {
    static BOOL ready;
    if (!ready) {
        WSADATA data;
        InitializeCriticalSection(&lock);
        int failed = WSAStartup(MAKEWORD(2, 2), &data);
        if (failed) return (uint32_t)failed;
        ready = TRUE;
    }
    hunter_serve_stop(kind);
    SOCKET s = socket(everyone ? AF_INET6 : AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (s == INVALID_SOCKET) return (uint32_t)WSAGetLastError();
    BOOL alone = TRUE;
    DWORD both = 0;
    // No other program can squeeze in on the same port.
    setsockopt(s, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, (const char *)&alone, sizeof alone);
    struct sockaddr_in6 all = { .sin6_family = AF_INET6, .sin6_port = htons((u_short)port) };
    struct sockaddr_in own = { .sin_family = AF_INET, .sin_port = htons((u_short)port), .sin_addr.s_addr = htonl(INADDR_LOOPBACK) };
    if (everyone) setsockopt(s, IPPROTO_IPV6, IPV6_V6ONLY, (const char *)&both, sizeof both);
    Door *d = malloc(sizeof *d);
    if (!d || bind(s, everyone ? (struct sockaddr *)&all : (struct sockaddr *)&own, everyone ? sizeof all : sizeof own) || listen(s, SOMAXCONN)) {
        uint32_t code = (uint32_t)WSAGetLastError();
        free(d);
        closesocket(s);
        return code ? code : 1;
    }
    listeners[kind] = s;
    *d = (Door){ s, kind, (uint32_t)InterlockedIncrement(&turns[kind]) };
    HANDLE thread = CreateThread(NULL, 0, wait_at_door, d, 0, NULL);
    if (thread) CloseHandle(thread);
    return thread ? 0 : 1;
}

// The same layout as `Asked` in serve.blood.
typedef struct Asked { uint64_t ticket, session; uint32_t kind, what, length, unused; } Asked;

// The next request nobody has looked at yet. FALSE when there is none.
uint32_t hunter_serve_next(Asked *out) {
    if (!last_ticket) return 0;
    uint32_t found = 0;
    EnterCriticalSection(&lock);
    for (Ask *a = asked; a && !found; a = a->next) {
        if (a->taken) continue;
        a->taken = 1;
        *out = (Asked){ a->ticket, a->session, a->kind, a->what, a->length, 0 };
        found = 1;
    }
    LeaveCriticalSection(&lock);
    return found;
}

static Ask *find(uint64_t ticket) {
    for (Ask *a = asked; a; a = a->next) if (a->ticket == ticket) return a;
    return NULL;
}

void hunter_serve_text(uint64_t ticket, uint8_t *out, uint64_t room) {
    EnterCriticalSection(&lock);
    Ask *a = find(ticket);
    if (a) memcpy(out, a->text, room < a->length ? room : a->length);
    LeaveCriticalSection(&lock);
}

static uint8_t *copy(const uint8_t *bytes, uint64_t length) {
    uint8_t *out = length ? malloc(length) : NULL;
    if (out) memcpy(out, bytes, length);
    return out;
}

// Answer a request: some bytes, then more bytes or part of a file. An empty path means no file.
void hunter_serve_answer(uint64_t ticket, const uint8_t *reply, uint64_t reply_length, const uint8_t *data, uint64_t data_length, const uint16_t *file, uint64_t from, uint64_t count, uint32_t flags) {
    uint8_t *one = copy(reply, reply_length), *two = copy(data, data_length);
    WCHAR *path = file[0] ? _wcsdup((const WCHAR *)file) : NULL;
    EnterCriticalSection(&lock);
    Ask *a = find(ticket);
    if (a) {
        a->reply = one;
        a->reply_length = one ? reply_length : 0;
        a->data = two;
        a->data_length = two ? data_length : 0;
        a->file = path;
        a->from = from;
        a->count = count;
        a->flags = flags;
        SetEvent(a->done);
    }
    LeaveCriticalSection(&lock);
    if (a) return;
    // Whoever asked has given up.
    free(one);
    free(two);
    free(path);
}
