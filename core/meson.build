# SPDX-License-Identifier: GPL-3.0-only
# libkondo : le cœur, sans GTK ni GLib (ADR-029).
sqlite = dependency('sqlite3', required: false)
if not sqlite.found()
  sqlite = cc.find_library('sqlite3')
endif

core_src = files(
  'src/common/base.c',
  'src/common/db.c',
  'src/common/exec.c',
  'src/common/helper.c',
  'src/common/inventory.c',
  'src/common/leftovers.c',
  'src/common/plan.c',
  'src/common/search.c',
)
core_deps = [sqlite]

if host == 'darwin'
  # Micro-couche Objective-C (ADR-026) : SMAppService et fermeture des apps.
  add_languages('objc', native: false)
  core_src += files('src/mac/sys_mac.c', 'src/mac/exec_mac.c', 'src/mac/appkit.m', 'src/mac/admin_mac.m')
  core_deps += dependency('appleframeworks',
    modules: ['CoreFoundation', 'CoreServices', 'CoreGraphics', 'ImageIO', 'Security', 'AppKit',
              'Foundation', 'ServiceManagement'])
else
  core_src += files('src/win/sys_win.c', 'src/win/admin_win.c')
  core_deps += [
    cc.find_library('advapi32'),
    cc.find_library('user32'),
    cc.find_library('gdi32'),
    cc.find_library('wintrust'),
    cc.find_library('crypt32'),
    cc.find_library('msi'),
    cc.find_library('shell32'),
    cc.find_library('powrprof'),
    cc.find_library('ntdll'),
  ]
endif

team_id_args = ['-DKONDO_TEAM_ID="' + get_option('mac_team_id') + '"']

libkondo = static_library('kondo-core', core_src,
  include_directories: include_directories('include', 'src'),
  dependencies: core_deps,
  c_args: team_id_args,
  objc_args: host == 'darwin' ? team_id_args : [],
)

kondo_dep = declare_dependency(
  link_with: libkondo,
  include_directories: include_directories('include'),
  dependencies: core_deps,
)
