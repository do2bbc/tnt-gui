project(
  'tnt-gui',
  'c',
  version: '0.1.0',
  meson_version: '>= 0.62.0',
  default_options: [
    'c_std=c11',
    'warning_level=3',
  ],
)

add_project_arguments(
  '-DPACKAGE_VERSION="@0@"'.format(meson.project_version()),
  language: 'c',
)

gnome = import('gnome')

gtk_dep = dependency('gtk4', version: '>= 4.10')
adw_dep = dependency('libadwaita-1', version: '>= 1.4')
json_dep = dependency('json-glib-1.0', version: '>= 1.6')

subdir('data')
subdir('src')

install_data(
  'LICENSE',
  install_dir: get_option('datadir') / 'licenses' / meson.project_name(),
)
