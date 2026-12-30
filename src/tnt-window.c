#include "tnt-window.h"

struct _TntWindow {
  AdwApplicationWindow parent_instance;

  GtkButton *connect_button;
  GtkButton *send_button;
  GtkEntry *message_entry;
  GtkLabel *channel_title;
  GtkLabel *connection_status;
  GtkListBox *channel_list;
  GtkTextView *transcript_view;

  GSimpleAction *disconnect_action;
  int active_channel;
  gboolean connected;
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
  g_simple_action_set_enabled(self->disconnect_action, connected);
}

static void
connect_activated(G_GNUC_UNUSED GSimpleAction *action,
                  G_GNUC_UNUSED GVariant      *parameter,
                  gpointer       user_data)
{
  TntWindow *self = TNT_WINDOW(user_data);
  g_autoptr(AdwDialog) alert = NULL;

  if (self->connected) {
    return;
  }

  alert = adw_alert_dialog_new(
      "Protocol interface is not implemented yet",
      "The native TNT GUI foundation is ready. A versioned TNT IPC protocol "
      "must be added before a real connection can be made; terminal escape "
      "sequences are intentionally not reused.");
  adw_alert_dialog_add_response(ADW_ALERT_DIALOG(alert), "close", "Close");
  adw_alert_dialog_set_default_response(ADW_ALERT_DIALOG(alert), "close");
  adw_dialog_present(alert, GTK_WIDGET(self));
}

static void
disconnect_activated(G_GNUC_UNUSED GSimpleAction *action,
                     G_GNUC_UNUSED GVariant      *parameter,
                     gpointer       user_data)
{
  TntWindow *self = TNT_WINDOW(user_data);

  set_connected(self, FALSE);
  append_transcript(self, "[system] ", "Disconnected");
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

  if (!self->connected || text[0] == '\0') {
    return;
  }

  append_transcript(self, "> ", text);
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

  for (int channel = 0; channel < 10; channel++) {
    g_autofree char *name = g_strdup_printf("Channel %d", channel);
    g_autoptr(GtkWidget) label = gtk_label_new(name);
    GtkListBoxRow *row = GTK_LIST_BOX_ROW(gtk_list_box_row_new());

    gtk_widget_set_margin_start(label, 12);
    gtk_widget_set_margin_end(label, 12);
    gtk_widget_set_margin_top(label, 10);
    gtk_widget_set_margin_bottom(label, 10);
    gtk_label_set_xalign(GTK_LABEL(label), 0.0);
    gtk_list_box_row_set_child(row, g_steal_pointer(&label));
    gtk_list_box_append(self->channel_list, GTK_WIDGET(row));
  }

  g_signal_connect(self->connect_button, "clicked",
                   G_CALLBACK(connect_button_clicked), self);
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
      "TNT GUI foundation started. The native IPC protocol is pending.");
}

TntWindow *
tnt_window_new(TntApplication *application)
{
  return g_object_new(TNT_TYPE_WINDOW,
                      "application", application,
                      NULL);
}
