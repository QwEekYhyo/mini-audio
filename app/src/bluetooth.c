#include <bluetooth.h>
#include <gio/gio.h>
#include <glib.h>
#include <glibconfig.h>
#include <string.h>

/**
 * Retrieve the list of devices from Bluez
 */
static void
get_devices(GObject *src_obj, GAsyncResult *result, gpointer data);

/**
 * Retrieve device with corresponding object path from device list
 *
 * @param state The current Bluetooth state
 * @param object_path Object path being searched for
 *
 * @return The device found in the device list or NULL if nothing was found
 */
static Device *
get_device_from_object_path(BluetoothState *state, const gchar *object_path);

static void
on_device_disconnected(GDBusConnection *connection,
                       const gchar     *sender_name,
                       const gchar     *object_path,
                       const gchar     *interface_name,
                       const gchar     *signal_name,
                       GVariant        *parameters,
                       gpointer         user_data)
{
    BluetoothState *state;
    Device         *device;

    (void)connection;
    (void)sender_name;
    (void)interface_name;
    (void)signal_name;
    (void)parameters;

    state = (BluetoothState *)user_data;

    device = get_device_from_object_path(state, object_path);

    if (!device)
    {
        g_warning(
            "The app and Bluez are out of sync: unknown device disconnected\n"
        );
        return;
    }

    device->connected = FALSE;

    if (device->is_default)
    {
        device->is_default = FALSE;

        if (state->on_default_change)
        {
            state->on_default_change(TRUE,
                                     device,
                                     state->on_default_change_data);
        }

        // TODO: promote a new default device
    }
}

int
bluetooth_init(BluetoothState *state)
{
    GError *error = NULL;

    // Doing synchronous calls for now, this could probably be optimized
    state->sys_bus_con = g_bus_get_sync(G_BUS_TYPE_SYSTEM, NULL, &error);

    if (!state->sys_bus_con)
    {
        g_printerr("D-Bus error: %s\n",
                   error ? error->message : "Unknown error");
        g_error_free(error);

        return -1;
    }

    // TODO: watch out for a "deinit" call while this hasn't executed yet
    g_dbus_connection_call(state->sys_bus_con,
                           "org.bluez",
                           "/",
                           "org.freedesktop.DBus.ObjectManager",
                           "GetManagedObjects",
                           NULL,
                           G_VARIANT_TYPE("(a{oa{sa{sv}}})"),
                           G_DBUS_CALL_FLAGS_NONE,
                           -1,
                           NULL,
                           get_devices,
                           (gpointer)state);

    // Maybe this is not the right place for this call
    state->disconnection_subscription =
        g_dbus_connection_signal_subscribe(state->sys_bus_con,
                                           "org.bluez",
                                           "org.bluez.Device1",
                                           "Disconnected",
                                           NULL,
                                           NULL,
                                           G_DBUS_SIGNAL_FLAGS_NONE,
                                           on_device_disconnected,
                                           (gpointer)state,
                                           NULL);

    return 0;
}

void
bluetooth_deinit(BluetoothState *state)
{
    Device *device;

    for (gsize device_i = 0; device_i < NB_DEVICE; device_i++)
    {
        device = &state->devices[device_i];

        if (!device->allocated)
        {
            continue;
        }

        if (device->name)
        {
            g_free(device->name);
        }

        if (device->object_path)
        {
            g_free(device->object_path);
        }
    }

    if (state->disconnection_subscription)
    {
        g_dbus_connection_signal_unsubscribe(state->sys_bus_con,
                                             state->disconnection_subscription);
    }

    if (state->sys_bus_con)
    {
        g_object_unref(state->sys_bus_con);
    }

    memset(state, 0, sizeof(BluetoothState));
}

Device *
get_first_connected_device(BluetoothState *state)
{
    Device *device;

    for (gsize device_i = 0; device_i < NB_DEVICE; device_i++)
    {
        device = &state->devices[device_i];

        if (device->allocated && device->connected && device->paired)
        {
            return device;
        }
    }

    return NULL;
}

Device *
get_default_device(BluetoothState *state)
{
    Device *device;

    for (gsize device_i = 0; device_i < NB_DEVICE; device_i++)
    {
        device = &state->devices[device_i];

        if (device->allocated && device->is_default)
        {
            return device;
        }
    }

    return NULL;
}

void
set_default_device(BluetoothState *state, Device *device)
{
    Device *old_default;

    old_default = get_default_device(state);

    if (old_default)
    {
        old_default->is_default = FALSE;
    }

    device->is_default = TRUE;
}

static Device *
get_device_from_object_path(BluetoothState *state, const gchar *object_path)
{
    Device *device;

    for (gsize device_i = 0; device_i < NB_DEVICE; device_i++)
    {
        device = &state->devices[device_i];

        if (device->allocated &&
            g_strcmp0(object_path, device->object_path) == 0)
        {
            return device;
        }
    }

    return NULL;
}

void
bluetooth_on_default_device_change(BluetoothState             *state,
                                   DefaultDeviceChangeCallback cb,
                                   gpointer                    user_data)
{
    state->on_default_change      = cb;
    state->on_default_change_data = user_data;
}

/*
void
bluetooth_set_disconnected_cb(Device             *device,
                              GDBusSignalCallback cb,
                              gpointer            user_data)
{
    if (!device->allocated || !device->object_path)
    {
        g_warning("Could not set disconnected callback for device: device is "
                  "invalid\n");
        return;
    }

    device->subscription_id =
        g_dbus_connection_signal_subscribe(sys_bus_con,
                                           "org.bluez",
                                           "org.bluez.Device1",
                                           "Disconnected",
                                           device->object_path,
                                           NULL,
                                           G_DBUS_SIGNAL_FLAGS_NONE,
                                           cb,
                                           user_data,
                                           NULL);
}
*/

void
debug_devices(const BluetoothState *state)
{
    const Device *device;

    for (gsize device_i = 0; device_i < NB_DEVICE; device_i++)
    {
        device = &state->devices[device_i];
        g_print("Device %lu {\n", device_i);
        g_print("  allocated: %d,\n", device->allocated);

        if (device->name)
            g_print("  name: %s,\n", device->name);

        if (device->object_path)
            g_print("  name: %s,\n", device->object_path);

        g_print("  paired: %d,\n", device->paired);
        g_print("  connected: %d,\n", device->connected);
        g_print("}\n\n");
    }
}

static void
get_devices(GObject *src_obj, GAsyncResult *result, gpointer data)
{
    BluetoothState  *state;
    GDBusConnection *con;
    GError          *error;
    GVariant        *reply;
    GVariant        *objects;
    GVariantIter     iter;
    const gchar     *object_path;
    GVariant        *ifaces_and_props;
    gsize            device_index;
    Device          *connected_device;

    state            = (BluetoothState *)data;
    con              = (GDBusConnection *)src_obj;
    error            = NULL;
    objects          = NULL;
    ifaces_and_props = NULL;
    device_index     = 0;

    // Reply is of type: (a{oa{sa{sv}}})
    // (out ARRAY of DICT_ENTRY<OBJPATH,ARRAY of DICT_ENTRY<STRING,ARRAY of
    // DICT_ENTRY<STRING,VARIANT>>> objpath_interfaces_and_properties)
    reply = g_dbus_connection_call_finish(con, result, &error);

    if (!reply)
    {
        g_printerr("D-Bus error: %s\n",
                   error ? error->message : "Unknown error");
        g_error_free(error);

        return;
    }

    // Get array out of the tuple
    objects = g_variant_get_child_value(reply, 0);
    g_variant_unref(reply);

    g_variant_iter_init(&iter, objects);
    while (g_variant_iter_next(&iter,
                               "{&o@a{sa{sv}}}",
                               &object_path,
                               &ifaces_and_props))
    {
        GVariant    *props;
        gboolean     prop_exists;
        gboolean     paired;
        const gchar *name;

        if (device_index >= NB_DEVICE)
        {
            g_warning("Maximum number of Bluetooth devices reached");
            g_variant_unref(ifaces_and_props);
            ifaces_and_props = NULL;
            break;
        }

        props = NULL;

        // Look for properties of objects with the Bluez Device1 interface
        // This gets a list of properties which are String -> Variant
        props = g_variant_lookup_value(ifaces_and_props,
                                       "org.bluez.Device1",
                                       G_VARIANT_TYPE("a{sv}"));

        // If the object doesn't have the Device1 interface, skip it
        if (!props)
        {
            // Only unreferencing ifaces_and_props because we Get it with '@'
            // which creates a new reference whereas '&' is a pointer that
            // shouldn't be freed
            g_variant_unref(ifaces_and_props);
            // Avoid use after free?
            ifaces_and_props = NULL;
            continue;
        }

        paired      = FALSE;
        prop_exists = g_variant_lookup(props, "Paired", "b", &paired);

        if (paired)
        {
            Device *device;

            device = &state->devices[device_index];

            device->paired = paired;

            prop_exists =
                g_variant_lookup(props, "Connected", "b", &device->connected);

            prop_exists = g_variant_lookup(props, "Alias", "&s", &name);

            if (prop_exists)
            {
                device->name = g_strdup(name);
            }

            device->object_path = g_strdup(object_path);

            device->allocated = 1;

            device_index++;
        }

        g_variant_unref(props);
        g_variant_unref(ifaces_and_props);
        props            = NULL;
        ifaces_and_props = NULL;
    }

    g_variant_unref(objects);
}
