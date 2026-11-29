#ifndef MABEBE_BRIDGE_H
#define MABEBE_BRIDGE_H

#include <glib.h>
#include <webkit/webkit.h>

typedef void (*JavaScriptReadyCallback)(gpointer);

void bridge_init(WebKitWebView          *web_view,
                 JavaScriptReadyCallback callback,
                 gpointer                callback_args);

void bridge_send(WebKitWebView *web_view, const gchar *json);

#endif
