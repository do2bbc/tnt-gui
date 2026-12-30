#include "tnt-application.h"

int
main(int argc, char **argv)
{
  g_autoptr(TntApplication) application = NULL;

  application = tnt_application_new();
  return g_application_run(G_APPLICATION(application), argc, argv);
}
