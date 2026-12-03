#ifndef MABEBE_BLUETOOTH_H
#define MABEBE_BLUETOOTH_H

#include <gio/gio.h>
#include <glib.h>

#define NB_DEVICE 10

typedef struct
{
    gchar   *name;
    gboolean paired;
    gboolean connected;
    gboolean is_default;
    gchar   *object_path;
    gboolean allocated;
} Device;

// TODO: make an error type or something

typedef void (*DefaultDeviceChangeCallback)(gboolean      disconnected,
                                            const Device *device,
                                            gpointer      user_data);

typedef struct
{
    GDBusConnection            *sys_bus_con;
    Device                      devices[NB_DEVICE];
    guint                       connection_subscription;
    guint                       disconnection_subscription;
    DefaultDeviceChangeCallback on_default_change;
    gpointer                   *on_default_change_data;
} BluetoothState;

int
bluetooth_init(BluetoothState *state);
void
bluetooth_deinit(BluetoothState *state);

Device *
get_first_connected_device(BluetoothState *state);

Device *
get_default_device(BluetoothState *state);
void
set_default_device(BluetoothState *state, Device *device);

/**
 * This is actually more like a "the default device disconnected" or "there is a
 * new default connected" callback
 */
void
bluetooth_on_default_device_change(BluetoothState             *state,
                                   DefaultDeviceChangeCallback cb,
                                   gpointer                    user_data);

void
debug_devices(const BluetoothState *state);

#endif
