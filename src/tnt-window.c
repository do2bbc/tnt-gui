#include "tnt-window.h"

#include "tnt-client.h"

struct _TntWindow {
  AdwApplicationWindow parent_instance;

  GtkButton *connect_button;
  GtkButton *channel_action_button;
  GtkButton *send_button;
  GtkEntry *message_entry;
  GtkLabel *channel_title;
  GtkLabel *connection_status;
  GtkListBox *channel_list;
  GtkTextView *transcript_view;

  GSimpleAction *disconnect_action;
  TntClient *client;
  int active_channel;
  gboolean connected;
  gboolean channel_connected;
  char *server_address;
};

G_DEFINE_FINAL_TYPE(TntWindow, tnt_window, ADW_TYPE_APPLICATION_WINDOW)

static void
append_transcript(TntWindow  *self,
                  const char *prefix,
                  const char *text)
{
  GtkTextBuffer *buffer = gtk_text_view_get_buffer(self->transcript_view);
  GtkTextIter end;
  g_autofree char *line = g_strdup_printf("%s%s\n", prefix, text);

  gtk_text_buffer_get_end_iter(buffer, &end);
  gtk_text_buffer_insert(buffer, &end, line, -1);
  gtk_text_view_scroll_to_iter(self->transcript_view, &end, 0.0, TRUE, 1.0, 1.0);
}

static void
set_connected(TntWindow *self, gboolean connected)
{
  self->connected = connected;
  gtk_label_set_label(self->connection_status,
                      connected ? "Connected" : "Disconnected");
  gtk_button_set_label(self->connect_button,
                       connected ? "Disconnect" : "Connect");
  gtk_widget_set_sensitive(GTK_WIDGET(self->message_entry), connected);
  gtk_widget_set_sensitive(GTK_WIDGET(self->send_button), connected);
  gtk_widget_set_sensitive(GTK_WIDGET(self->channel_action_button), connected);
  g_simple_action_set_enabled(self->disconnect_action, connected);
}

static void
update_channel_count(TntWindow *self, guint count)
{
  GtkListBoxRow *selected = NULL;

  while (gtk_list_box_get_row_at_index(self->channel_list, 0) != NULL)
    gtk_list_box_remove(
        self->channel_list,
        GTK_WIDGET(gtk_list_box_get_row_at_index(self->channel_list, 0)));

  for (guint channel = 0; channel < count; channel++) {
    g_autofree char *name = g_strdup_printf("Channel %u", channel);
    GtkLabel *label = GTK_LABEL(gtk_label_new(name));
    GtkListBoxRow *row = GTK_LIST_BOX_ROW(gtk_list_box_row_new());

    gtk_widget_set_margin_start(GTK_WIDGET(label), 12);
    gtk_widget_set_margin_end(GTK_WIDGET(label), 12);
    gtk_widget_set_margin_top(GTK_WIDGET(label), 10);
    gtk_widget_set_margin_bottom(GTK_WIDGET(label), 10);
    gtk_label_set_xalign(label, 0.0);
    gtk_list_box_row_set_child(row, GTK_WIDGET(label));
    gtk_list_box_append(self->channel_list, GTK_WIDGET(row));
    if (channel == (guint)self->active_channel)
      selected = row;
  }
  if (selected != NULL)
    gtk_list_box_select_row(self->channel_list, selected);
}

static void
client_connected(TntClient *client, gpointer user_data)
{
  TntWindow *self = TNT_WINDOW(user_data);

  (void)client;
  set_connected(self, TRUE);
  append_transcript(self, "[system] ", "Connected to TNT");
  tnt_client_request_snapshot(self->client);
}

static void
client_disconnected(TntClient *client, gpointer user_data)
{
  TntWindow *self = TNT_WINDOW(user_data);

  (void)client;
  set_connected(self, FALSE);
  append_transcript(self, "[system] ", "Disconnected");
}

static void
client_error(TntClient *client, const char *message, gpointer user_data)
{
  TntWindow *self = TNT_WINDOW(user_data);

  (void)client;
  append_transcript(self, "[error] ", message);
}

static void
client_snapshot(TntClient *client, JsonObject *snapshot, gpointer user_data)
{
  TntWindow *self = TNT_WINDOW(user_data);
  JsonArray *channels = json_object_get_array_member(snapshot, "channels");

  (void)client;
  update_channel_count(self, json_array_get_length(channels));
  for (guint i = 0; i < json_array_get_length(channels); i++) {
    JsonObject *channel = json_array_get_object_element(channels, i);
    if (json_object_get_int_member(channel, "id") == self->active_channel) {
      const char *call = json_object_get_string_member(channel, "call");
      const char *state = json_object_get_string_member(channel, "state");
      self->channel_connected = g_str_equal(state, "connected");
      gtk_button_set_label(
          self->channel_action_button,
          self->channel_connected ? "Disconnect channel" : "Connect channel");
      gtk_label_set_label(self->connection_status,
                          self->channel_connected ? call : state);
      break;
    }
  }
}

static void
client_channel(TntClient *client, JsonObject *channel, gpointer user_data)
{
  TntWindow *self = TNT_WINDOW(user_data);
  gint64 id = json_object_get_int_member(channel, "id");
  const char *call = json_object_get_string_member(channel, "call");
  const char *state = json_object_get_string_member(channel, "state");

  (void)client;
  if (id == self->active_channel) {
    g_autofree char *status = g_strdup_printf("%s%s%s", state,
                                              call[0] != '\0' ? " - " : "",
                                              call);
    gtk_label_set_label(self->connection_status, status);
    self->channel_connected = g_str_equal(state, "connected");
    gtk_button_set_label(
        self->channel_action_button,
        self->channel_connected ? "Disconnect channel" : "Connect channel");
  }
}

static void
client_data(TntClient  *client,
            int         channel,
            const char *data,
            gpointer    user_data)
{
  TntWindow *self = TNT_WINDOW(user_data);

  (void)client;
  if (channel == self->active_channel)
    append_transcript(self, "", data);
}

static void
connect_dialog_response(GtkButton *button, gpointer user_data)
{
  TntWindow *self = TNT_WINDOW(user_data);
  GtkEntry *address_entry =
      GTK_ENTRY(g_object_get_data(G_OBJECT(button), "address-entry"));
  const char *address = gtk_editable_get_text(GTK_EDITABLE(address_entry));
  GtkWindow *dialog = GTK_WINDOW(gtk_widget_get_root(GTK_WIDGET(button)));

  if (address[0] == '\0')
    return;
  g_free(self->server_address);
  self->server_address = g_strdup(address);
  gtk_window_close(dialog);
  tnt_client_connect(self->client, self->server_address);
}

static void
channel_connect_response(GtkButton *button, gpointer user_data)
{
  TntWindow *self = TNT_WINDOW(user_data);
  GtkEntry *call_entry =
      GTK_ENTRY(g_object_get_data(G_OBJECT(button), "call-entry"));
  const char *call = gtk_editable_get_text(GTK_EDITABLE(call_entry));

  if (call[0] == '\0')
    return;
  gtk_window_close(GTK_WINDOW(gtk_widget_get_root(GTK_WIDGET(button))));
  tnt_client_connect_channel(self->client, self->active_channel, call);
}

static void
channel_action_clicked(GtkButton *button, gpointer user_data)
{
  TntWindow *self = TNT_WINDOW(user_data);
  GtkWidget *dialog;
  GtkWidget *toolbar;
  GtkWidget *header;
  GtkWidget *content;
  GtkWidget *entry;
  GtkWidget *connect;

  (void)button;
  if (self->channel_connected) {
    tnt_client_disconnect_channel(self->client, self->active_channel);
    return;
  }

  dialog = gtk_window_new();
  toolbar = adw_toolbar_view_new();
  header = adw_header_bar_new();
  content = gtk_box_new(GTK_ORIENTATION_VERTICAL, 18);
  entry = gtk_entry_new();
  connect = gtk_button_new_with_label("Start connection");
  gtk_window_set_title(GTK_WINDOW(dialog), "Connect channel");
  gtk_window_set_transient_for(GTK_WINDOW(dialog), GTK_WINDOW(self));
  gtk_window_set_modal(GTK_WINDOW(dialog), TRUE);
  gtk_window_set_default_size(GTK_WINDOW(dialog), 420, 190);
  gtk_entry_set_placeholder_text(GTK_ENTRY(entry), "Remote callsign");
  gtk_widget_add_css_class(connect, "suggested-action");
  gtk_widget_set_halign(connect, GTK_ALIGN_END);
  gtk_widget_set_margin_start(content, 24);
  gtk_widget_set_margin_end(content, 24);
  gtk_widget_set_margin_top(content, 24);
  gtk_widget_set_margin_bottom(content, 24);
  gtk_box_append(GTK_BOX(content),
                 gtk_label_new("Enter a callsign or routed destination."));
  gtk_box_append(GTK_BOX(content), entry);
  gtk_box_append(GTK_BOX(content), connect);
  adw_toolbar_view_add_top_bar(ADW_TOOLBAR_VIEW(toolbar), header);
  adw_toolbar_view_set_content(ADW_TOOLBAR_VIEW(toolbar), content);
  gtk_window_set_child(GTK_WINDOW(dialog), toolbar);
  g_object_set_data(G_OBJECT(connect), "call-entry", entry);
  g_signal_connect(connect, "clicked",
                   G_CALLBACK(channel_connect_response), self);
  g_signal_connect_swapped(entry, "activate",
                           G_CALLBACK(gtk_widget_activate), connect);
  gtk_window_present(GTK_WINDOW(dialog));
}

static void
connect_activated(G_GNUC_UNUSED GSimpleAction *action,
                  G_GNUC_UNUSED GVariant      *parameter,
                  gpointer       user_data)
{
  TntWindow *self = TNT_WINDOW(user_data);
  GtkWidget *dialog = gtk_window_new();
  GtkWidget *toolbar = adw_toolbar_view_new();
  GtkWidget *header = adw_header_bar_new();
  GtkWidget *content = gtk_box_new(GTK_ORIENTATION_VERTICAL, 18);
  GtkWidget *title = gtk_label_new("Connect to TNT");
  GtkWidget *address_entry = gtk_entry_new();
  GtkWidget *connect = gtk_button_new_with_label("Connect");

  if (self->connected) {
    return;
  }

  gtk_window_set_title(GTK_WINDOW(dialog), "Connect to TNT");
  gtk_window_set_transient_for(GTK_WINDOW(dialog), GTK_WINDOW(self));
  gtk_window_set_modal(GTK_WINDOW(dialog), TRUE);
  gtk_window_set_default_size(GTK_WINDOW(dialog), 440, 220);
  gtk_label_set_wrap(GTK_LABEL(title), TRUE);
  gtk_widget_add_css_class(title, "title-2");
  gtk_entry_set_placeholder_text(GTK_ENTRY(address_entry),
                                 "unix:/path/to/tntsock or host:5002");
  gtk_editable_set_text(
      GTK_EDITABLE(address_entry),
      self->server_address != NULL ? self->server_address : "unix:tntsock");
  gtk_widget_add_css_class(connect, "suggested-action");
  gtk_widget_set_halign(connect, GTK_ALIGN_END);
  gtk_widget_set_margin_start(content, 24);
  gtk_widget_set_margin_end(content, 24);
  gtk_widget_set_margin_top(content, 24);
  gtk_widget_set_margin_bottom(content, 24);
  gtk_box_append(GTK_BOX(content), title);
  gtk_box_append(GTK_BOX(content), address_entry);
  gtk_box_append(GTK_BOX(content), connect);
  adw_toolbar_view_add_top_bar(ADW_TOOLBAR_VIEW(toolbar), header);
  adw_toolbar_view_set_content(ADW_TOOLBAR_VIEW(toolbar), content);
  gtk_window_set_child(GTK_WINDOW(dialog), toolbar);
  g_object_set_data(G_OBJECT(connect), "address-entry", address_entry);
  g_signal_connect(connect, "clicked",
                   G_CALLBACK(connect_dialog_response), self);
  g_signal_connect_swapped(address_entry, "activate",
                           G_CALLBACK(gtk_widget_activate), connect);
  gtk_window_present(GTK_WINDOW(dialog));
}

static void
disconnect_activated(G_GNUC_UNUSED GSimpleAction *action,
                     G_GNUC_UNUSED GVariant      *parameter,
                     gpointer       user_data)
{
  TntWindow *self = TNT_WINDOW(user_data);

  tnt_client_disconnect(self->client);
}

static void
connect_button_clicked(GtkButton *button, gpointer user_data)
{
  TntWindow *self = TNT_WINDOW(user_data);

  if (self->connected) {
    g_action_group_activate_action(G_ACTION_GROUP(self), "disconnect", NULL);
  } else {
    g_action_group_activate_action(G_ACTION_GROUP(self), "connect", NULL);
  }
  (void) button;
}

static void
send_message(TntWindow *self)
{
  const char *text = gtk_editable_get_text(GTK_EDITABLE(self->message_entry));
  g_autofree char *line = NULL;

  if (!self->connected || text[0] == '\0') {
    return;
  }

  append_transcript(self, "> ", text);
  line = g_strconcat(text, "\r", NULL);
  tnt_client_send_data(self->client, self->active_channel, line);
  gtk_editable_set_text(GTK_EDITABLE(self->message_entry), "");
}

static void
send_button_clicked(GtkButton *button, gpointer user_data)
{
  send_message(TNT_WINDOW(user_data));
  (void) button;
}

static void
message_entry_activated(GtkEntry *entry, gpointer user_data)
{
  send_message(TNT_WINDOW(user_data));
  (void) entry;
}

static void
channel_selected(GtkListBox    *box,
                 GtkListBoxRow *row,
                 gpointer       user_data)
{
  TntWindow *self = TNT_WINDOW(user_data);
  g_autofree char *title = NULL;

  if (row == NULL) {
    return;
  }

  self->active_channel = gtk_list_box_row_get_index(row);
  title = g_strdup_printf("Channel %d", self->active_channel);
  gtk_label_set_label(self->channel_title, title);
  (void) box;
}

static const GActionEntry window_actions[] = {
  {"connect", connect_activated, NULL, NULL, NULL, {0, 0, 0}},
  {"disconnect", disconnect_activated, NULL, NULL, NULL, {0, 0, 0}},
};

static void
tnt_window_dispose(GObject *object)
{
  TntWindow *self = TNT_WINDOW(object);

  g_clear_object(&self->client);
  g_clear_pointer(&self->server_address, g_free);
  gtk_widget_dispose_template(GTK_WIDGET(object), TNT_TYPE_WINDOW);
  G_OBJECT_CLASS(tnt_window_parent_class)->dispose(object);
}

static void
tnt_window_class_init(TntWindowClass *klass)
{
  GtkWidgetClass *widget_class = GTK_WIDGET_CLASS(klass);
  GObjectClass *object_class = G_OBJECT_CLASS(klass);

  object_class->dispose = tnt_window_dispose;
  gtk_widget_class_set_template_from_resource(
      widget_class, "/de/do2bbc/TntGui/tnt-window.ui");

  gtk_widget_class_bind_template_child(widget_class, TntWindow,
                                       connect_button);
  gtk_widget_class_bind_template_child(widget_class, TntWindow,
                                       channel_action_button);
  gtk_widget_class_bind_template_child(widget_class, TntWindow, send_button);
  gtk_widget_class_bind_template_child(widget_class, TntWindow,
                                       message_entry);
  gtk_widget_class_bind_template_child(widget_class, TntWindow,
                                       channel_title);
  gtk_widget_class_bind_template_child(widget_class, TntWindow,
                                       connection_status);
  gtk_widget_class_bind_template_child(widget_class, TntWindow,
                                       channel_list);
  gtk_widget_class_bind_template_child(widget_class, TntWindow,
                                       transcript_view);
}

static void
tnt_window_init(TntWindow *self)
{
  gtk_widget_init_template(GTK_WIDGET(self));
  g_action_map_add_action_entries(G_ACTION_MAP(self),
                                  window_actions,
                                  G_N_ELEMENTS(window_actions),
                                  self);

  self->disconnect_action =
      G_SIMPLE_ACTION(g_action_map_lookup_action(G_ACTION_MAP(self),
                                                 "disconnect"));

  self->client = tnt_client_new();
  g_signal_connect(self->client, "connected",
                   G_CALLBACK(client_connected), self);
  g_signal_connect(self->client, "disconnected",
                   G_CALLBACK(client_disconnected), self);
  g_signal_connect(self->client, "connection-error",
                   G_CALLBACK(client_error), self);
  g_signal_connect(self->client, "snapshot",
                   G_CALLBACK(client_snapshot), self);
  g_signal_connect(self->client, "channel",
                   G_CALLBACK(client_channel), self);
  g_signal_connect(self->client, "data",
                   G_CALLBACK(client_data), self);
  update_channel_count(self, 10);

  g_signal_connect(self->connect_button, "clicked",
                   G_CALLBACK(connect_button_clicked), self);
  g_signal_connect(self->channel_action_button, "clicked",
                   G_CALLBACK(channel_action_clicked), self);
  g_signal_connect(self->send_button, "clicked",
                   G_CALLBACK(send_button_clicked), self);
  g_signal_connect(self->message_entry, "activate",
                   G_CALLBACK(message_entry_activated), self);
  g_signal_connect(self->channel_list, "row-selected",
                   G_CALLBACK(channel_selected), self);

  set_connected(self, FALSE);
  gtk_list_box_select_row(
      self->channel_list,
      gtk_list_box_get_row_at_index(self->channel_list, 0));
  append_transcript(
      self, "[system] ",
      "TNT GUI ready. Connect to a TNT daemon to begin.");
}

TntWindow *
tnt_window_new(TntApplication *application)
{
  return g_object_new(TNT_TYPE_WINDOW,
                      "application", application,
                      NULL);
}

void
tnt_window_connect_address(TntWindow *self, const char *address)
{
  g_free(self->server_address);
  self->server_address = g_strdup(address);
  tnt_client_connect(self->client, self->server_address);
}
