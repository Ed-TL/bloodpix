// The language that the user has Windows in.
#include <stdint.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

// Returns 1 if the first of the user's languages for programs is Finnish.
int32_t native_speaks_finnish(void) {
    wchar_t names[512];
    ULONG count = 0, len = sizeof names / sizeof *names;
    if (!GetUserPreferredUILanguages(MUI_LANGUAGE_NAME, &count, names, &len) || count == 0) return 0;
    return (names[0] == L'f' || names[0] == L'F') && (names[1] == L'i' || names[1] == L'I') && (names[2] == 0 || names[2] == L'-');
}
#elif !defined(__linux__)
int32_t native_speaks_finnish(void) {
    return 0;
}
#endif
