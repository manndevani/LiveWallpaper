/* bus.c - see bus.h. */
#include "bus.h"
#include "lw.h"
#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

#define X(f) __typeof__(&f) p_##f;
LIBDBUS(X)
#undef X

static bool lib_load(void)
{
    static int loaded = -1;
    if (loaded >= 0) return loaded;
    void *lib = dlopen("libdbus-1.so.3", RTLD_NOW | RTLD_LOCAL);
    loaded = 0;
    if (!lib) return false;
#define X(f) if (!(*(void **)&p_##f = dlsym(lib, #f))) return false;
    LIBDBUS(X)
#undef X
    loaded = 1;
    return true;
}

DBusConnection *bus_open(const char **why)
{
    const char *addr = getenv("DBUS_SESSION_BUS_ADDRESS"), *run = getenv("XDG_RUNTIME_DIR");
    char at[PATH_LEN];
    *why = NULL;
    snprintf(at, sizeof at, "%s/bus", run ? run : "");
    if (!(addr && *addr) && access(at, F_OK)) return NULL; /* no session bus: libdbus would start one */
    if (!lib_load()) { *why = "libdbus-1.so.3 is missing"; return NULL; }
    DBusConnection *bus = p_dbus_bus_get_private(DBUS_BUS_SESSION, NULL);
    if (!bus) { *why = "can't reach the session's D-Bus"; return NULL; }
    p_dbus_connection_set_exit_on_disconnect(bus, FALSE);
    return bus;
}

void bus_close(DBusConnection *bus)
{
    p_dbus_connection_close(bus);
    p_dbus_connection_unref(bus);
}
