#pragma once

#include <adwaita.h>

#define TNT_TYPE_APPLICATION (tnt_application_get_type())
G_DECLARE_FINAL_TYPE(TntApplication, tnt_application, TNT, APPLICATION,
                     AdwApplication)

TntApplication *tnt_application_new(void);
