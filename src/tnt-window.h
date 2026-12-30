#pragma once

#include <adwaita.h>

#include "tnt-application.h"

#define TNT_TYPE_WINDOW (tnt_window_get_type())
G_DECLARE_FINAL_TYPE(TntWindow, tnt_window, TNT, WINDOW, AdwApplicationWindow)

TntWindow *tnt_window_new(TntApplication *application);
void tnt_window_connect_address(TntWindow *self, const char *address);
