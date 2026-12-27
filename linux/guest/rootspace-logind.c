// SPDX-License-Identifier: GPL-3.0-or-later

// A minimal org.freedesktop.login1 for PRoot, where systemd-logind cannot run: the desktop's
// own Shut Down and Restart write a request the app reads from /run/rootspace/power.
// libdbus is loaded at run time, like libX11 in the bridge.
#include <dlfcn.h>
#include <stddef.h>
#include <stdio.h>

typedef struct DBusConnection DBusConnection;
typedef struct DBusMessage DBusMessage;

#define FN(ret, name, ...) static ret (*name)(__VA_ARGS__)
FN(DBusConnection *, dbus_bus_get_private, int, void *);
FN(int, dbus_bus_request_name, DBusConnection *, const char *, unsigned, void *);
FN(int, dbus_connection_read_write, DBusConnection *, int);
FN(DBusMessage *, dbus_connection_pop_message, DBusConnection *);
FN(int, dbus_message_is_method_call, DBusMessage *, const char *, const char *);
FN(int, dbus_message_get_type, DBusMessage *);
FN(DBusMessage *, dbus_message_new_method_return, DBusMessage *);
FN(DBusMessage *, dbus_message_new_error, DBusMessage *, const char *, const char *);
FN(int, dbus_message_append_args, DBusMessage *, int, ...);
FN(int, dbus_connection_send, DBusConnection *, DBusMessage *, unsigned *);
FN(void, dbus_connection_flush, DBusConnection *);
FN(void, dbus_message_unref, DBusMessage *);

static int load(void) {
    void *h = dlopen("libdbus-1.so.3", RTLD_NOW);
    if (!h) return -1;
#define LOAD(name) if (!(*(void **)&name = dlsym(h, #name))) return -1
    LOAD(dbus_bus_get_private); LOAD(dbus_bus_request_name); LOAD(dbus_connection_read_write);
    LOAD(dbus_connection_pop_message); LOAD(dbus_message_is_method_call);
    LOAD(dbus_message_get_type); LOAD(dbus_message_new_method_return);
    LOAD(dbus_message_new_error); LOAD(dbus_message_append_args); LOAD(dbus_connection_send);
    LOAD(dbus_connection_flush); LOAD(dbus_message_unref);
    return 0;
}

static void request(const char *path, const char *what) {
    FILE *f = fopen(path, "w");
    if (!f) return;
    fprintf(f, "%s\n", what);
    fclose(f);
}

int run_logind(const char *power_path) {
    static const char *const iface = "org.freedesktop.login1.Manager";
    if (load()) return 1;
    DBusConnection *c = dbus_bus_get_private(1 /* system bus */, NULL);
    if (!c || dbus_bus_request_name(c, "org.freedesktop.login1", 4 /* do not queue */, NULL) != 1)
        return 1;
    while (dbus_connection_read_write(c, -1)) {
        DBusMessage *m;
        while ((m = dbus_connection_pop_message(c))) {
            if (dbus_message_get_type(m) != 1 /* method call */) {
                dbus_message_unref(m);
                continue;
            }
#define IS(name) dbus_message_is_method_call(m, iface, name)
            const char *answer = NULL, *action = NULL;
            if (IS("CanPowerOff") || IS("CanReboot")) answer = "yes";
            else if (IS("CanSuspend") || IS("CanHibernate") || IS("CanHybridSleep")
                    || IS("CanSuspendThenHibernate")) answer = "no";
            else if (IS("PowerOff") || IS("PowerOffWithFlags")) action = "poweroff";
            else if (IS("Reboot") || IS("RebootWithFlags")) action = "reboot";
            DBusMessage *r = answer || action ? dbus_message_new_method_return(m)
                    : dbus_message_new_error(m, "org.freedesktop.DBus.Error.UnknownMethod",
                                             "not provided by Rootspace");
            if (r) {
                if (answer) dbus_message_append_args(r, 's', &answer, 0);
                dbus_connection_send(c, r, NULL);
                dbus_connection_flush(c);
                dbus_message_unref(r);
            }
            if (action) request(power_path, action);
            dbus_message_unref(m);
        }
    }
    return 0;
}
