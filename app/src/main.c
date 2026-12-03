#include <bluetooth.h>
#include <bridge.h>
#include <glib-object.h>
#include <glib.h>
#include <gtk/gtk.h>
#include <resources_utils.h>
#include <webkit/webkit.h>

typedef struct
{
    BluetoothState bluetooth_state;
    WebKitWebView *web_view;
} AppState;

static void
default_device_changed(gboolean      disconnected,
                       const Device *device,
                       gpointer      user_data)
{
    AppState *state;
    gchar    *json;

    state = (AppState *)user_data;

    g_print("default device changed!\n");

    if (disconnected)
    {
        // Signal front of disconnection
        json = g_strdup_printf("{\"event\":\"connection_status\", "
                               "\"payload\":{\"status\":\"disconnected\","
                               "\"device\":{\"name\":\"%s\"}}}",
                               device->name);
    }
    else
    {
        // Signal front of connection
        json = g_strdup_printf("{\"event\":\"connection_status\", "
                               "\"payload\":{\"status\":\"connected\","
                               "\"device\":{\"name\":\"%s\"}}}",
                               device->name);
    }

    bridge_send(state->web_view, json);

    g_free(json);
}

static void
javascript_ready_cb(gpointer user_data)
{
    AppState *state;
    Device   *connected_device;
    gchar    *json;

    state = (AppState *)user_data;

    bluetooth_on_default_device_change(&state->bluetooth_state,
                                       default_device_changed,
                                       (gpointer)state);

    connected_device = get_first_connected_device(&state->bluetooth_state);

    if (connected_device)
    {
        set_default_device(&state->bluetooth_state, connected_device);

        // Signal front of connection status
        json = g_strdup_printf("{\"event\":\"connection_status\", "
                               "\"payload\":{\"status\":\"connected\","
                               "\"device\":{\"name\":\"%s\"}}}",
                               connected_device->name);

        bridge_send(state->web_view, json);

        g_free(json);
    }
}

static gboolean
periodic_javascript_invocation(gpointer user_data)
{
    const gchar message_detail[] = "{\"event\": \"alert\"}";

    bridge_send(WEBKIT_WEB_VIEW(user_data), message_detail);

    return G_SOURCE_CONTINUE;
}

static void
activate(GtkApplication *app, gpointer user_data)
{
    AppState              *state;
    GtkWindow             *window;
    WebKitWebContext      *context;
    WebKitSecurityManager *security;
    WebKitSettings        *settings;

    state = (AppState *)user_data;

    window          = GTK_WINDOW(gtk_application_window_new(app));
    settings        = webkit_settings_new();
    context         = webkit_web_context_new();
    security        = webkit_web_context_get_security_manager(context);
    state->web_view = WEBKIT_WEB_VIEW(
        g_object_new(WEBKIT_TYPE_WEB_VIEW, "web-context", context, NULL)
    );

    gtk_window_set_title(window, "Ma Bébé Audio");
    gtk_window_set_default_size(window, 1280, 720);

    bridge_init(state->web_view, javascript_ready_cb, (gpointer)state);
    bluetooth_init(&state->bluetooth_state);

    g_timeout_add(2500,
                  periodic_javascript_invocation,
                  (gpointer)state->web_view);

#if defined(DEBUG)
    webkit_settings_set_enable_developer_extras(settings, TRUE);

    webkit_web_view_set_settings(state->web_view, settings);

    // Use Vite debug server in debug config
    webkit_web_view_load_uri(state->web_view, "http://localhost:5173");
#else
    webkit_web_context_register_uri_scheme(context,
                                           "app",
                                           uri_scheme_request_cb,
                                           NULL,
                                           NULL);

    webkit_security_manager_register_uri_scheme_as_secure(security, "app");

    webkit_security_manager_register_uri_scheme_as_cors_enabled(security,
                                                                "app");

    webkit_web_view_load_uri(state->web_view, "app://localhost/index.html");
#endif

    gtk_window_set_child(window, GTK_WIDGET(state->web_view));

    gtk_window_present(window);

    g_object_unref(context);
    g_object_unref(settings);
}

int
main(int argc, char **argv)
{
    GtkApplication *app;
    AppState        state = { 0 };
    int             status;

    app = gtk_application_new("com.mabebe.audio", G_APPLICATION_DEFAULT_FLAGS);

    g_signal_connect(app, "activate", G_CALLBACK(activate), (gpointer)&state);

    status = g_application_run(G_APPLICATION(app), argc, argv);

    bluetooth_deinit(&state.bluetooth_state);

    g_object_unref(app);

    return status;
}
