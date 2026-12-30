#include "tnt-application.h"

#include "tnt-window.h"

struct _TntApplication {
  AdwApplication parent_instance;
};

G_DEFINE_FINAL_TYPE(TntApplication, tnt_application, ADW_TYPE_APPLICATION)

static void
show_about(GSimpleAction *action,
           GVariant      *parameter,
           gpointer       user_data)
{
  TntApplication *self = TNT_APPLICATION(user_data);
  GtkWindow *window = gtk_application_get_active_window(GTK_APPLICATION(self));
  const char *developers[] = {
    "TNT contributors",
    NULL,
  };

  (void) action;
  (void) parameter;

  adw_show_about_dialog(
      GTK_WIDGET(window),
      "application-name", "TNT GUI",
      "application-icon", "de.do2bbc.TntGui",
      "developer-name", "TNT contributors",
      "version", PACKAGE_VERSION,
      "website", "https://github.com/do2bbc/tnt-gui",
      "issue-url", "https://github.com/do2bbc/tnt-gui/issues",
      "license-type", GTK_LICENSE_GPL_2_0,
      "developers", developers,
      NULL);
}

static const GActionEntry application_actions[] = {
  {"about", show_about, NULL, NULL, NULL, {0, 0, 0}},
};

static void
tnt_application_activate(GApplication *application)
{
  GtkWindow *window;

  window = gtk_application_get_active_window(GTK_APPLICATION(application));
  if (window == NULL) {
    window = GTK_WINDOW(tnt_window_new(TNT_APPLICATION(application)));
  }

  gtk_window_present(window);
}

static void
tnt_application_startup(GApplication *application)
{
  G_APPLICATION_CLASS(tnt_application_parent_class)->startup(application);

  g_action_map_add_action_entries(G_ACTION_MAP(application),
                                  application_actions,
                                  G_N_ELEMENTS(application_actions),
                                  application);
}

static void
tnt_application_class_init(TntApplicationClass *klass)
{
  GApplicationClass *application_class = G_APPLICATION_CLASS(klass);

  application_class->activate = tnt_application_activate;
  application_class->startup = tnt_application_startup;
}

static void
tnt_application_init(TntApplication *self)
{
  (void) self;
}

TntApplication *
tnt_application_new(void)
{
  return g_object_new(TNT_TYPE_APPLICATION,
                      "application-id", "de.do2bbc.TntGui",
                      "flags", G_APPLICATION_DEFAULT_FLAGS,
                      NULL);
}
