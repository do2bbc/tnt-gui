tnt_gui_sources = [
  'main.c',
  'tnt-application.c',
  'tnt-client.c',
  'tnt-window.c',
  resources,
]

executable(
  'tnt-gui',
  tnt_gui_sources,
  dependencies: [gtk_dep, adw_dep, json_dep],
  install: true,
)
