#include "tnt-client.h"

#include <string.h>

struct _TntClient {
  GObject parent_instance;

  GSocketConnection *connection;
  GSocketClient *socket_client;
  GDataInputStream *input;
  GOutputStream *output;
  GCancellable *cancellable;
  guint request_id;
  gboolean connected;
};

enum {
  SIGNAL_SNAPSHOT,
  SIGNAL_CHANNEL,
  SIGNAL_STATUS,
  SIGNAL_LAYOUT,
  SIGNAL_DATA,
  SIGNAL_INPUT,
  SIGNAL_MONITOR,
  SIGNAL_CONNECTION_ERROR,
  SIGNAL_CONNECTED,
  SIGNAL_DISCONNECTED,
  N_SIGNALS,
};

static guint signals[N_SIGNALS];

G_DEFINE_FINAL_TYPE(TntClient, tnt_client, G_TYPE_OBJECT)

static void
read_messages(TntClient *self);
static JsonObject *channel_request(const char *type, int channel);

static void
emit_error(TntClient *self, const char *format, ...)
{
  va_list arguments;
  g_autofree char *message = NULL;

  va_start(arguments, format);
  message = g_strdup_vprintf(format, arguments);
  va_end(arguments);
  g_signal_emit(self, signals[SIGNAL_CONNECTION_ERROR], 0, message);
}

static void
close_connection(TntClient *self, gboolean notify)
{
  gboolean was_connected = self->connected;

  self->connected = FALSE;
  g_clear_object(&self->input);
  g_clear_object(&self->output);
  if (self->connection != NULL)
    g_io_stream_close(G_IO_STREAM(self->connection), self->cancellable, NULL);
  g_clear_object(&self->connection);
  if (notify && was_connected)
    g_signal_emit(self, signals[SIGNAL_DISCONNECTED], 0);
}

static void
write_message(TntClient *self, JsonObject *object)
{
  g_autoptr(JsonNode) root = NULL;
  g_autofree char *json = NULL;
  g_autofree char *line = NULL;
  g_autoptr(GError) error = NULL;
  gsize written = 0;

  if (!self->connected || self->output == NULL)
    return;

  json_object_set_int_member(object, "id", ++self->request_id);
  root = json_node_init_object(json_node_alloc(), json_object_ref(object));
  json = json_to_string(root, FALSE);
  line = g_strconcat(json, "\n", NULL);
  if (!g_output_stream_write_all(self->output, line, strlen(line), &written,
                                 self->cancellable, &error)) {
    emit_error(self, "Could not send request: %s", error->message);
    close_connection(self, TRUE);
  }
}

static void
handle_message(TntClient *self, const char *line)
{
  g_autoptr(JsonParser) parser = json_parser_new();
  g_autoptr(GError) error = NULL;
  JsonObject *object;
  const char *type;

  if (!json_parser_load_from_data(parser, line, -1, &error)) {
    emit_error(self, "Invalid response from TNT: %s", error->message);
    return;
  }

  object = json_node_get_object(json_parser_get_root(parser));
  if (!json_object_has_member(object, "type")) {
    emit_error(self, "TNT response has no message type");
    return;
  }

  type = json_object_get_string_member(object, "type");
  if (g_str_equal(type, "snapshot")) {
    g_signal_emit(self, signals[SIGNAL_SNAPSHOT], 0, object);
  }
  else if (g_str_equal(type, "channel")) {
    g_signal_emit(self, signals[SIGNAL_CHANNEL], 0,
                  json_object_get_object_member(object, "channel"));
  }
  else if (g_str_equal(type, "status")) {
    g_signal_emit(self, signals[SIGNAL_STATUS], 0,
                  json_object_get_string_member(object, "kind"),
                  json_object_get_int_member(object, "channel"),
                  json_object_get_string_member(object, "data"),
                  json_object_get_int_member(object, "attribute"));
  }
  else if (g_str_equal(type, "layout")) {
    g_signal_emit(self, signals[SIGNAL_LAYOUT], 0, object);
  }
  else if (g_str_equal(type, "data")) {
    const char *role = json_object_has_member(object, "role")
                           ? json_object_get_string_member(object, "role")
                           : "received";
    g_signal_emit(self, signals[SIGNAL_DATA], 0,
                  json_object_get_int_member(object, "channel"),
                  json_object_get_string_member(object, "data"),
                  role);
  }
  else if (g_str_equal(type, "input")) {
    g_signal_emit(self, signals[SIGNAL_INPUT], 0,
                  json_object_get_int_member(object, "channel"),
                  json_object_get_string_member(object, "data"));
  }
  else if (g_str_equal(type, "monitor")) {
    const char *role = json_object_has_member(object, "role")
                           ? json_object_get_string_member(object, "role")
                           : "payload";
    const char *backend = json_object_has_member(object, "backend")
                              ? json_object_get_string_member(object, "backend")
                              : "";
    g_signal_emit(self, signals[SIGNAL_MONITOR], 0,
                  json_object_get_string_member(object, "data"), role, backend);
  }
  else if (g_str_equal(type, "error")) {
    emit_error(self, "TNT: %s",
               json_object_get_string_member(object, "message"));
  }
}

static void
read_line_ready(GObject *source, GAsyncResult *result, gpointer user_data)
{
  g_autoptr(TntClient) self_ref = TNT_CLIENT(user_data);
  TntClient *self = self_ref;
  g_autoptr(GError) error = NULL;
  char *line = NULL;
  gsize length = 0;

  line = g_data_input_stream_read_line_finish(G_DATA_INPUT_STREAM(source),
                                              result, &length, &error);
  if (line == NULL) {
    if (error != NULL && !g_error_matches(error, G_IO_ERROR, G_IO_ERROR_CLOSED) &&
        !g_error_matches(error, G_IO_ERROR, G_IO_ERROR_CANCELLED)) {
      emit_error(self, "TNT connection failed: %s", error->message);
    }
    close_connection(self, TRUE);
    return;
  }

  handle_message(self, line);
  g_free(line);
  read_messages(self);
}

static void
read_messages(TntClient *self)
{
  g_data_input_stream_read_line_async(self->input, G_PRIORITY_DEFAULT,
                                      self->cancellable, read_line_ready,
                                      g_object_ref(self));
}

static void
connect_ready(GObject *source, GAsyncResult *result, gpointer user_data)
{
  g_autoptr(TntClient) self_ref = TNT_CLIENT(user_data);
  TntClient *self = self_ref;
  GSocketConnection *connection;
  g_autoptr(GError) error = NULL;
  const char handshake[] = "TNTGUI 1\n";
  gsize written = 0;

  connection = g_socket_client_connect_finish(G_SOCKET_CLIENT(source), result,
                                              &error);
  if (connection == NULL) {
    emit_error(self, "Could not connect to TNT: %s", error->message);
    return;
  }

  self->connection = connection;
  self->output = g_object_ref(g_io_stream_get_output_stream(
      G_IO_STREAM(connection)));
  self->input = g_data_input_stream_new(
      g_io_stream_get_input_stream(G_IO_STREAM(connection)));
  self->connected = TRUE;

  if (!g_output_stream_write_all(self->output, handshake, sizeof(handshake) - 1,
                                 &written, self->cancellable, &error)) {
    emit_error(self, "Could not initialize TNT connection: %s", error->message);
    close_connection(self, TRUE);
    return;
  }

  g_signal_emit(self, signals[SIGNAL_CONNECTED], 0);
  read_messages(self);
}

static GSocketConnectable *
socket_connectable(const char *address, GError **error)
{
  g_autofree char *copy = NULL;
  char *separator;
  char *port_text;
  char *port_end;
  guint64 port;

  if (g_str_has_prefix(address, "unix:") || g_str_has_prefix(address, "local:")) {
    const char *path = strchr(address, ':') + 1;

    if (path[0] == '\0') {
      g_set_error(error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT,
                  "A Unix socket path is required");
      return NULL;
    }
    return G_SOCKET_CONNECTABLE(g_unix_socket_address_new(path));
  }

  copy = g_strdup(address);
  separator = strrchr(copy, ':');
  if (separator == NULL) {
    g_set_error(error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT,
                "Use unix:/path or host:port");
    return NULL;
  }
  *separator = '\0';
  port_text = separator + 1;
  port_end = NULL;
  port = g_ascii_strtoull(port_text, &port_end, 10);
  if (copy[0] == '\0' || port == 0 || port > G_MAXUINT16 ||
      port_end == port_text || *port_end != '\0') {
    g_set_error(error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT,
                "Use a host and a port between 1 and 65535");
    return NULL;
  }
  return G_SOCKET_CONNECTABLE(g_network_address_new(copy, port));
}

void
tnt_client_connect(TntClient *self, const char *address)
{
  g_autoptr(GSocketConnectable) connectable = NULL;
  g_autoptr(GError) error = NULL;

  tnt_client_disconnect(self);
  g_clear_object(&self->cancellable);
  g_clear_object(&self->socket_client);
  self->cancellable = g_cancellable_new();
  self->socket_client = g_socket_client_new();
  connectable = socket_connectable(address, &error);
  if (connectable == NULL) {
    emit_error(self, "%s", error->message);
    return;
  }
  g_socket_client_connect_async(self->socket_client, connectable, self->cancellable,
                                connect_ready, g_object_ref(self));
}

void
tnt_client_disconnect(TntClient *self)
{
  if (self->cancellable != NULL)
    g_cancellable_cancel(self->cancellable);
  close_connection(self, TRUE);
  g_clear_object(&self->socket_client);
  g_clear_object(&self->cancellable);
}

gboolean
tnt_client_is_connected(TntClient *self)
{
  return self->connected;
}

void
tnt_client_request_snapshot(TntClient *self)
{
  g_autoptr(JsonObject) object = json_object_new();

  json_object_set_string_member(object, "type", "snapshot");
  write_message(self, object);
}

void
tnt_client_select_channel(TntClient *self, int channel)
{
  g_autoptr(JsonObject) object = channel_request("select", channel);

  write_message(self, object);
}

void
tnt_client_select_mode(TntClient *self, const char *mode)
{
  g_autoptr(JsonObject) object = json_object_new();

  json_object_set_string_member(object, "type", "mode");
  json_object_set_string_member(object, "mode", mode);
  write_message(self, object);
}

void
tnt_client_send_command(TntClient *self, const char *command)
{
  g_autoptr(JsonObject) object = json_object_new();

  json_object_set_string_member(object, "type", "command");
  json_object_set_string_member(object, "data", command);
  write_message(self, object);
}

void
tnt_client_type_input(TntClient *self, int channel, const char *data)
{
  g_autoptr(JsonObject) object = channel_request("input", channel);

  json_object_set_string_member(object, "data", data);
  write_message(self, object);
}

void
tnt_client_switch_backend(TntClient *self)
{
  g_autoptr(JsonObject) object = json_object_new();

  json_object_set_string_member(object, "type", "backend");
  write_message(self, object);
}

static JsonObject *
channel_request(const char *type, int channel)
{
  JsonObject *object = json_object_new();

  json_object_set_string_member(object, "type", type);
  json_object_set_int_member(object, "channel", channel);
  return object;
}

void
tnt_client_connect_channel(TntClient *self, int channel, const char *call)
{
  g_autoptr(JsonObject) object = channel_request("connect", channel);

  json_object_set_string_member(object, "call", call);
  write_message(self, object);
}

void
tnt_client_disconnect_channel(TntClient *self, int channel)
{
  g_autoptr(JsonObject) object = channel_request("disconnect", channel);

  write_message(self, object);
}

void
tnt_client_send_data(TntClient *self, int channel, const char *data)
{
  g_autoptr(JsonObject) object = channel_request("send", channel);

  json_object_set_string_member(object, "data", data);
  write_message(self, object);
}

static void
tnt_client_dispose(GObject *object)
{
  TntClient *self = TNT_CLIENT(object);

  tnt_client_disconnect(self);
  G_OBJECT_CLASS(tnt_client_parent_class)->dispose(object);
}

static void
tnt_client_class_init(TntClientClass *klass)
{
  GObjectClass *object_class = G_OBJECT_CLASS(klass);

  object_class->dispose = tnt_client_dispose;
  signals[SIGNAL_SNAPSHOT] =
      g_signal_new("snapshot", G_TYPE_FROM_CLASS(klass), G_SIGNAL_RUN_LAST, 0,
                   NULL, NULL, NULL, G_TYPE_NONE, 1, JSON_TYPE_OBJECT);
  signals[SIGNAL_CHANNEL] =
      g_signal_new("channel", G_TYPE_FROM_CLASS(klass), G_SIGNAL_RUN_LAST, 0,
                   NULL, NULL, NULL, G_TYPE_NONE, 1, JSON_TYPE_OBJECT);
  signals[SIGNAL_STATUS] =
      g_signal_new("status", G_TYPE_FROM_CLASS(klass), G_SIGNAL_RUN_LAST, 0,
                   NULL, NULL, NULL, G_TYPE_NONE, 4,
                   G_TYPE_STRING, G_TYPE_INT, G_TYPE_STRING, G_TYPE_INT);
  signals[SIGNAL_LAYOUT] =
      g_signal_new("layout", G_TYPE_FROM_CLASS(klass), G_SIGNAL_RUN_LAST, 0,
                   NULL, NULL, NULL, G_TYPE_NONE, 1, JSON_TYPE_OBJECT);
  signals[SIGNAL_DATA] =
      g_signal_new("data", G_TYPE_FROM_CLASS(klass), G_SIGNAL_RUN_LAST, 0,
                   NULL, NULL, NULL, G_TYPE_NONE, 3,
                   G_TYPE_INT, G_TYPE_STRING, G_TYPE_STRING);
  signals[SIGNAL_INPUT] =
      g_signal_new("input", G_TYPE_FROM_CLASS(klass), G_SIGNAL_RUN_LAST, 0,
                   NULL, NULL, NULL, G_TYPE_NONE, 2, G_TYPE_INT, G_TYPE_STRING);
  signals[SIGNAL_MONITOR] =
      g_signal_new("monitor", G_TYPE_FROM_CLASS(klass), G_SIGNAL_RUN_LAST, 0,
                   NULL, NULL, NULL, G_TYPE_NONE, 3,
                   G_TYPE_STRING, G_TYPE_STRING, G_TYPE_STRING);
  signals[SIGNAL_CONNECTION_ERROR] =
      g_signal_new("connection-error", G_TYPE_FROM_CLASS(klass),
                   G_SIGNAL_RUN_LAST, 0, NULL, NULL, NULL, G_TYPE_NONE, 1,
                   G_TYPE_STRING);
  signals[SIGNAL_CONNECTED] =
      g_signal_new("connected", G_TYPE_FROM_CLASS(klass), G_SIGNAL_RUN_LAST,
                   0, NULL, NULL, NULL, G_TYPE_NONE, 0);
  signals[SIGNAL_DISCONNECTED] =
      g_signal_new("disconnected", G_TYPE_FROM_CLASS(klass),
                   G_SIGNAL_RUN_LAST, 0, NULL, NULL, NULL, G_TYPE_NONE, 0);
}

static void
tnt_client_init(TntClient *self)
{
  (void)self;
}

TntClient *
tnt_client_new(void)
{
  return g_object_new(TNT_TYPE_CLIENT, NULL);
}
