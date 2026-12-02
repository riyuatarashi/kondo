# SPDX-License-Identifier: GPL-3.0-only
# Application GTK 4 (ADR-016, ADR-019).
gnome = import('gnome')

gtk = dependency('gtk4', version: '>= 4.18')
intl = dependency('intl', required: false)

conf = configuration_data()
conf.set_quoted('KONDO_VERSION', meson.project_version())
conf.set_quoted('GETTEXT_PACKAGE', meson.project_name())
conf.set_quoted('KONDO_LOCALEDIR', get_option('prefix') / get_option('localedir'))
config_h = configure_file(output: 'config.h', configuration: conf)

resources = gnome.compile_resources('kondo-resources', 'kondo.gresource.xml',
  c_name: 'kondo',
)

app_deps = [kondo_dep, gtk, intl]
if host == 'darwin'
  app_deps += dependency('appleframeworks', modules: ['CoreText', 'CoreFoundation'])
else
  app_deps += cc.find_library('gdi32')
endif

kondo_exe = executable('kondo',
  'src/main.c',
  'src/prefs.c',
  'src/format.c',
  'src/kondo-item.c',
  'src/kondo-review.c',
  'src/kondo-run.c',
  'src/kondo-settings.c',
  'src/kondo-simulation.c',
  'src/kondo-window.c',
  resources,
  config_h,
  dependencies: app_deps,
  win_subsystem: 'windows',
  install: true,
)
