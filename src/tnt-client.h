#pragma once

#include <gio/gio.h>
#include <json-glib/json-glib.h>

#define TNT_TYPE_CLIENT (tnt_client_get_type())
G_DECLARE_FINAL_TYPE(TntClient, tnt_client, TNT, CLIENT, GObject)

TntClient *tnt_client_new(void);
void tnt_client_connect(TntClient *self, const char *address);
void tnt_client_disconnect(TntClient *self);
gboolean tnt_client_is_connected(TntClient *self);
void tnt_client_request_snapshot(TntClient *self);
void tnt_client_select_channel(TntClient *self, int channel);
void tnt_client_select_mode(TntClient *self, const char *mode);
void tnt_client_send_command(TntClient *self, const char *command);
void tnt_client_type_input(TntClient *self, int channel, const char *data);
void tnt_client_switch_backend(TntClient *self);
void tnt_client_connect_channel(TntClient *self, int channel,
                                const char *call);
void tnt_client_disconnect_channel(TntClient *self, int channel);
void tnt_client_send_data(TntClient *self, int channel, const char *data);
