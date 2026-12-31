// Whole paths and the user's language on Linux.
#include "text16.h"
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>

// Leaves out empty parts and dots. What `..` means depends on symbolic links, so that's asked from the system. If the folder
// isn't there, the dots stay.
static int tidy(char *path) {
    if (strstr(path, "/../")) {
        char *name = strrchr(path, '/');
        char folder[PATH_MAX];
        *name = 0;
        int known = realpath(path, folder) != NULL;
        *name = '/';
        if (known) {
            char whole[PATH_MAX];
            int n = snprintf(whole, sizeof whole, "%s%s", strcmp(folder, "/") ? folder : "", name);
            if (n < 0 || (size_t)n >= sizeof whole) return 0;
            strcpy(path, whole);
        }
    }
    char *to = path;
    for (const char *from = path; *from;) {
        while (*from == '/') from++;
        size_t n = strcspn(from, "/");
        if (n && !(n == 1 && *from == '.')) {
            *to++ = '/';
            memmove(to, from, n);
            to += n;
        }
        from += n;
    }
    if (to == path) *to++ = '/';
    *to = 0;
    return 1;
}

// Returns the length of the path in `full`, or 0 if there's none.
int32_t native_full_path(const uint16_t *path, uint16_t *full, size_t full_len) {
    char given[PATH_MAX], here[PATH_MAX] = "", whole[PATH_MAX];
    if (!to_utf8(path, given, sizeof given)) return 0;
    if (given[0] != '/' && !getcwd(here, sizeof here)) return 0;
    int n = snprintf(whole, sizeof whole, "%s%s%s", here, here[0] ? "/" : "", given);
    if (n < 0 || (size_t)n >= sizeof whole || !tidy(whole)) return 0;
    return (int32_t)to_utf16(whole, full, full_len);
}

// Returns 1 if the first of the user's languages for programs is Finnish. `LANGUAGE` is a list that counts before the others,
// unless those ask for no language at all.
int32_t native_speaks_finnish(void) {
    const char *lang = "";
    const char *names[] = {"LC_ALL", "LC_MESSAGES", "LANG"};
    for (int i = 0; i < 3 && !*lang; i++) {
        const char *is = getenv(names[i]);
        if (is) lang = is;
    }
    if (!*lang || !strcmp(lang, "C") || !strcmp(lang, "POSIX") || !strncmp(lang, "C.", 2)) return 0;
    const char *list = getenv("LANGUAGE");
    if (list && *list) lang = list;
    return !strncasecmp(lang, "fi", 2) && (!lang[2] || strchr("_.@:-", lang[2]));
}

// Wayland gives a program no picture of its own window. The editor draws one itself instead.
int64_t native_window_picture(uint8_t *out, size_t out_len) {
    (void)out, (void)out_len;
    return 0;
}
