// The file dialogs of the desktop, which it shows for programs through its portal. The dialog is a program of its own, and
// the editor's window has to go on listening to the desktop meanwhile, or it gets cut off. So nothing here waits.
#include "text16.h"
#include <ctype.h>
#include <dbus/dbus.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { ASK_OPEN = 0 };
enum { FAILED = -1, CANCELLED = 0, CHOSEN = 1, OPEN = 2 };

#define PORTAL "org.freedesktop.portal.Desktop"
#define PORTAL_PATH "/org/freedesktop/portal/desktop"
#define REQUEST "org.freedesktop.portal.Request"

static DBusConnection *bus;
static dbus_uint32_t asked;
// What the portal calls the open dialog.
static char request[512];

static void add_option(DBusMessageIter *options, const char *name, const char *type, const char *text, dbus_bool_t on) {
    DBusMessageIter entry, value;
    dbus_message_iter_open_container(options, DBUS_TYPE_DICT_ENTRY, NULL, &entry);
    dbus_message_iter_append_basic(&entry, DBUS_TYPE_STRING, &name);
    dbus_message_iter_open_container(&entry, DBUS_TYPE_VARIANT, type, &value);
    if (type[0] == 's') {
        dbus_message_iter_append_basic(&value, DBUS_TYPE_STRING, &text);
    } else if (type[0] == 'b') {
        dbus_message_iter_append_basic(&value, DBUS_TYPE_BOOLEAN, &on);
    } else {
        // A path is bytes with a zero after them.
        DBusMessageIter bytes;
        dbus_message_iter_open_container(&value, DBUS_TYPE_ARRAY, "y", &bytes);
        dbus_message_iter_append_fixed_array(&bytes, DBUS_TYPE_BYTE, &text, (int)strlen(text) + 1);
        dbus_message_iter_close_container(&value, &bytes);
    }
    dbus_message_iter_close_container(&entry, &value);
    dbus_message_iter_close_container(options, &entry);
}

static void add_pattern(DBusMessageIter *patterns, const char *pattern) {
    DBusMessageIter one;
    dbus_uint32_t glob = 0;
    dbus_message_iter_open_container(patterns, DBUS_TYPE_STRUCT, NULL, &one);
    dbus_message_iter_append_basic(&one, DBUS_TYPE_UINT32, &glob);
    dbus_message_iter_append_basic(&one, DBUS_TYPE_STRING, &pattern);
    dbus_message_iter_close_container(patterns, &one);
}

// `kinds` has the name and the patterns of each kind of file, with a zero after each and one more at the end.
static void add_kinds(DBusMessageIter *options, const uint16_t *kinds) {
    DBusMessageIter entry, value, list;
    const char *name = "filters";
    dbus_message_iter_open_container(options, DBUS_TYPE_DICT_ENTRY, NULL, &entry);
    dbus_message_iter_append_basic(&entry, DBUS_TYPE_STRING, &name);
    dbus_message_iter_open_container(&entry, DBUS_TYPE_VARIANT, "a(sa(us))", &value);
    dbus_message_iter_open_container(&value, DBUS_TYPE_ARRAY, "(sa(us))", &list);
    while (*kinds) {
        char label[256], patterns[512];
        const char *text = label;
        if (!to_utf8(kinds, label, sizeof label)) break;
        while (*kinds) kinds++;
        kinds++;
        if (!to_utf8(kinds, patterns, sizeof patterns)) break;
        while (*kinds) kinds++;
        kinds++;
        DBusMessageIter kind, all;
        dbus_message_iter_open_container(&list, DBUS_TYPE_STRUCT, NULL, &kind);
        dbus_message_iter_append_basic(&kind, DBUS_TYPE_STRING, &text);
        dbus_message_iter_open_container(&kind, DBUS_TYPE_ARRAY, "(us)", &all);
        for (char *rest, *p = strtok_r(patterns, ";", &rest); p; p = strtok_r(NULL, ";", &rest)) {
            // On Linux `*.*` leaves out the files without an extension, and `*.png` those of cameras that write PNG.
            if (!strcmp(p, "*.*")) p = "*";
            add_pattern(&all, p);
            char big[64];
            size_t n = strlen(p);
            if (n < sizeof big) {
                for (size_t i = 0; i <= n; i++) big[i] = (char)toupper((unsigned char)p[i]);
                if (strcmp(big, p)) add_pattern(&all, big);
            }
        }
        dbus_message_iter_close_container(&kind, &all);
        dbus_message_iter_close_container(&list, &kind);
    }
    dbus_message_iter_close_container(&value, &list);
    dbus_message_iter_close_container(&entry, &value);
    dbus_message_iter_close_container(options, &entry);
}

static int hang_up(int how) {
    if (bus) {
        dbus_connection_close(bus);
        dbus_connection_unref(bus);
    }
    bus = NULL;
    request[0] = 0;
    return how;
}

static int ask(int32_t what, const char *title, const uint16_t *kinds, const char *folder, const char *name) {
    dbus_threads_init_default();
    bus = dbus_bus_get_private(DBUS_BUS_SESSION, NULL);
    if (!bus) return FAILED;
    dbus_connection_set_exit_on_disconnect(bus, FALSE);
    dbus_bus_add_match(bus, "type='signal',interface='" REQUEST "',member='Response'", NULL);
    dbus_bus_add_match(bus, "type='signal',sender='org.freedesktop.DBus',member='NameOwnerChanged',arg0='" PORTAL "'", NULL);
    DBusMessage *m = dbus_message_new_method_call(PORTAL, PORTAL_PATH, "org.freedesktop.portal.FileChooser", what == ASK_OPEN ? "OpenFile" : "SaveFile");
    if (!m) return hang_up(FAILED);
    const char *parent = "";
    DBusMessageIter args, options;
    dbus_message_iter_init_append(m, &args);
    dbus_message_iter_append_basic(&args, DBUS_TYPE_STRING, &parent);
    dbus_message_iter_append_basic(&args, DBUS_TYPE_STRING, &title);
    dbus_message_iter_open_container(&args, DBUS_TYPE_ARRAY, "{sv}", &options);
    add_option(&options, "handle_token", "s", "bloodpix", FALSE);
    add_option(&options, "modal", "b", NULL, TRUE);
    if (*folder) add_option(&options, "current_folder", "ay", folder, FALSE);
    if (what != ASK_OPEN && *name) add_option(&options, "current_name", "s", name, FALSE);
    add_kinds(&options, kinds);
    dbus_message_iter_close_container(&args, &options);
    dbus_bool_t sent = dbus_connection_send(bus, m, &asked);
    dbus_message_unref(m);
    if (!sent) return hang_up(FAILED);
    dbus_connection_flush(bus);
    return OPEN;
}

static int hex(char c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1; }

// The path of a `file://` address.
static int path_of(const char *uri, char *out, size_t room) {
    if (strncmp(uri, "file://", 7)) return 0;
    uri = strchr(uri + 7, '/');
    size_t n = 0;
    while (uri && *uri) {
        if (n + 1 >= room) return 0;
        int high = *uri == '%' ? hex(uri[1]) : -1, low = high >= 0 ? hex(uri[2]) : -1;
        if (*uri == '%' && (low < 0 || !(high | low))) return 0;
        out[n++] = *uri == '%' ? (char)(high << 4 | low) : *uri;
        uri += *uri == '%' ? 3 : 1;
    }
    out[n] = 0;
    return n > 0;
}

// Reads what the user did in the dialog.
static int answer(DBusMessage *m, uint16_t *path, size_t path_len) {
    DBusMessageIter args, options;
    dbus_uint32_t how = 2;
    if (!dbus_message_has_signature(m, "ua{sv}") || !dbus_message_iter_init(m, &args)) return FAILED;
    dbus_message_iter_get_basic(&args, &how);
    if (how) return how == 1 ? CANCELLED : FAILED;
    dbus_message_iter_next(&args);
    for (dbus_message_iter_recurse(&args, &options); dbus_message_iter_get_arg_type(&options); dbus_message_iter_next(&options)) {
        DBusMessageIter entry, value, uris;
        const char *name, *uri;
        dbus_message_iter_recurse(&options, &entry);
        dbus_message_iter_get_basic(&entry, &name);
        dbus_message_iter_next(&entry);
        dbus_message_iter_recurse(&entry, &value);
        if (strcmp(name, "uris") || dbus_message_iter_get_arg_type(&value) != DBUS_TYPE_ARRAY || dbus_message_iter_get_element_type(&value) != DBUS_TYPE_STRING) continue;
        dbus_message_iter_recurse(&value, &uris);
        if (!dbus_message_iter_get_arg_type(&uris)) return FAILED;
        dbus_message_iter_get_basic(&uris, &uri);
        char chosen[PATH_MAX];
        return path_of(uri, chosen, sizeof chosen) && to_utf16(chosen, path, path_len) ? CHOSEN : FAILED;
    }
    return FAILED;
}

// Looks at what has come since the last time.
static int look(uint16_t *path, size_t path_len) {
    dbus_connection_read_write(bus, 0);
    for (DBusMessage *m; (m = dbus_connection_pop_message(bus)); dbus_message_unref(m)) {
        const char *from = dbus_message_get_path(m), *text = NULL;
        int how = OPEN;
        if (dbus_message_get_reply_serial(m) == asked && dbus_message_get_type(m) == DBUS_MESSAGE_TYPE_ERROR) {
            how = FAILED;
        } else if (dbus_message_get_reply_serial(m) == asked && dbus_message_get_type(m) == DBUS_MESSAGE_TYPE_METHOD_RETURN) {
            if (dbus_message_get_args(m, NULL, DBUS_TYPE_OBJECT_PATH, &text, DBUS_TYPE_INVALID)) snprintf(request, sizeof request, "%s", text);
        } else if (dbus_message_is_signal(m, REQUEST, "Response")) {
            // An old portal chooses the name itself, so an answer that comes before the name is known counts too.
            if (!request[0] || (from && !strcmp(from, request))) how = answer(m, path, path_len);
        } else if (dbus_message_is_signal(m, "org.freedesktop.DBus", "NameOwnerChanged")) {
            const char *name, *old, *new;
            if (dbus_message_get_args(m, NULL, DBUS_TYPE_STRING, &name, DBUS_TYPE_STRING, &old, DBUS_TYPE_STRING, &new, DBUS_TYPE_INVALID) && *old && !*new) how = FAILED;
        }
        if (how != OPEN) {
            dbus_message_unref(m);
            return hang_up(how);
        }
    }
    return dbus_connection_get_is_connected(bus) ? OPEN : hang_up(FAILED);
}

// Shows a dialog if none is open, and otherwise looks whether the user is done with it. Returns 2 while it's open, 1 if a file
// was chosen, 0 if not, -1 if the dialog failed. `path` holds the suggested name, and gets the chosen path.
int32_t native_ask_file(int32_t what, const uint16_t *title, const uint16_t *kinds, const uint16_t *folder, uint16_t *path, size_t path_len) {
    if (path_len == 0) return FAILED;
    if (bus) return look(path, path_len);
    char text[512], near[PATH_MAX], name[512];
    if (!to_utf8(title, text, sizeof text)) text[0] = 0;
    if (!to_utf8(folder, near, sizeof near)) near[0] = 0;
    if (!to_utf8(path, name, sizeof name)) name[0] = 0;
    return ask(what, text, kinds, near, name);
}

// Takes the open dialog away.
void native_ask_stop(void) {
    if (!bus) return;
    DBusMessage *m = request[0] ? dbus_message_new_method_call(PORTAL, request, REQUEST, "Close") : NULL;
    if (m) {
        dbus_message_set_no_reply(m, TRUE);
        dbus_connection_send(bus, m, NULL);
        dbus_connection_flush(bus);
        dbus_message_unref(m);
    }
    hang_up(CANCELLED);
}
