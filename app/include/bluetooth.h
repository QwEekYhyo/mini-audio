#ifndef MABEBE_BLUETOOTH_H
#define MABEBE_BLUETOOTH_H

#include <gio/gio.h>
#include <glib.h>

typedef struct
{
    gchar   *name;
    gboolean paired;
    gboolean connected;
    char    *object_path;
    guint    subscription_id;
    gboolean allocated;
} Device;

// TODO: make an error type or something

int  bluetooth_init(void);
void bluetooth_deinit(void);

Device *get_connected_device(void);

void bluetooth_set_disconnected_cb(Device             *device,
                                   GDBusSignalCallback cb,
                                   gpointer            user_data);

void debug_devices(void);

#endif
