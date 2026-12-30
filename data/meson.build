resources = gnome.compile_resources(
  'tnt-gui-resources',
  'tnt-gui.gresource.xml',
  source_dir: meson.current_source_dir(),
  c_name: 'tnt_gui',
)

install_data(
  'de.do2bbc.TntGui.desktop',
  install_dir: get_option('datadir') / 'applications',
)
install_data(
  'de.do2bbc.TntGui.metainfo.xml',
  install_dir: get_option('datadir') / 'metainfo',
)
install_data(
  'icons/hicolor/scalable/apps/de.do2bbc.TntGui.svg',
  install_dir: get_option('datadir') / 'icons/hicolor/scalable/apps',
)
