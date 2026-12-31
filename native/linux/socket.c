// The control pipe on Linux: a socket in the user's own runtime folder, where nobody else can reach it. One program at a time
// can talk through it, and the next one waits.
#include "text16.h"
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

static int door = -1, line = -1;
// The other program has said all it's going to, but it may still wait for answers.
static int ended;
static struct sockaddr_un place;

static void hang_up(void) {
    if (line >= 0) close(line);
    line = -1;
    ended = 0;
}

// Returns 1, or 0 if the socket can't be made, such as when another window has one with this name.
int32_t native_pipe_open(const uint16_t *name) {
    char text[512];
    const char *folder = getenv("XDG_RUNTIME_DIR");
    static const char windows[] = "\\\\.\\pipe\\";
    if (door >= 0 || !to_utf8(name, text, sizeof text) || !folder || folder[0] != '/') return 0;
    const char *own = strncmp(text, windows, sizeof windows - 1) ? text : text + sizeof windows - 1;
    if (!*own || strchr(own, '/')) return 0;
    place = (struct sockaddr_un){.sun_family = AF_UNIX};
    int n = snprintf(place.sun_path, sizeof place.sun_path, "%s/%s.sock", folder, own);
    if (n < 0 || (size_t)n >= sizeof place.sun_path) return 0;
    int s = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
    if (s < 0) return 0;
    if (bind(s, (struct sockaddr *)&place, sizeof place)) {
        // A window that crashed leaves its socket behind, and nobody answers there.
        struct stat there;
        int left = errno == EADDRINUSE && !lstat(place.sun_path, &there) && S_ISSOCK(there.st_mode) &&
            connect(s, (struct sockaddr *)&place, sizeof place) && errno == ECONNREFUSED;
        close(s);
        if (!left || unlink(place.sun_path)) return 0;
        s = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
        if (s < 0) return 0;
        if (bind(s, (struct sockaddr *)&place, sizeof place)) return close(s), 0;
    }
    if (chmod(place.sun_path, 0600) || listen(s, 4)) {
        unlink(place.sun_path);
        close(s);
        return 0;
    }
    door = s;
    return 1;
}

// Never waits. Returns how many bytes came, 0 if none, or -1 once when the other program has nothing more to say. The answers
// to what it said last can still be written after that, until this is called again.
int32_t native_pipe_read(uint8_t *out, size_t out_len) {
    if (door < 0 || out_len == 0 || out_len > 65536) return 0;
    if (ended) hang_up();
    if (line < 0) line = accept4(door, NULL, NULL, SOCK_CLOEXEC | SOCK_NONBLOCK);
    if (line < 0) return 0;
    ssize_t n = recv(line, out, out_len, 0);
    if (n > 0) return (int32_t)n;
    if (n < 0 && (errno == EAGAIN || errno == EINTR)) return 0;
    ended = 1;
    return -1;
}

// Never waits. Returns how many of the bytes went, which is fewer when the other program doesn't read, or -1 if it has left.
int32_t native_pipe_write(const uint8_t *bytes, size_t len) {
    if (line < 0) return -1;
    size_t at = 0;
    while (at < len && at < 1 << 20) {
        ssize_t n = send(line, bytes + at, len - at, MSG_NOSIGNAL);
        if (n < 0 && errno == EINTR) continue;
        if (n < 0 && errno == EAGAIN) break;
        if (n < 0) return -1;
        at += (size_t)n;
    }
    return (int32_t)at;
}

// Makes room for the next program.
void native_pipe_let_go(void) { hang_up(); }

// What was written last can still be read after this, unless something that came is left unread.
void native_pipe_close(void) {
    if (line >= 0) {
        uint8_t rest[4096];
        shutdown(line, SHUT_WR);
        while (recv(line, rest, sizeof rest, 0) > 0) {}
    }
    hang_up();
    if (door < 0) return;
    unlink(place.sun_path);
    close(door);
    door = -1;
}
