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

/**
 * Get an unused / empty slot in the device list
 *
 * @param state The current Bluetooth state
 *
 * @return An unused device in the device list or NULL if the list is full
 */
static Device *
get_unallocated_device(BluetoothState *state);

/**
 * Extract information about an "org.bluez.Device1" DBus object
 * into a Device instance
 *
 * @param[in] state The current Bluetooth state
 * @param[in] object_path Object path of the DBus object
 * @param[in] ifaces_and_props GVariant containg an array of interfaces
 * implemented by the object as well as the associated properties
 * @param[out] error Error that caused this function to return NULL
 *
 * @return The Device instance containing all the extracted information or NULL
 */
static Device *
extract_device_information(BluetoothState *state,
                           const gchar    *object_path,
                           GVariant       *ifaces_and_props,
                           gint           *error);

static void
on_interfaces_added(GDBusConnection *connection,
                    const gchar     *sender_name,
                    const gchar     *object_path,
                    const gchar     *interface_name,
                    const gchar     *signal_name,
                    GVariant        *parameters,
                    gpointer         user_data)
{
    BluetoothState *state;
    GVariant       *ifaces_and_props;
    Device         *device;
    gint            error;

    // This is only for testing purposes
    const gchar *object_path_from_param;

    (void)connection;
    (void)sender_name;
    (void)interface_name;
    (void)signal_name;

    state = (BluetoothState *)user_data;

    g_variant_get(parameters,
                  "(&o@a{sa{sv}})",
                  &object_path,
                  &ifaces_and_props);

    g_print("object_path: %s\nobject_path_from_param: %s\n",
            object_path,
            object_path_from_param);

    device = extract_device_information(state,
                                        object_path,
                                        ifaces_and_props,
                                        &error);

    g_variant_unref(ifaces_and_props);

    if (!device)
    {
        g_warning("Bluez notified of interfaces added but couldn't extract "
                  "device information\n");
        return;
    }

    if (get_default_device(state) == NULL)
    {
        // Promote this one to default
        device->is_default = TRUE;

        if (state->on_default_change)
        {
            state->on_default_change(FALSE,
                                     device,
                                     state->on_default_change_data);
        }
    }
}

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

    // Maybe this is not the right place for subscribing to signals
    state->connection_subscription =
        g_dbus_connection_signal_subscribe(state->sys_bus_con,
                                           "org.bluez",
                                           "org.freedesktop.DBus.ObjectManager",
                                           "InterfacesAdded",
                                           NULL,
                                           NULL,
                                           G_DBUS_SIGNAL_FLAGS_NONE,
                                           on_interfaces_added,
                                           (gpointer)state,
                                           NULL);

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

    if (state->connection_subscription)
    {
        g_dbus_connection_signal_unsubscribe(state->sys_bus_con,
                                             state->connection_subscription);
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

static Device *
get_unallocated_device(BluetoothState *state)
{
    Device *device;

    for (gsize device_i = 0; device_i < NB_DEVICE; device_i++)
    {
        device = &state->devices[device_i];

        if (!device->allocated)
        {
            return device;
        }
    }

    return NULL;
}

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

static Device *
extract_device_information(BluetoothState *state,
                           const gchar    *object_path,
                           GVariant       *ifaces_and_props,
                           gint           *error)
{
    Device   *device;      // Device to populate with Bluez data
    GVariant *props;       // Properties of the object
    gboolean  prop_exists; // Used to check if the properties are present in the
                           // object
    gboolean  paired;      // "org.bluez.Device1.Paired" property
    const gchar *name;     // "org.bluez.Device1.Name" property

    // Look for properties of objects with the Bluez Device1 interface
    // This gets a list of properties which are String -> Variant
    props = g_variant_lookup_value(ifaces_and_props,
                                   "org.bluez.Device1",
                                   G_VARIANT_TYPE("a{sv}"));

    // If the object doesn't have the Device1 interface, skip it
    if (!props)
    {
        if (error)
        {
            *error = 2;
        }
        return NULL;
    }

    /* From this point, we know we are dealing with an "org.bluez.Device1"
     * interface */

    device = get_unallocated_device(state);

    if (!device)
    {
        g_warning("Maximum number of Bluetooth devices reached");
        if (error)
        {
            *error = 1;
        }
        goto test_out;
    }

    paired      = FALSE;
    prop_exists = g_variant_lookup(props, "Paired", "b", &paired);

    if (paired)
    {
        device->allocated = 1;
        device->paired    = paired;

        prop_exists =
            g_variant_lookup(props, "Connected", "b", &device->connected);

        prop_exists = g_variant_lookup(props, "Alias", "&s", &name);

        if (prop_exists)
        {
            device->name = g_strdup(name);
        }

        device->object_path = g_strdup(object_path);
    }
    else
    {
        // Device added but not paired somehow, maybe we'll do something else
        // idk
        device = NULL;
        if (error)
        {
            *error = 2;
        }
    }

test_out:
    g_variant_unref(props);

    return device;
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
        Device *device;
        gint    error;

        device = extract_device_information(state,
                                            object_path,
                                            ifaces_and_props,
                                            &error);

        g_variant_unref(ifaces_and_props);
        ifaces_and_props = NULL;

        if (!device && error == 1)
        {
            break;
        }
    }

    g_variant_unref(objects);
}
