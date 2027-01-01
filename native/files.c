// The Windows file dialogs, owned by the active window so that they stay in front of it.
#include <stddef.h>
#include <stdint.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <commdlg.h>
#include <objbase.h>

enum { ASK_OPEN = 0, ASK_PROJECT = 1, ASK_PNG = 2, ASK_GIF = 3 };

// `kinds` has the name and the pattern of each kind of file, as `lpstrFilter` does.
// `path` holds the suggested name, and gets the chosen path. Returns 1 if a file was chosen, 0 if not, -1 if the dialog failed.
int32_t native_ask_file(int32_t what, const uint16_t *title, const uint16_t *kinds, const uint16_t *folder, uint16_t *path, size_t path_len) {
    if (path_len == 0 || path_len > 32768) return -1;
    OPENFILENAMEW ask = {0};
    ask.lStructSize = sizeof ask;
    ask.hwndOwner = GetActiveWindow();
    ask.lpstrTitle = (const wchar_t *)title;
    ask.lpstrFilter = (const wchar_t *)kinds;
    ask.lpstrInitialDir = folder[0] ? (const wchar_t *)folder : NULL;
    ask.lpstrFile = (wchar_t *)path;
    ask.nMaxFile = (DWORD)path_len;
    ask.Flags = OFN_EXPLORER | OFN_NOCHANGEDIR | OFN_HIDEREADONLY | OFN_PATHMUSTEXIST;
    if (what == ASK_OPEN) {
        ask.Flags |= OFN_FILEMUSTEXIST;
    } else {
        ask.lpstrDefExt = what == ASK_PROJECT ? L"bpix" : what == ASK_GIF ? L"gif" : L"png";
        ask.Flags |= OFN_OVERWRITEPROMPT;
    }
    HRESULT com = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    BOOL chosen = what == ASK_OPEN ? GetOpenFileNameW(&ask) : GetSaveFileNameW(&ask);
    DWORD error = chosen ? 0 : CommDlgExtendedError();
    if (SUCCEEDED(com)) CoUninitialize();
    return chosen ? 1 : error ? -1 : 0;
}

// Returns the length of the path in `full`, or 0 if there's none.
int32_t native_full_path(const uint16_t *path, uint16_t *full, size_t full_len) {
    if (full_len == 0 || full_len > 32768) return 0;
    DWORD n = GetFullPathNameW((const wchar_t *)path, (DWORD)full_len, (wchar_t *)full, NULL);
    return n < full_len ? (int32_t)n : 0;
}
#elif !defined(__linux__)
int32_t native_full_path(const uint16_t *path, uint16_t *full, size_t full_len) {
    (void)path, (void)full, (void)full_len;
    return 0;
}
int32_t native_ask_file(int32_t what, const uint16_t *title, const uint16_t *kinds, const uint16_t *folder, uint16_t *path, size_t path_len) {
    (void)what, (void)title, (void)kinds, (void)folder, (void)path, (void)path_len;
    return -1;
}
#endif

#ifndef __linux__
// The dialogs of Windows are never left open.
void native_ask_stop(void) {}
#endif
