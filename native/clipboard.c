// Images on the Windows clipboard. A PNG file keeps the opacity, and the bitmaps are for programs that don't read PNG.
#include <stddef.h>
#include <stdint.h>

enum { COPIED_PNG = 0, COPIED_BITMAP = 1 };

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <string.h>

static UINT png_format(void) {
    static UINT format;
    if (!format) format = RegisterClipboardFormatW(L"PNG");
    return format;
}

// Another program can hold the clipboard for a moment.
static BOOL open_clipboard(HWND window) {
    for (int i = 0; i < 6; i++) {
        if (OpenClipboard(window)) return TRUE;
        Sleep(10);
    }
    return FALSE;
}

// The form of the bitmap that the other program made itself. Windows lists the ones it can make from that after it.
static UINT bitmap_format(void) {
    for (UINT f = EnumClipboardFormats(0); f; f = EnumClipboardFormats(f)) {
        if (f == CF_DIB || f == CF_DIBV5) return f;
    }
    return IsClipboardFormatAvailable(CF_DIB) ? CF_DIB : 0;
}

// Goes up whenever a program changes the clipboard.
uint32_t native_clipboard_count(void) { return GetClipboardSequenceNumber(); }

int32_t native_clipboard_has_image(void) {
    return IsClipboardFormatAvailable(png_format()) || IsClipboardFormatAvailable(CF_DIB) || IsClipboardFormatAvailable(CF_DIBV5);
}

// Copies the start of the image, as much as there's room for. Returns how long all of it is, 0 if there's no such image, or -1
// if another program holds the clipboard.
int64_t native_clipboard_get(int32_t what, uint8_t *out, size_t room) {
    if (!open_clipboard(GetActiveWindow())) return -1;
    int64_t size = 0;
    UINT format = what == COPIED_PNG ? png_format() : bitmap_format();
    HANDLE data = format ? GetClipboardData(format) : NULL;
    const void *from = data ? GlobalLock(data) : NULL;
    if (from) {
        size_t all = GlobalSize(data);
        size_t part = all < room ? all : room;
        if (part) memcpy(out, from, part);
        size = (int64_t)all;
        GlobalUnlock(data);
    }
    CloseClipboard();
    return size;
}

static BOOL put(UINT format, const uint8_t *bytes, size_t size) {
    if (!format || !size) return FALSE;
    HGLOBAL data = GlobalAlloc(GMEM_MOVEABLE, size);
    void *to = data ? GlobalLock(data) : NULL;
    if (to) {
        memcpy(to, bytes, size);
        GlobalUnlock(data);
        // From here on the memory belongs to Windows.
        if (SetClipboardData(format, data)) return TRUE;
    }
    if (data) GlobalFree(data);
    return FALSE;
}

// Replaces what's on the clipboard. Returns its count of changes with this on it, -1 if none of the forms got there, or -2 if
// another program has replaced them already.
int64_t native_clipboard_put(const uint8_t *png, size_t png_size, const uint8_t *v5, size_t v5_size, const uint8_t *dib, size_t dib_size) {
    HWND window = GetActiveWindow();
    if (!open_clipboard(window)) return -1;
    BOOL done = FALSE;
    if (EmptyClipboard()) {
        done |= put(png_format(), png, png_size);
        done |= put(CF_DIBV5, v5, v5_size);
        done |= put(CF_DIB, dib, dib_size);
    }
    CloseClipboard();
    if (!done) return -1;
    // Closing changes the count too, so it's read after that. If the clipboard is still this window's afterwards, nobody
    // else has changed the count in between.
    uint32_t count = GetClipboardSequenceNumber();
    return GetClipboardOwner() == window ? (int64_t)count : -2;
}
#elif !defined(__linux__)
uint32_t native_clipboard_count(void) { return 0; }
int32_t native_clipboard_has_image(void) { return 0; }
int64_t native_clipboard_get(int32_t what, uint8_t *out, size_t room) {
    (void)what, (void)out, (void)room;
    return 0;
}
int64_t native_clipboard_put(const uint8_t *png, size_t png_size, const uint8_t *v5, size_t v5_size, const uint8_t *dib, size_t dib_size) {
    (void)png, (void)png_size, (void)v5, (void)v5_size, (void)dib, (void)dib_size;
    return -1;
}
#endif
