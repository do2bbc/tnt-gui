#include "tnt-window.h"

#include "tnt-client.h"

#define TNT_MAX_CHANNELS 256

typedef struct {
  gint start;
  gint end;
} TntSentRange;

struct _TntWindow {
  AdwApplicationWindow parent_instance;

  GtkButton *connect_button;
  GtkButton *command_button;
  GtkButton *monitor_button;
  GtkButton *backend_button;
  GtkBox *channel_bar;
  GtkLabel *connection_status;
  GtkLabel *channel_status;
  GtkLabel *channel_detail_status;
  GtkLabel *history_status;
  GtkLabel *input_mode_label;
  GtkTextView *input_history_view;
  GtkTextView *transcript_view;
  GtkTextView *monitor_view;
  GtkPaned *main_paned;
  GtkScrolledWindow *monitor_scrolled;
  GtkBox *terminal_box;
  GtkBox *status_box;
  AdwHeaderBar *header_bar;
  GtkTextMark *draft_mark;
  int input_length;

  GSimpleAction *disconnect_action;
  TntClient *client;
  GString *input_history[TNT_MAX_CHANNELS];
  GString *output_history[TNT_MAX_CHANNELS];
  GArray *sent_ranges[TNT_MAX_CHANNELS];
  GString *monitor_history;
  char *global_status_line;
  char *channel_status_lines[TNT_MAX_CHANNELS];
  GArray *monitor_payload_ranges;
  char *channel_calls[TNT_MAX_CHANNELS];
  char *channel_mycalls[TNT_MAX_CHANNELS];
  gint64 channel_rx[TNT_MAX_CHANNELS];
  gint64 channel_tx[TNT_MAX_CHANNELS];
  gboolean channel_connected[TNT_MAX_CHANNELS];
  gboolean channel_unread[TNT_MAX_CHANNELS];
  GtkButton *channel_buttons[TNT_MAX_CHANNELS];
  int active_channel;
  guint channel_count;
  gboolean connected;
  gboolean command_mode;
  gboolean channel_entry;
  gboolean monitor_mode;
  int channel_tens;
  guint refresh_source;
  guint refresh_mask;
  guint scroll_attempts;
  int tnt_rows;
  int tnt_input_lines;
  int tnt_output_lines;
  int tnt_monitor_lines;
  char *active_backend;
  char *server_address;
};

G_DEFINE_FINAL_TYPE(TntWindow, tnt_window, ADW_TYPE_APPLICATION_WINDOW)

static void update_channel_count(TntWindow *self, guint count);
static void reset_draft_editor(TntWindow *self);
static void update_main_layout(TntWindow *self);
static void scroll_active_to_bottom(TntWindow *self);
static void scroll_view_to_bottom(GtkTextView *view);

static void render_output(TntWindow *self);
static void update_channel_status(TntWindow *self);

static void
set_view_text(GtkTextView *view, const GString *text)
{
  gtk_text_buffer_set_text(gtk_text_view_get_buffer(view),
                           text != NULL ? text->str : "", -1);
  if (text != NULL) {
    GtkTextIter end;
    GtkTextBuffer *buffer = gtk_text_view_get_buffer(view);

    gtk_text_buffer_get_end_iter(buffer, &end);
    gtk_text_view_scroll_to_iter(view, &end, 0.0, TRUE, 1.0, 1.0);
  }

}

static void
client_status(TntClient  *client,
              const char *kind,
              int         channel,
              const char *data,
              int         attribute,
              gpointer    user_data)
{
  TntWindow *self = TNT_WINDOW(user_data);

  (void)client;
  (void)attribute;
  if (g_str_equal(kind, "global")) {
    g_free(self->global_status_line);
    self->global_status_line = g_strdup(data);
  }
  else if (channel >= 0 && channel < TNT_MAX_CHANNELS) {
    g_free(self->channel_status_lines[channel]);
    self->channel_status_lines[channel] = g_strdup(data);
  }
  update_channel_status(self);
}

static void
render_output(TntWindow *self)
{
  GtkTextBuffer *buffer =
      gtk_text_view_get_buffer(self->transcript_view);
  GtkTextTagTable *tags = gtk_text_buffer_get_tag_table(buffer);
  GtkTextTag *sent_tag = gtk_text_tag_table_lookup(tags, "tnt-sent");
  GtkTextIter end;
  GString *history = self->output_history[self->active_channel];
  GArray *ranges = self->sent_ranges[self->active_channel];

  gtk_text_buffer_set_text(buffer, history != NULL ? history->str : "", -1);
  if (sent_tag == NULL)
    sent_tag = gtk_text_buffer_create_tag(
        buffer, "tnt-sent", "foreground", "#ffff00", NULL);
  if (ranges != NULL) {
    for (guint i = 0; i < ranges->len; i++) {
      TntSentRange range = g_array_index(ranges, TntSentRange, i);
      GtkTextIter start;

      gtk_text_buffer_get_iter_at_offset(buffer, &start, range.start);
      gtk_text_buffer_get_iter_at_offset(buffer, &end, range.end);
      gtk_text_buffer_apply_tag(buffer, sent_tag, &start, &end);
    }

  }
  gtk_text_buffer_get_end_iter(buffer, &end);
  gtk_text_view_scroll_to_iter(self->transcript_view, &end,
                               0.0, TRUE, 1.0, 1.0);
}

static void
render_monitor(TntWindow *self)
{
  GtkTextBuffer *buffer = gtk_text_view_get_buffer(self->monitor_view);
  GtkTextTagTable *tags = gtk_text_buffer_get_tag_table(buffer);
  GtkTextTag *header_tag =
      gtk_text_tag_table_lookup(tags, "tnt-monitor-header");
  GtkTextTag *payload_tag =
      gtk_text_tag_table_lookup(tags, "tnt-monitor-payload");
  GtkTextIter start;
  GtkTextIter end;

  gtk_text_buffer_set_text(buffer, self->monitor_history->str, -1);
  gtk_text_buffer_get_bounds(buffer, &start, &end);
  if (header_tag == NULL)
    header_tag = gtk_text_buffer_create_tag(
        buffer, "tnt-monitor-header", "foreground", "#00ffff", NULL);
  if (payload_tag == NULL)
    payload_tag = gtk_text_buffer_create_tag(
        buffer, "tnt-monitor-payload", "foreground", "#00ff00", NULL);
  gtk_text_buffer_apply_tag(buffer, header_tag, &start, &end);
  for (guint i = 0; i < self->monitor_payload_ranges->len; i++) {
    TntSentRange range =
        g_array_index(self->monitor_payload_ranges, TntSentRange, i);

    gtk_text_buffer_get_iter_at_offset(buffer, &start, range.start);
    gtk_text_buffer_get_iter_at_offset(buffer, &end, range.end);
    gtk_text_buffer_remove_tag(buffer, header_tag, &start, &end);
    gtk_text_buffer_apply_tag(buffer, payload_tag, &start, &end);
  }
  gtk_text_buffer_get_end_iter(buffer, &end);
  gtk_text_view_scroll_to_iter(self->monitor_view, &end,
                               0.0, TRUE, 1.0, 1.0);
}

static void
scroll_active_to_bottom(TntWindow *self)
{
  if (self->monitor_mode)
    scroll_view_to_bottom(self->monitor_view);
  else
    scroll_view_to_bottom(self->transcript_view);
}

static gboolean
scroll_after_layout(gpointer user_data)
{
  g_autoptr(TntWindow) self = TNT_WINDOW(user_data);

  scroll_active_to_bottom(self);
  if (self->scroll_attempts > 1 && --self->scroll_attempts > 0)
    g_timeout_add(25, scroll_after_layout, g_object_ref(self));
  return G_SOURCE_REMOVE;
}

static void
queue_scroll_to_bottom(TntWindow *self)
{
  self->scroll_attempts = 4;
  scroll_active_to_bottom(self);
  g_timeout_add(0, scroll_after_layout, g_object_ref(self));
}

static void
scroll_view_to_top(GtkTextView *view)
{
  GtkTextBuffer *buffer = gtk_text_view_get_buffer(view);
  GtkTextIter start;

  gtk_text_buffer_get_start_iter(buffer, &start);
  gtk_text_view_scroll_to_iter(view, &start, 0.0, TRUE, 0.0, 0.0);
}

static void
scroll_view_to_bottom(GtkTextView *view)
{
  GtkWidget *parent = gtk_widget_get_parent(GTK_WIDGET(view));
  GtkAdjustment *adjustment;

  if (!GTK_IS_SCROLLED_WINDOW(parent))
    return;
  adjustment = gtk_scrolled_window_get_vadjustment(
      GTK_SCROLLED_WINDOW(parent));
  gtk_adjustment_set_value(
      adjustment,
      gtk_adjustment_get_upper(adjustment) -
      gtk_adjustment_get_page_size(adjustment));
}

static void
scroll_view_page(GtkTextView *view, gboolean up)
{
  GtkAdjustment *adjustment =
      gtk_scrolled_window_get_vadjustment(
          GTK_SCROLLED_WINDOW(gtk_widget_get_parent(GTK_WIDGET(view))));
  double page = gtk_adjustment_get_page_size(adjustment);
  double lower = gtk_adjustment_get_lower(adjustment);
  double upper = gtk_adjustment_get_upper(adjustment) - page;
  double value = gtk_adjustment_get_value(adjustment) + (up ? -page : page);

  gtk_adjustment_set_value(adjustment, CLAMP(value, lower, upper));
}

static void
backend_clicked(GtkButton *button, gpointer user_data)
{
  (void)button;
  tnt_client_switch_backend(TNT_WINDOW(user_data)->client);
}

static void
append_history(TntWindow *self, GString *history, GtkTextView *view,
               const char *text)
{
  g_autofree char *status = NULL;

  (void)view;
  g_string_append(history, text);
  status = g_strdup_printf("BACKSCROLL %u", (guint)strlen(history->str));
  gtk_label_set_text(self->history_status, status);
}

static gboolean
refresh_active_views(gpointer user_data)
{
  TntWindow *self = TNT_WINDOW(user_data);

  self->refresh_source = 0;
  if (self->refresh_mask & 1) {
    set_view_text(self->input_history_view,
                  self->input_history[self->active_channel]);
    reset_draft_editor(self);
  }
  if (self->refresh_mask & 2)
    render_output(self);
  if (self->refresh_mask & 4)
    render_monitor(self);
  self->refresh_mask = 0;
  queue_scroll_to_bottom(self);
  return G_SOURCE_REMOVE;
}

static void
schedule_refresh(TntWindow *self, guint mask)
{
  self->refresh_mask |= mask;
  if (self->refresh_source == 0)
    self->refresh_source =
        g_idle_add(refresh_active_views, self);
}

static void
free_gstring(GString *string)
{
  g_string_free(string, TRUE);
}

static void
reset_draft_editor(TntWindow *self)
{
  GString *history = self->input_history[self->active_channel];
  GtkTextBuffer *buffer =
      gtk_text_view_get_buffer(self->input_history_view);
  GtkTextIter end;

  if (history != NULL && history->len > 0 &&
      history->str[history->len - 1] != '\n') {
    g_string_append_c(history, '\n');
    gtk_text_buffer_set_text(buffer, history->str, -1);
  }
  gtk_text_buffer_get_end_iter(buffer, &end);
  if (self->draft_mark == NULL)
    self->draft_mark = gtk_text_buffer_create_mark(
        buffer, "tnt-draft-start", &end, TRUE);
  else
    gtk_text_buffer_move_mark(buffer, self->draft_mark, &end);
  gtk_text_buffer_place_cursor(buffer, &end);
  gtk_text_view_scroll_to_iter(self->input_history_view, &end, 0.0, TRUE,
                               1.0, 1.0);
}

static void
update_channel_status(TntWindow *self)
{
  const char *call = self->channel_calls[self->active_channel];

  (void)call;
  gtk_widget_set_visible(GTK_WIDGET(self->channel_bar), FALSE);
  gtk_widget_set_visible(GTK_WIDGET(self->backend_button), FALSE);
  gtk_widget_set_visible(GTK_WIDGET(self->channel_status), FALSE);
  gtk_widget_set_visible(GTK_WIDGET(self->history_status), FALSE);
  gtk_label_set_text(
      self->channel_detail_status,
      self->channel_status_lines[self->active_channel] != NULL
          ? self->channel_status_lines[self->active_channel]
          : "");
  gtk_label_set_text(
      self->connection_status,
      self->global_status_line != NULL ? self->global_status_line : "");
  gtk_label_set_text(self->input_mode_label,
                     self->command_mode ? "COMMAND"
                     : (self->channel_connected[self->active_channel]
                            ? "CONNECT"
                            : "DISCONNECTED"));
  for (guint channel = 0; channel < self->channel_count; channel++) {
    GtkButton *button = self->channel_buttons[channel];

    if (button == NULL)
      continue;
    if (channel == (guint)self->active_channel)
      gtk_widget_add_css_class(GTK_WIDGET(button), "suggested-action");
    else
      gtk_widget_remove_css_class(GTK_WIDGET(button), "suggested-action");
    if (self->channel_connected[channel])
      gtk_widget_add_css_class(GTK_WIDGET(button), "tnt-connected");
    else
      gtk_widget_remove_css_class(GTK_WIDGET(button), "tnt-connected");
    if (self->channel_connected[channel] &&
        self->channel_calls[channel] != NULL &&
        self->channel_calls[channel][0] != '\0') {
      g_autofree char *display_call = self->channel_unread[channel]
          ? g_ascii_strup(self->channel_calls[channel], 6)
          : g_ascii_strdown(self->channel_calls[channel], 6);
      g_autofree char *label = g_strdup_printf("%-6.6s", display_call);

      gtk_button_set_label(button, label);
    }
    else {
      g_autofree char *label = g_strdup_printf("%02u:===", channel);

      gtk_button_set_label(button, label);
    }
  }
}

static void
update_main_layout(TntWindow *self)
{
  gtk_widget_set_visible(GTK_WIDGET(self->main_paned), !self->monitor_mode);
  gtk_widget_set_visible(GTK_WIDGET(self->header_bar), FALSE);
  gtk_scrolled_window_set_min_content_height(
      self->monitor_scrolled, self->monitor_mode ? -1 : 150);
  gtk_widget_set_vexpand(GTK_WIDGET(self->monitor_scrolled), self->monitor_mode);
  if (self->monitor_mode) {
    gtk_box_reorder_child_after(self->terminal_box,
                                GTK_WIDGET(self->monitor_scrolled),
                                GTK_WIDGET(self->main_paned));
    gtk_box_reorder_child_after(self->terminal_box,
                                GTK_WIDGET(self->status_box),
                                GTK_WIDGET(self->monitor_scrolled));
  }
  else {
    gtk_box_reorder_child_after(self->terminal_box,
                                GTK_WIDGET(self->status_box),
                                GTK_WIDGET(self->main_paned));
    gtk_box_reorder_child_after(self->terminal_box,
                                GTK_WIDGET(self->monitor_scrolled),
                                GTK_WIDGET(self->status_box));
  }
}

static void
apply_tnt_layout(TntWindow *self, JsonObject *layout)
{
  self->tnt_rows = json_object_get_int_member(layout, "rows");
  self->tnt_input_lines = json_object_get_int_member(layout, "input_lines");
  self->tnt_output_lines = json_object_get_int_member(layout, "output_lines");
  self->tnt_monitor_lines = json_object_get_int_member(layout, "monitor_lines");
}

static void
resize_tnt_layout(TntWindow *self)
{
  int rows = self->tnt_rows;
  int input_lines = self->tnt_input_lines;
  int output_lines = self->tnt_output_lines;
  int monitor_lines = self->tnt_monitor_lines;
  int total_channel_lines = input_lines + 1 + output_lines + 1;
  int allocated = MAX(16, gtk_widget_get_height(GTK_WIDGET(self->terminal_box)));
  int char_height = MAX(1, allocated / MAX(16, rows));

  if (rows <= 0)
    return;
  gtk_paned_set_position(
      self->main_paned,
      (input_lines + 1) * char_height);
  gtk_scrolled_window_set_min_content_height(
      self->monitor_scrolled, monitor_lines * char_height);
  gtk_widget_set_size_request(
      GTK_WIDGET(self->monitor_scrolled), -1,
      monitor_lines * char_height);
  if (total_channel_lines > 0)
    gtk_widget_set_vexpand(GTK_WIDGET(self->main_paned), TRUE);
}

static void
client_layout(TntClient *client, JsonObject *layout, gpointer user_data)
{
  TntWindow *self = TNT_WINDOW(user_data);

  (void)client;
  apply_tnt_layout(self, layout);
  resize_tnt_layout(self);
  g_idle_add_once((GSourceOnceFunc)resize_tnt_layout, self);
}

static void
window_size_allocate(GtkWidget *widget, gpointer user_data)
{
  TntWindow *self = TNT_WINDOW(user_data);

  (void)widget;
  resize_tnt_layout(self);
}

static void
show_channel(TntWindow *self, int channel)
{
  self->active_channel = channel;
  self->command_mode = FALSE;
  self->monitor_mode = FALSE;
  self->channel_entry = FALSE;
  self->channel_tens = 0;
  if (self->input_history[channel] == NULL)
    self->input_history[channel] = g_string_new("");
  if (self->output_history[channel] == NULL)
    self->output_history[channel] = g_string_new("");
  if (self->sent_ranges[channel] == NULL) {
    self->sent_ranges[channel] =
        g_array_new(FALSE, FALSE, sizeof(TntSentRange));
  }
  set_view_text(self->input_history_view, self->input_history[channel]);
  render_output(self);
  update_channel_status(self);
  update_main_layout(self);
  reset_draft_editor(self);
  update_channel_count(self, self->channel_count);
  queue_scroll_to_bottom(self);
  if (self->connected)
    tnt_client_select_channel(self->client, channel);
}

static void
set_connected(TntWindow *self, gboolean connected)
{
  self->connected = connected;
  if (!connected)
    gtk_label_set_text(self->connection_status, "*--*");
  gtk_button_set_label(self->connect_button,
                       connected ? "Disconnect" : "Connect");
  gtk_widget_set_sensitive(GTK_WIDGET(self->input_history_view), connected);
  gtk_widget_set_sensitive(GTK_WIDGET(self->command_button), connected);
  gtk_widget_set_sensitive(GTK_WIDGET(self->monitor_button), connected);
  g_simple_action_set_enabled(self->disconnect_action, connected);
}

static void
channel_button_clicked(GtkButton *button, gpointer user_data)
{
  TntWindow *self = TNT_WINDOW(user_data);
  int channel = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(button), "channel"));

  show_channel(self, channel);
  gtk_widget_grab_focus(GTK_WIDGET(self->input_history_view));
}

static void
clear_channel_buttons(TntWindow *self)
{
  GtkWidget *child;

  while ((child = gtk_widget_get_first_child(GTK_WIDGET(self->channel_bar)))
         != NULL)
    gtk_box_remove(self->channel_bar, child);
  for (int i = 0; i < TNT_MAX_CHANNELS; i++)
    self->channel_buttons[i] = NULL;
}

static void
update_channel_count(TntWindow *self, guint count)
{
  guint first = self->active_channel > 0
                    ? ((guint)(self->active_channel - 1) / 10) * 10 + 1
                    : 1;
  guint last;

  clear_channel_buttons(self);
  self->channel_count = MIN(count, TNT_MAX_CHANNELS);
  last = MIN(first + 9, self->channel_count - 1);
  if (self->channel_count == 0)
    return;
  for (guint channel = first; channel <= last; channel++) {
    g_autofree char *label = g_strdup_printf("%02u", channel);
    g_autofree char *tooltip =
        channel <= 9 ? g_strdup_printf("Channel %u / F%u", channel,
                                       channel == 0 ? 10 : channel)
                     : g_strdup_printf("Channel %u", channel);
    GtkWidget *button = gtk_button_new_with_label(label);

    gtk_widget_add_css_class(button, "tnt-channel");
    gtk_widget_set_tooltip_text(button, tooltip);
    g_object_set_data(G_OBJECT(button), "channel", GINT_TO_POINTER(channel));
    g_signal_connect(button, "clicked",
                     G_CALLBACK(channel_button_clicked), self);
    self->channel_buttons[channel] = GTK_BUTTON(button);
    gtk_box_append(self->channel_bar, button);
  }
  update_channel_status(self);
}

static void
client_connected(TntClient *client, gpointer user_data)
{
  TntWindow *self = TNT_WINDOW(user_data);

  (void)client;
  set_connected(self, TRUE);
  tnt_client_request_snapshot(self->client);
}

static void
client_disconnected(TntClient *client, gpointer user_data)
{
  TntWindow *self = TNT_WINDOW(user_data);

  (void)client;
  set_connected(self, FALSE);
}

static void
client_error(TntClient *client, const char *message, gpointer user_data)
{
  TntWindow *self = TNT_WINDOW(user_data);
  GString *history = self->output_history[self->active_channel];
  g_autofree char *line = g_strdup_printf("*** ERROR: %s\n", message);

  (void)client;
  append_history(self, history, self->transcript_view, line);
}

static void
client_snapshot(TntClient *client, JsonObject *snapshot, gpointer user_data)
{
  TntWindow *self = TNT_WINDOW(user_data);
  JsonArray *channels = json_object_get_array_member(snapshot, "channels");
  gboolean monitor_mode = FALSE;

  (void)client;
  if (json_object_has_member(snapshot, "active_channel"))
    self->active_channel =
        json_object_get_int_member(snapshot, "active_channel");
  if (json_object_has_member(snapshot, "mode"))
    monitor_mode = g_str_equal(
      json_object_get_string_member(snapshot, "mode"), "monitor");
  for (guint i = 0; i < json_array_get_length(channels); i++) {
    JsonObject *channel = json_array_get_object_element(channels, i);
    gint64 id = json_object_get_int_member(channel, "id");

    if (id < 0 || id >= TNT_MAX_CHANNELS)
      continue;
    g_free(self->channel_calls[id]);
    self->channel_calls[id] =
        g_strdup(json_object_get_string_member(channel, "call"));
    g_free(self->channel_mycalls[id]);
    self->channel_mycalls[id] =
        g_strdup(json_object_get_string_member(channel, "mycall"));
    self->channel_rx[id] =
        json_object_get_int_member(channel, "received_frames");
    self->channel_tx[id] =
        json_object_get_int_member(channel, "sent_frames");
    self->channel_connected[id] =
        g_str_equal(json_object_get_string_member(channel, "state"), "connected");
    self->channel_unread[id] =
        json_object_has_member(channel, "unread") &&
        json_object_get_boolean_member(channel, "unread");
  }
  update_channel_count(self, json_array_get_length(channels));
  if (json_object_has_member(snapshot, "input_length"))
    self->input_length =
        json_object_get_int_member(snapshot, "input_length");
  show_channel(self, self->active_channel);
  self->monitor_mode = monitor_mode;
  update_main_layout(self);
  if (json_object_has_member(snapshot, "backend")) {
    const char *backend = json_object_get_string_member(snapshot, "backend");
    gboolean enabled = backend[0] != '\0';

    if (g_strcmp0(self->active_backend, backend) != 0) {
      g_string_truncate(self->monitor_history, 0);
      g_array_set_size(self->monitor_payload_ranges, 0);
      render_monitor(self);
    }
    g_free(self->active_backend);
    self->active_backend = g_strdup(backend);
    gtk_widget_set_visible(GTK_WIDGET(self->backend_button), enabled);
    gtk_button_set_label(self->backend_button,
                         g_str_equal(backend, "CB") ? "[AFU]" : "[CB]");
  }
}

static void
client_channel(TntClient *client, JsonObject *channel, gpointer user_data)
{
  TntWindow *self = TNT_WINDOW(user_data);
  gint64 id = json_object_get_int_member(channel, "id");

  (void)client;
  if (id < 0 || id >= TNT_MAX_CHANNELS)
    return;
  g_free(self->channel_calls[id]);
  self->channel_calls[id] =
      g_strdup(json_object_get_string_member(channel, "call"));
  g_free(self->channel_mycalls[id]);
  self->channel_mycalls[id] =
      g_strdup(json_object_get_string_member(channel, "mycall"));
  self->channel_rx[id] =
      json_object_get_int_member(channel, "received_frames");
  self->channel_tx[id] =
      json_object_get_int_member(channel, "sent_frames");
  self->channel_connected[id] =
      g_str_equal(json_object_get_string_member(channel, "state"), "connected");
  self->channel_unread[id] =
      json_object_has_member(channel, "unread") &&
      json_object_get_boolean_member(channel, "unread");
  update_channel_status(self);
}

static void
client_data(TntClient  *client,
            int         channel,
            const char *data,
            const char *role,
            gpointer    user_data)
{
  TntWindow *self = TNT_WINDOW(user_data);

  (void)client;
  if (channel < 0 || channel >= TNT_MAX_CHANNELS)
    return;
  if (self->output_history[channel] == NULL)
    self->output_history[channel] = g_string_new("");
  if (self->sent_ranges[channel] == NULL)
    self->sent_ranges[channel] =
        g_array_new(FALSE, FALSE, sizeof(TntSentRange));
  if (g_str_equal(role, "sent")) {
    TntSentRange range = {
      g_utf8_strlen(self->output_history[channel]->str, -1),
      0,
    };
    range.end = range.start + g_utf8_strlen(data, -1);
    g_array_append_val(self->sent_ranges[channel], range);
  }
  g_string_append(self->output_history[channel], data);
  if (channel == self->active_channel) {
    append_history(self, self->output_history[channel],
                   self->transcript_view, "");
    schedule_refresh(self, 2);
  }
}

static void
client_input(TntClient  *client,
             int         channel,
             const char *data,
             gpointer    user_data)
{
  TntWindow *self = TNT_WINDOW(user_data);

  (void)client;
  if (channel < 0 || channel >= TNT_MAX_CHANNELS)
    return;
  if (self->input_history[channel] == NULL)
    self->input_history[channel] = g_string_new("");
  g_string_append(self->input_history[channel], data);
  if (channel == self->active_channel) {
    append_history(self, self->input_history[channel],
                   self->input_history_view, "");
    schedule_refresh(self, 1);
  }
}

static void
client_monitor(TntClient  *client,
               const char *data,
               const char *role,
               const char *backend,
               gpointer    user_data)
{
  TntWindow *self = TNT_WINDOW(user_data);
  g_autofree char *line = g_strdup_printf("%s\n", data);

  (void)client;
  if (self->active_backend != NULL && self->active_backend[0] != '\0') {
    if (backend[0] != '\0' &&
        !g_str_equal(backend, self->active_backend))
      return;
  }
  if (g_str_equal(role, "payload")) {
    TntSentRange range = {
      g_utf8_strlen(self->monitor_history->str, -1),
      0,
    };
    range.end = range.start + g_utf8_strlen(line, -1);
    g_array_append_val(self->monitor_payload_ranges, range);
  }
  append_history(self, self->monitor_history, self->monitor_view, line);
  schedule_refresh(self, 4);
}

static void
connect_dialog_response(GtkButton *button, gpointer user_data)
{
  TntWindow *self = TNT_WINDOW(user_data);
  GtkEntry *entry =
      GTK_ENTRY(g_object_get_data(G_OBJECT(button), "address-entry"));
  const char *address = gtk_editable_get_text(GTK_EDITABLE(entry));

  if (address[0] == '\0')
    return;
  gtk_window_close(GTK_WINDOW(gtk_widget_get_root(GTK_WIDGET(button))));
  g_free(self->server_address);
  self->server_address = g_strdup(address);
  tnt_client_connect(self->client, address);
}

static void
connect_activated(G_GNUC_UNUSED GSimpleAction *action,
                  G_GNUC_UNUSED GVariant      *parameter,
                  gpointer       user_data)
{
  TntWindow *self = TNT_WINDOW(user_data);
  GtkWidget *dialog;
  GtkWidget *entry;
  GtkWidget *button;
  GtkWidget *box;

  if (self->connected)
    return;
  dialog = gtk_window_new();
  box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 14);
  entry = gtk_entry_new();
  button = gtk_button_new_with_label("Connect");
  gtk_window_set_title(GTK_WINDOW(dialog), "Connect to TNT");
  gtk_window_set_transient_for(GTK_WINDOW(dialog), GTK_WINDOW(self));
  gtk_window_set_modal(GTK_WINDOW(dialog), TRUE);
  gtk_window_set_default_size(GTK_WINDOW(dialog), 440, 180);
  gtk_entry_set_placeholder_text(GTK_ENTRY(entry),
                                 "unix:/path/to/tntsock or host:5002");
  gtk_editable_set_text(
      GTK_EDITABLE(entry),
      self->server_address != NULL ? self->server_address : "unix:tntsock");
  gtk_widget_set_margin_start(box, 24);
  gtk_widget_set_margin_end(box, 24);
  gtk_widget_set_margin_top(box, 24);
  gtk_widget_set_margin_bottom(box, 24);
  gtk_widget_set_halign(button, GTK_ALIGN_END);
  gtk_widget_add_css_class(button, "suggested-action");
  gtk_box_append(GTK_BOX(box), gtk_label_new("TNT frontend address"));
  gtk_box_append(GTK_BOX(box), entry);
  gtk_box_append(GTK_BOX(box), button);
  gtk_window_set_child(GTK_WINDOW(dialog), box);
  g_object_set_data(G_OBJECT(button), "address-entry", entry);
  g_signal_connect(button, "clicked",
                   G_CALLBACK(connect_dialog_response), self);
  g_signal_connect_swapped(entry, "activate",
                           G_CALLBACK(gtk_widget_activate), button);
  gtk_window_present(GTK_WINDOW(dialog));
}

static void
disconnect_activated(G_GNUC_UNUSED GSimpleAction *action,
                     G_GNUC_UNUSED GVariant      *parameter,
                     gpointer       user_data)
{
  tnt_client_disconnect(TNT_WINDOW(user_data)->client);
}

static void
connect_button_clicked(GtkButton *button, gpointer user_data)
{
  TntWindow *self = TNT_WINDOW(user_data);

  (void)button;
  g_action_group_activate_action(
      G_ACTION_GROUP(self), self->connected ? "disconnect" : "connect", NULL);
}

static void
send_message(TntWindow *self)
{
  GtkTextBuffer *buffer = gtk_text_view_get_buffer(self->input_history_view);
  GtkTextIter cursor;
  GtkTextIter start;
  GtkTextIter end;
  gboolean at_bottom;
  g_autofree char *text = NULL;
  g_autofree char *display = NULL;

  if (!self->connected)
    return;
  gtk_text_buffer_get_iter_at_mark(
      buffer, &cursor,
      gtk_text_buffer_get_insert(buffer));
  start = cursor;
  gtk_text_iter_set_line_offset(&start, 0);
  end = start;
  gtk_text_iter_forward_to_line_end(&end);
  at_bottom = gtk_text_iter_is_end(&end);
  text = gtk_text_buffer_get_text(buffer, &start, &end, FALSE);
  g_strchomp(text);
  if (text[0] == '\0' || (int)strlen(text) >= self->input_length)
    return;
  display = g_strdup_printf("%s\r\n", text);
  if (self->command_mode)
    tnt_client_send_command(self->client, text);
  else
    tnt_client_type_input(self->client, self->active_channel, text);
  if (at_bottom) {
    g_string_append(self->input_history[self->active_channel], display);
    set_view_text(self->input_history_view,
                  self->input_history[self->active_channel]);
  }
  else {
    GtkTextIter next = end;

    if (gtk_text_iter_forward_line(&next))
      gtk_text_buffer_place_cursor(buffer, &next);
    return;
  }
  reset_draft_editor(self);
}

static gboolean
draft_key_pressed(GtkEventControllerKey *controller,
                  guint                  keyval,
                  guint                  keycode,
                  GdkModifierType        state,
                  gpointer               user_data)
{
  (void)controller;
  (void)keycode;
  (void)state;
  if (keyval == GDK_KEY_Return || keyval == GDK_KEY_KP_Enter) {
    send_message(TNT_WINDOW(user_data));
    return TRUE;
  }
  return FALSE;
}

static void
command_clicked(GtkButton *button, gpointer user_data)
{
  TntWindow *self = TNT_WINDOW(user_data);

  (void)button;
  self->command_mode = TRUE;
  self->monitor_mode = FALSE;
  tnt_client_select_mode(self->client, "command");
  update_channel_status(self);
  update_main_layout(self);
  gtk_widget_grab_focus(GTK_WIDGET(self->input_history_view));
}

static void
monitor_clicked(GtkButton *button, gpointer user_data)
{
  TntWindow *self = TNT_WINDOW(user_data);

  (void)button;
  self->command_mode = FALSE;
  self->monitor_mode = TRUE;
  tnt_client_select_mode(self->client, "monitor");
  update_main_layout(self);
  queue_scroll_to_bottom(self);
  gtk_widget_grab_focus(GTK_WIDGET(self->monitor_view));
}

static void
monitor_action(GSimpleAction *action,
               GVariant      *parameter,
               gpointer       user_data)
{
  (void)action;
  (void)parameter;
  monitor_clicked(NULL, TNT_WINDOW(user_data));
}

static gboolean
window_key_pressed(GtkEventControllerKey *controller,
                   guint                  keyval,
                   guint                  keycode,
                   GdkModifierType        state,
                   gpointer               user_data)
{
  TntWindow *self = TNT_WINDOW(user_data);
  int channel = -1;

  (void)controller;
  (void)keycode;
  (void)state;
  if (keyval == GDK_KEY_Page_Up ||
      keyval == GDK_KEY_Page_Down ||
      keyval == GDK_KEY_Home ||
      keyval == GDK_KEY_End) {
    GtkTextView *view = self->monitor_mode
                            ? self->monitor_view
                            : self->transcript_view;

    if (keyval == GDK_KEY_Page_Up)
      scroll_view_page(view, TRUE);
    else if (keyval == GDK_KEY_Page_Down)
      scroll_view_page(view, FALSE);
    else if (keyval == GDK_KEY_Home)
      scroll_view_to_top(view);
    else
      scroll_view_to_bottom(view);
    return TRUE;
  }
  if (self->channel_entry && keyval >= GDK_KEY_0 && keyval <= GDK_KEY_9) {
    int digit = keyval - GDK_KEY_0;

    if (self->channel_tens < 0) {
      self->channel_tens = digit;
      {
        g_autofree char *mode =
            g_strdup_printf("%s*%d?", self->command_mode ? "*Cmd*" : "*C*",
                            digit);
        gtk_label_set_text(self->connection_status, mode);
      }
      return TRUE;
    }
    channel = self->channel_tens * 10 + digit;
    self->channel_entry = FALSE;
  }
  else if (self->channel_entry &&
           (keyval == GDK_KEY_BackSpace || keyval == GDK_KEY_Delete)) {
    self->channel_tens = -1;
    update_channel_status(self);
    return TRUE;
  }
  else if (keyval == GDK_KEY_Tab || keyval == GDK_KEY_ISO_Left_Tab) {
    self->channel_entry = TRUE;
    self->channel_tens = -1;
    update_channel_status(self);
    return TRUE;
  }
  else if (keyval >= GDK_KEY_F1 && keyval <= GDK_KEY_F9)
    channel = keyval - GDK_KEY_F1 + 1;
  else if (keyval == GDK_KEY_F10)
    channel = 0;
  else if (keyval == GDK_KEY_F11)
    monitor_clicked(NULL, self);
  else if (keyval == GDK_KEY_F12)
    command_clicked(NULL, self);
  else
    return FALSE;

  if (channel >= 0 && channel < (int)self->channel_count)
    show_channel(self, channel);
  return TRUE;
}

static const GActionEntry window_actions[] = {
  {"connect", connect_activated, NULL, NULL, NULL, {0, 0, 0}},
  {"disconnect", disconnect_activated, NULL, NULL, NULL, {0, 0, 0}},
  {"monitor", monitor_action, NULL, NULL, NULL, {0, 0, 0}},
};

static void
tnt_window_dispose(GObject *object)
{
  TntWindow *self = TNT_WINDOW(object);

  g_clear_object(&self->client);
  if (self->refresh_source != 0)
    g_source_remove(self->refresh_source);
  g_clear_pointer(&self->server_address, g_free);
  g_clear_pointer(&self->active_backend, g_free);
  g_clear_pointer(&self->global_status_line, g_free);
  g_clear_pointer(&self->monitor_history, free_gstring);
  g_clear_pointer(&self->monitor_payload_ranges, g_array_unref);
  for (int i = 0; i < TNT_MAX_CHANNELS; i++) {
    g_clear_pointer(&self->input_history[i], free_gstring);
    g_clear_pointer(&self->output_history[i], free_gstring);
    g_clear_pointer(&self->sent_ranges[i], g_array_unref);
    g_clear_pointer(&self->channel_calls[i], g_free);
    g_clear_pointer(&self->channel_mycalls[i], g_free);
    g_clear_pointer(&self->channel_status_lines[i], g_free);
  }
  gtk_widget_dispose_template(GTK_WIDGET(object), TNT_TYPE_WINDOW);
  G_OBJECT_CLASS(tnt_window_parent_class)->dispose(object);
}

static void
tnt_window_class_init(TntWindowClass *klass)
{
  GtkWidgetClass *widget_class = GTK_WIDGET_CLASS(klass);

  G_OBJECT_CLASS(klass)->dispose = tnt_window_dispose;
  gtk_widget_class_set_template_from_resource(
      widget_class, "/de/do2bbc/TntGui/tnt-window.ui");
  gtk_widget_class_bind_template_child(widget_class, TntWindow, connect_button);
  gtk_widget_class_bind_template_child(widget_class, TntWindow, command_button);
  gtk_widget_class_bind_template_child(widget_class, TntWindow, monitor_button);
  gtk_widget_class_bind_template_child(widget_class, TntWindow, backend_button);
  gtk_widget_class_bind_template_child(widget_class, TntWindow, channel_bar);
  gtk_widget_class_bind_template_child(widget_class, TntWindow,
                                       connection_status);
  gtk_widget_class_bind_template_child(widget_class, TntWindow, channel_status);
  gtk_widget_class_bind_template_child(widget_class, TntWindow,
                                       channel_detail_status);
  gtk_widget_class_bind_template_child(widget_class, TntWindow, history_status);
  gtk_widget_class_bind_template_child(widget_class, TntWindow,
                                       input_mode_label);
  gtk_widget_class_bind_template_child(widget_class, TntWindow,
                                       input_history_view);
  gtk_widget_class_bind_template_child(widget_class, TntWindow,
                                       transcript_view);
  gtk_widget_class_bind_template_child(widget_class, TntWindow, monitor_view);
  gtk_widget_class_bind_template_child(widget_class, TntWindow, main_paned);
  gtk_widget_class_bind_template_child(widget_class, TntWindow,
                                       monitor_scrolled);
  gtk_widget_class_bind_template_child(widget_class, TntWindow, terminal_box);
  gtk_widget_class_bind_template_child(widget_class, TntWindow, status_box);
  gtk_widget_class_bind_template_child(widget_class, TntWindow, header_bar);
  gtk_widget_class_add_binding_action(
      widget_class, GDK_KEY_F11, 0, "win.monitor", NULL);
}

static void
tnt_window_init(TntWindow *self)
{
  g_autoptr(GtkCssProvider) provider = gtk_css_provider_new();

  gtk_widget_init_template(GTK_WIDGET(self));
  gtk_css_provider_load_from_resource(provider,
                                      "/de/do2bbc/TntGui/style.css");
  gtk_style_context_add_provider_for_display(
      gdk_display_get_default(), GTK_STYLE_PROVIDER(provider),
      GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
  g_action_map_add_action_entries(G_ACTION_MAP(self), window_actions,
                                  G_N_ELEMENTS(window_actions), self);
  self->disconnect_action =
      G_SIMPLE_ACTION(g_action_map_lookup_action(G_ACTION_MAP(self),
                                                 "disconnect"));
  self->monitor_history = g_string_new("");
  self->monitor_payload_ranges =
      g_array_new(FALSE, FALSE, sizeof(TntSentRange));
  for (int channel = 0; channel < TNT_MAX_CHANNELS; channel++) {
    self->input_history[channel] = g_string_new("");
    self->output_history[channel] = g_string_new("");
  }
  self->active_channel = 1;
  self->input_length = 80;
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
  g_signal_connect(self->client, "status",
                   G_CALLBACK(client_status), self);
  g_signal_connect(self->client, "layout",
                   G_CALLBACK(client_layout), self);
  g_signal_connect(self, "map",
                   G_CALLBACK(window_size_allocate), self);
  g_signal_connect(self, "notify::height",
                   G_CALLBACK(window_size_allocate), self);
  g_signal_connect(self->client, "data",
                   G_CALLBACK(client_data), self);
  g_signal_connect(self->client, "input",
                   G_CALLBACK(client_input), self);
  g_signal_connect(self->client, "monitor",
                   G_CALLBACK(client_monitor), self);

  g_signal_connect(self->connect_button, "clicked",
                   G_CALLBACK(connect_button_clicked), self);
  g_signal_connect(self->command_button, "clicked",
                   G_CALLBACK(command_clicked), self);
  g_signal_connect(self->monitor_button, "clicked",
                   G_CALLBACK(monitor_clicked), self);
  g_signal_connect(self->backend_button, "clicked",
                   G_CALLBACK(backend_clicked), self);
  GtkEventController *draft_controller = gtk_event_controller_key_new();
  g_signal_connect(draft_controller, "key-pressed",
                   G_CALLBACK(draft_key_pressed), self);
  gtk_widget_add_controller(GTK_WIDGET(self->input_history_view),
                            draft_controller);
  GtkEventController *key_controller = gtk_event_controller_key_new();
  gtk_event_controller_set_propagation_phase(key_controller,
                                             GTK_PHASE_CAPTURE);
  g_signal_connect(key_controller, "key-pressed",
                   G_CALLBACK(window_key_pressed), self);
  gtk_widget_add_controller(GTK_WIDGET(self), key_controller);

  update_channel_count(self, 10);
  set_connected(self, FALSE);
  update_main_layout(self);
}

TntWindow *
tnt_window_new(TntApplication *application)
{
  return g_object_new(TNT_TYPE_WINDOW, "application", application, NULL);
}

void
tnt_window_connect_address(TntWindow *self, const char *address)
{
  g_free(self->server_address);
  self->server_address = g_strdup(address);
  tnt_client_connect(self->client, address);
}
