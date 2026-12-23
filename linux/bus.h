/* bus.h - libdbus, loaded at runtime, for the parts of the engine that talk on
 * the session bus (tray.c, kwin.c). Each has a connection of its own. */
#pragma once
#include <dbus/dbus.h>
#include <stdbool.h>

#define LIBDBUS(X) \
    X(dbus_bus_get_private) X(dbus_bus_add_match) X(dbus_bus_get_unique_name) X(dbus_connection_set_exit_on_disconnect) X(dbus_connection_get_unix_fd) \
    X(dbus_connection_read_write) X(dbus_connection_pop_message) X(dbus_connection_get_is_connected) X(dbus_connection_has_messages_to_send) \
    X(dbus_connection_send) X(dbus_connection_flush) X(dbus_connection_close) X(dbus_connection_unref) \
    X(dbus_message_new_method_call) X(dbus_message_new_method_return) X(dbus_message_new_error) X(dbus_message_new_signal) \
    X(dbus_message_set_auto_start) X(dbus_message_set_no_reply) X(dbus_message_get_no_reply) X(dbus_message_get_reply_serial) X(dbus_message_unref) \
    X(dbus_message_get_type) X(dbus_message_get_interface) X(dbus_message_get_member) X(dbus_message_get_path) X(dbus_message_get_sender) \
    X(dbus_message_has_signature) X(dbus_message_iter_init) X(dbus_message_iter_init_append) X(dbus_message_iter_get_arg_type) \
    X(dbus_message_iter_get_basic) X(dbus_message_iter_next) X(dbus_message_iter_recurse) X(dbus_message_iter_append_basic) \
    X(dbus_message_iter_append_fixed_array) X(dbus_message_iter_open_container) X(dbus_message_iter_close_container)
#define X(f) extern __typeof__(&f) p_##f;
LIBDBUS(X)
#undef X

/* A connection of the caller's own; NULL with *why set (or without, where there is no session bus). */
DBusConnection *bus_open(const char **why);
void bus_close(DBusConnection *bus);
