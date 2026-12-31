// Images on the Wayland clipboard. A window may only use the clipboard while it has the keyboard, and `ui` keeps its connection to
// itself. So this has its own one, through the protocol for clipboard managers. A thread listens to it, as other programs ask
// for the image whenever they like. Desktops without that protocol, such as GNOME, share no images.
#include "ext-data-control-v1.h"
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <wayland-client.h>

enum { COPIED_PNG = 0, COPIED_BITMAP = 1, FORMS = 2 };
enum { FILE_HEADER = 14 };
// How long another program may stay silent in the middle of an image.
enum { PATIENCE_MS = 1000, READER_PATIENCE_MS = 5000 };
static const size_t MOST = (size_t)1 << 30;

// The names of each form, the usual one first.
static const char *const names[FORMS][4] = {{"image/png"}, {"image/bmp", "image/x-bmp", "image/x-MS-bmp"}};

typedef struct {
    int users;
    size_t size;
    uint8_t bytes[];
} Blob;

// What a program offers, as long as it does. `forms` has the first name of each form that it knows, and `own` is the number of
// this editor's copy, or 0.
typedef struct {
    struct ext_data_control_offer_v1 *offer;
    const char *forms[FORMS];
    uint32_t own;
} Offer;

static pthread_once_t once = PTHREAD_ONCE_INIT;
// Holds for everything below.
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static struct wl_display *display;
static struct ext_data_control_manager_v1 *manager;
static struct ext_data_control_device_v1 *device;
static struct wl_seat *seat;
static int live;
static uint32_t count = 1;
// The one that is being told about, and the one on the clipboard.
static Offer coming, there;
static struct ext_data_control_source_v1 *source;
static Blob *given[FORMS];
static uint32_t copies, given_count;
static char own_name[64];
// The image that was read last, and the count it had.
static Blob *read_last[FORMS];
static uint32_t read_count[FORMS];

static Blob *blob(size_t room) {
    Blob *b = malloc(sizeof *b + room);
    if (b) *b = (Blob){.users = 1};
    return b;
}

static void drop(Blob *b) {
    if (b && !--b->users) free(b);
}

static void forget(Offer *o) {
    if (o->offer) ext_data_control_offer_v1_destroy(o->offer);
    *o = (Offer){0};
}

// ---- What the desktop tells. The thread has the lock during these.

static void offer_name(void *data, struct ext_data_control_offer_v1 *offer, const char *name) {
    (void)data;
    if (offer != coming.offer) return;
    for (int f = 0; f < FORMS; f++) {
        for (int i = 0; i < 4 && names[f][i] && !coming.forms[f]; i++) if (!strcmp(name, names[f][i])) coming.forms[f] = names[f][i];
    }
    if (copies && !strcmp(name, own_name)) coming.own = copies;
}
static const struct ext_data_control_offer_v1_listener offer_events = {.offer = offer_name};

static void device_offer(void *data, struct ext_data_control_device_v1 *d, struct ext_data_control_offer_v1 *offer) {
    (void)data, (void)d;
    forget(&coming);
    coming.offer = offer;
    ext_data_control_offer_v1_add_listener(offer, &offer_events, NULL);
}

static void device_selection(void *data, struct ext_data_control_device_v1 *d, struct ext_data_control_offer_v1 *offer) {
    (void)data, (void)d;
    forget(&there);
    if (offer && offer == coming.offer) {
        there = coming;
        coming = (Offer){0};
    }
    // The editor's own copy was counted when it was made.
    if (there.own) count = given_count;
    else count++;
}

static void device_primary(void *data, struct ext_data_control_device_v1 *d, struct ext_data_control_offer_v1 *offer) {
    (void)data, (void)d;
    if (offer && offer == coming.offer) forget(&coming);
}

static void device_finished(void *data, struct ext_data_control_device_v1 *d) {
    (void)data, (void)d;
    live = 0;
}
static const struct ext_data_control_device_v1_listener device_events = {
    .data_offer = device_offer, .selection = device_selection, .finished = device_finished, .primary_selection = device_primary};

// Another program wants the image. Writing can take long, so nobody waits for the lock meanwhile.
static void source_send(void *data, struct ext_data_control_source_v1 *s, const char *name, int32_t fd) {
    (void)data;
    Blob *b = NULL;
    if (s == source) {
        if (!strcmp(name, names[COPIED_PNG][0])) b = given[COPIED_PNG];
        if (!strcmp(name, names[COPIED_BITMAP][0])) b = given[COPIED_BITMAP];
    }
    if (b) {
        b->users++;
        pthread_mutex_unlock(&lock);
        fcntl(fd, F_SETFL, fcntl(fd, F_GETFL) | O_NONBLOCK);
        for (size_t at = 0; at < b->size;) {
            ssize_t n = write(fd, b->bytes + at, b->size - at);
            if (n >= 0) at += (size_t)n;
            else if (errno == EAGAIN) {
                struct pollfd p = {.fd = fd, .events = POLLOUT};
                if (poll(&p, 1, READER_PATIENCE_MS) <= 0) break;
            } else if (errno != EINTR) break;
        }
        pthread_mutex_lock(&lock);
        drop(b);
    }
    close(fd);
}

static void source_cancelled(void *data, struct ext_data_control_source_v1 *s) {
    (void)data;
    ext_data_control_source_v1_destroy(s);
    if (s != source) return;
    source = NULL;
    for (int f = 0; f < FORMS; f++) {
        drop(given[f]);
        given[f] = NULL;
    }
}
static const struct ext_data_control_source_v1_listener source_events = {.send = source_send, .cancelled = source_cancelled};

// The older protocol differs from this one only in its name.
static struct wl_interface older;

static void global(void *data, struct wl_registry *registry, uint32_t name, const char *interface, uint32_t version) {
    (void)version;
    struct wl_interface const **kind = data;
    if (!seat && !strcmp(interface, wl_seat_interface.name)) seat = wl_registry_bind(registry, name, &wl_seat_interface, 1);
    int newer = !strcmp(interface, ext_data_control_manager_v1_interface.name);
    if (!newer && (manager || strcmp(interface, older.name))) return;
    if (manager && *kind == &ext_data_control_manager_v1_interface) return;
    if (manager) wl_proxy_destroy((struct wl_proxy *)manager);
    *kind = newer ? &ext_data_control_manager_v1_interface : &older;
    manager = wl_registry_bind(registry, name, *kind, 1);
}
static void global_gone(void *data, struct wl_registry *registry, uint32_t name) { (void)data, (void)registry, (void)name; }
static const struct wl_registry_listener registry_events = {.global = global, .global_remove = global_gone};

static void *listen_to(void *data) {
    (void)data;
    int fd = wl_display_get_fd(display);
    pthread_mutex_lock(&lock);
    while (live) {
        while (wl_display_prepare_read(display)) wl_display_dispatch_pending(display);
        int full = wl_display_flush(display) < 0 && errno == EAGAIN;
        pthread_mutex_unlock(&lock);
        struct pollfd p = {.fd = fd, .events = (short)(full ? POLLIN | POLLOUT : POLLIN)};
        int n = poll(&p, 1, -1);
        if (n > 0 && p.revents & (POLLIN | POLLERR | POLLHUP)) wl_display_read_events(display);
        else wl_display_cancel_read(display);
        pthread_mutex_lock(&lock);
        if (wl_display_dispatch_pending(display) < 0) live = 0;
    }
    pthread_mutex_unlock(&lock);
    return NULL;
}

static void start(void) {
    struct wl_interface const *kind = NULL;
    older = ext_data_control_manager_v1_interface;
    older.name = "zwlr_data_control_manager_v1";
    display = wl_display_connect(NULL);
    if (!display) return;
    struct wl_registry *registry = wl_display_get_registry(display);
    wl_registry_add_listener(registry, &registry_events, &kind);
    wl_display_roundtrip(display);
    if (!seat || !manager) return;
    device = ext_data_control_manager_v1_get_data_device(manager, seat);
    ext_data_control_device_v1_add_listener(device, &device_events, NULL);
    // After this it's known what's on the clipboard now.
    if (wl_display_roundtrip(display) < 0) return;
    live = 1;
    // Writing to a program that has left would otherwise end this one. The thread gets the signals that are blocked here.
    sigset_t all, was;
    sigfillset(&all);
    pthread_sigmask(SIG_SETMASK, &all, &was);
    pthread_t thread;
    if (pthread_create(&thread, NULL, listen_to, NULL)) live = 0;
    else pthread_detach(thread);
    pthread_sigmask(SIG_SETMASK, &was, NULL);
}

// ---- What the editor asks

// Goes up whenever a program changes the clipboard.
uint32_t native_clipboard_count(void) {
    pthread_once(&once, start);
    pthread_mutex_lock(&lock);
    uint32_t n = count;
    pthread_mutex_unlock(&lock);
    return n;
}

int32_t native_clipboard_has_image(void) {
    pthread_once(&once, start);
    pthread_mutex_lock(&lock);
    int has = live && (there.forms[COPIED_PNG] || there.forms[COPIED_BITMAP]);
    pthread_mutex_unlock(&lock);
    return has;
}

// All that comes from `fd`, or nothing if it stops coming.
static Blob *read_all(int fd) {
    size_t room = 1 << 16;
    Blob *b = blob(room);
    while (b) {
        struct pollfd p = {.fd = fd, .events = POLLIN};
        int ready = poll(&p, 1, PATIENCE_MS);
        if (ready < 0 && errno == EINTR) continue;
        ssize_t n = ready > 0 ? read(fd, b->bytes + b->size, room - b->size) : -1;
        if (n == 0) return b;
        if (n < 0) break;
        b->size += (size_t)n;
        if (b->size < room) continue;
        room *= 2;
        Blob *more = room <= MOST ? realloc(b, sizeof *b + room) : NULL;
        if (!more) break;
        b = more;
    }
    drop(b);
    return NULL;
}

// Copies the start of the image, as much as there's room for. Returns how long all of it is, 0 if there's no such image, or -1
// if the other program doesn't give it.
int64_t native_clipboard_get(int32_t what, uint8_t *out, size_t room) {
    if (what < 0 || what >= FORMS) return 0;
    pthread_once(&once, start);
    pthread_mutex_lock(&lock);
    Blob *b = NULL;
    int failed = 0;
    if (!live || !there.forms[what]) {
        // There's none.
    } else if (there.own && given[what]) {
        b = given[what];
        b->users++;
    } else if (read_last[what] && read_count[what] == count) {
        b = read_last[what];
        b->users++;
    } else {
        int ends[2];
        uint32_t now = count;
        failed = pipe2(ends, O_CLOEXEC) != 0;
        if (!failed) {
            ext_data_control_offer_v1_receive(there.offer, there.forms[what], ends[1]);
            wl_display_flush(display);
            pthread_mutex_unlock(&lock);
            close(ends[1]);
            b = read_all(ends[0]);
            close(ends[0]);
            pthread_mutex_lock(&lock);
            failed = !b;
        }
        // The editor asks for the size first and for the rest then.
        if (b && now == count) {
            drop(read_last[what]);
            read_last[what] = b;
            read_count[what] = now;
            b->users++;
        }
    }
    int64_t size = failed ? -1 : 0;
    if (b) {
        // The editor takes bitmaps without the header that they have in a file.
        size_t skip = what == COPIED_BITMAP ? FILE_HEADER : 0;
        size_t all = b->size > skip ? b->size - skip : 0;
        size_t part = all < room ? all : room;
        if (part) memcpy(out, b->bytes + skip, part);
        size = (int64_t)all;
        drop(b);
    }
    pthread_mutex_unlock(&lock);
    return size;
}

static void put32(uint8_t *to, uint32_t n) {
    for (int i = 0; i < 4; i++) to[i] = (uint8_t)(n >> (8 * i));
}

// Replaces what's on the clipboard. Returns its count of changes with this on it, or -1 if that's not possible.
int64_t native_clipboard_put(const uint8_t *png, size_t png_size, const uint8_t *v5, size_t v5_size, const uint8_t *dib, size_t dib_size) {
    (void)v5, (void)v5_size;
    pthread_once(&once, start);
    Blob *new[FORMS] = {png_size ? blob(png_size) : NULL, dib_size >= 40 ? blob(FILE_HEADER + dib_size) : NULL};
    if (new[COPIED_PNG]) {
        memcpy(new[COPIED_PNG]->bytes, png, png_size);
        new[COPIED_PNG]->size = png_size;
    }
    if (new[COPIED_BITMAP]) {
        // This form has its pixels right at its end.
        uint8_t *to = new[COPIED_BITMAP]->bytes;
        uint32_t header, pixels;
        memcpy(&header, dib, 4);
        memcpy(&pixels, dib + 20, 4);
        size_t all = FILE_HEADER + dib_size;
        memset(to, 0, FILE_HEADER);
        to[0] = 'B', to[1] = 'M';
        put32(to + 2, (uint32_t)all);
        put32(to + 10, pixels && pixels < dib_size ? (uint32_t)(all - pixels) : FILE_HEADER + header);
        memcpy(to + FILE_HEADER, dib, dib_size);
        new[COPIED_BITMAP]->size = all;
    }
    pthread_mutex_lock(&lock);
    struct ext_data_control_source_v1 *s = live && (new[0] || new[1]) ? ext_data_control_manager_v1_create_data_source(manager) : NULL;
    int64_t done = -1;
    if (s) {
        ext_data_control_source_v1_add_listener(s, &source_events, NULL);
        // With this name the editor knows its own copy when it hears of it.
        snprintf(own_name, sizeof own_name, "application/x-bloodpix-copy-%ld-%u", (long)getpid(), ++copies);
        for (int f = 0; f < FORMS; f++) if (new[f]) ext_data_control_source_v1_offer(s, names[f][0]);
        ext_data_control_source_v1_offer(s, own_name);
        ext_data_control_device_v1_set_selection(device, s);
        for (int f = 0; f < FORMS; f++) {
            drop(given[f]);
            given[f] = new[f];
            new[f] = NULL;
        }
        source = s;
        given_count = ++count;
        done = given_count;
        wl_display_flush(display);
    }
    for (int f = 0; f < FORMS; f++) drop(new[f]);
    pthread_mutex_unlock(&lock);
    return done;
}
