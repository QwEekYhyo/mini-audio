#include <bridge.h>
#include <cJSON/cJSON.h>
#include <glib.h>
#include <glibconfig.h>
#include <gtk/gtk.h>
#include <jsc/jsc.h>
#include <webkit/WebKitUserContentManager.h>
#include <webkit/webkit.h>

typedef struct
{
    JavaScriptReadyCallback callback;
    gpointer                callback_args;
} ReadyCallbackData;

static void on_javascript_message(WebKitUserContentManager *manager,
                                  JSCValue                 *message,
                                  gpointer                  user_data)
{
    static gboolean    javascript_ready = FALSE;
    gchar             *json;
    ReadyCallbackData *ready_cb_data;
    cJSON             *parsed;
    cJSON             *command;

    json          = jsc_value_to_json(message, 0);
    ready_cb_data = (ReadyCallbackData *)user_data;

    if (!json)
    {
        g_warning("Could not serialize JavaScript message");
        return;
    }

    // Put this as debug?
    g_print("Received message from JavaScript: %s\n", json);

    parsed = cJSON_Parse(json);
    if (!parsed)
    {
        g_warning("Could not parse JSON from JavaScript message");
        goto out;
    }

    command = cJSON_GetObjectItemCaseSensitive(parsed, "command");

    if (cJSON_IsString(command) && command->valuestring)
    {
        if (!javascript_ready && strcmp(command->valuestring, "ready") == 0)
        {
            javascript_ready = TRUE;
            ready_cb_data->callback(ready_cb_data->callback_args);
        }
    }
    else
    {
        g_warning("\"command\" entry in JSON is not a string");
    }

    cJSON_Delete(parsed);

out:
    g_free(json);
}

void bridge_init(WebKitWebView          *web_view,
                 JavaScriptReadyCallback callback,
                 gpointer                cb_args)
{
    WebKitUserContentManager *manager;
    ReadyCallbackData        *ready_cb_data;

    manager = webkit_web_view_get_user_content_manager(web_view);

    ready_cb_data = g_new(ReadyCallbackData, 1);

    ready_cb_data->callback      = callback;
    ready_cb_data->callback_args = cb_args;

    g_signal_connect_data(manager,
                          "script-message-received::native",
                          G_CALLBACK(on_javascript_message),
                          (gpointer)ready_cb_data,
                          (GClosureNotify)g_free,
                          0);

    webkit_user_content_manager_register_script_message_handler(manager,
                                                                "native",
                                                                NULL);
}

void bridge_send(WebKitWebView *web_view, const gchar *json)
{
    gchar *js_script;

    js_script = g_strdup_printf(
        "window.dispatchEvent(new CustomEvent(\"native-message\","
        "{detail: %s}));",
        json
    );

    webkit_web_view_evaluate_javascript(web_view,
                                        js_script,
                                        -1,
                                        NULL,
                                        NULL,
                                        NULL,
                                        NULL,
                                        NULL);

    g_free(js_script);
}
