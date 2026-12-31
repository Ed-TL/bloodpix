// A named pipe through which other programs on this computer can talk to the window, one of them at a time, and a picture of
// the window for them.
#include <stddef.h>
#include <stdint.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#ifndef PW_RENDERFULLCONTENT
#define PW_RENDERFULLCONTENT 0x00000002
#endif

static HANDLE line = INVALID_HANDLE_VALUE;
static BOOL joined;

typedef union {
    ACL acl;
    BYTE room[sizeof(ACL) + sizeof(ACCESS_ALLOWED_ACE) + SECURITY_MAX_SID_SIZE];
} UserAcl;

// Lets in only the user who runs this program. Otherwise the computer's other users could join too, and take the only place.
static BOOL only_this_user(SECURITY_DESCRIPTOR *rights, UserAcl *list) {
    union {
        TOKEN_USER info;
        BYTE room[sizeof(TOKEN_USER) + SECURITY_MAX_SID_SIZE];
    } user;
    HANDLE token;
    DWORD n;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) return FALSE;
    BOOL known = GetTokenInformation(token, TokenUser, &user, sizeof user, &n);
    CloseHandle(token);
    return known && InitializeAcl(&list->acl, sizeof *list, ACL_REVISION) &&
        AddAccessAllowedAce(&list->acl, ACL_REVISION, FILE_ALL_ACCESS, user.info.User.Sid) &&
        InitializeSecurityDescriptor(rights, SECURITY_DESCRIPTOR_REVISION) &&
        SetSecurityDescriptorDacl(rights, TRUE, &list->acl, FALSE);
}

// Returns 1, or 0 if the pipe can't be made, such as when another program has one with this name.
int32_t native_pipe_open(const uint16_t *name) {
    SECURITY_DESCRIPTOR rights;
    UserAcl list;
    if (line != INVALID_HANDLE_VALUE || !only_this_user(&rights, &list)) return 0;
    SECURITY_ATTRIBUTES who = {sizeof who, &rights, FALSE};
    line = CreateNamedPipeW((const wchar_t *)name, PIPE_ACCESS_DUPLEX | FILE_FLAG_FIRST_PIPE_INSTANCE,
        PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_NOWAIT | PIPE_REJECT_REMOTE_CLIENTS, 1, 65536, 65536, 0, &who);
    joined = FALSE;
    return line != INVALID_HANDLE_VALUE;
}

// Never waits. Returns how many bytes came, 0 if none, or -1 once when the other program has left.
int32_t native_pipe_read(uint8_t *out, size_t out_len) {
    if (line == INVALID_HANDLE_VALUE || out_len == 0 || out_len > 65536) return 0;
    if (!joined) {
        if (ConnectNamedPipe(line, NULL)) return 0;
        // With "no data" somebody has come and gone already, but what they wrote is still there.
        DWORD error = GetLastError();
        if (error != ERROR_PIPE_CONNECTED && error != ERROR_NO_DATA) return 0;
        joined = TRUE;
    }
    DWORD n = 0;
    if (ReadFile(line, out, (DWORD)out_len, &n, NULL)) return (int32_t)n;
    if (GetLastError() == ERROR_NO_DATA) return 0;
    DisconnectNamedPipe(line);
    joined = FALSE;
    return -1;
}

// Never waits. Returns how many of the bytes went, which is fewer when the other program doesn't read, or -1 if it has left.
int32_t native_pipe_write(const uint8_t *bytes, size_t len) {
    if (line == INVALID_HANDLE_VALUE || !joined) return -1;
    size_t at = 0;
    while (at < len && at < 1 << 20) {
        DWORD n = 0;
        DWORD part = len - at < 4096 ? (DWORD)(len - at) : 4096;
        if (!WriteFile(line, bytes + at, part, &n, NULL)) return -1;
        if (n == 0) break;
        at += n;
    }
    return (int32_t)at;
}

// Makes room for the next program.
void native_pipe_let_go(void) {
    if (line == INVALID_HANDLE_VALUE || !joined) return;
    DisconnectNamedPipe(line);
    joined = FALSE;
}
// What was written last can still be read after this, which it couldn't after disconnecting.
void native_pipe_close(void) {
    if (line != INVALID_HANDLE_VALUE) CloseHandle(line);
    line = INVALID_HANDLE_VALUE;
    joined = FALSE;
}

// Stops at the first window that shows and belongs to no other one.
static BOOL CALLBACK find_main(HWND window, LPARAM found) {
    if (!IsWindowVisible(window) || GetWindow(window, GW_OWNER)) return TRUE;
    *(HWND *)found = window;
    return FALSE;
}

// Fills `out` with the R, G, B, A bytes of what's inside this program's window. Returns its width * 65536 + height, or 0 if
// there's none. If `out` has another size, only returns that. Has to be called from the window's thread.
int64_t native_window_picture(uint8_t *out, size_t out_len) {
    HWND hwnd = NULL;
    RECT r;
    EnumThreadWindows(GetCurrentThreadId(), find_main, (LPARAM)&hwnd);
    if (!hwnd || !GetClientRect(hwnd, &r) || r.right <= 0 || r.bottom <= 0 || r.right > 32767 || r.bottom > 32767) return 0;
    int64_t size = (int64_t)r.right * 65536 + r.bottom;
    size_t need = (size_t)r.right * (size_t)r.bottom * 4;
    if (out_len != need) return size;
    BITMAPINFO info = {0};
    info.bmiHeader.biSize = sizeof info.bmiHeader;
    info.bmiHeader.biWidth = r.right;
    info.bmiHeader.biHeight = -r.bottom;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;
    HDC dc = CreateCompatibleDC(NULL);
    void *bits = NULL;
    HBITMAP picture = dc ? CreateDIBSection(dc, &info, DIB_RGB_COLORS, &bits, NULL, 0) : NULL;
    BOOL done = FALSE;
    if (picture) {
        HGDIOBJ was = SelectObject(dc, picture);
        done = PrintWindow(hwnd, dc, PW_CLIENTONLY | PW_RENDERFULLCONTENT);
        GdiFlush();
        if (done) {
            const uint8_t *from = bits;
            for (size_t i = 0; i < need; i += 4) {
                out[i] = from[i + 2];
                out[i + 1] = from[i + 1];
                out[i + 2] = from[i];
                out[i + 3] = 255;
            }
        }
        SelectObject(dc, was);
        DeleteObject(picture);
    }
    if (dc) DeleteDC(dc);
    return done ? size : 0;
}
#elif !defined(__linux__)
int32_t native_pipe_open(const uint16_t *name) {
    (void)name;
    return 0;
}
int32_t native_pipe_read(uint8_t *out, size_t out_len) {
    (void)out, (void)out_len;
    return 0;
}
int32_t native_pipe_write(const uint8_t *bytes, size_t len) {
    (void)bytes, (void)len;
    return -1;
}
void native_pipe_let_go(void) {}
void native_pipe_close(void) {}
int64_t native_window_picture(uint8_t *out, size_t out_len) {
    (void)out, (void)out_len;
    return 0;
}
#endif
