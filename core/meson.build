# SPDX-License-Identifier: GPL-3.0-only
# libkondo : le cœur, sans GTK ni GLib (ADR-029).
sqlite = dependency('sqlite3', required: false)
if not sqlite.found()
  sqlite = cc.find_library('sqlite3')
endif

core_src = files(
  'src/common/base.c',
  'src/common/db.c',
  'src/common/inventory.c',
  'src/common/leftovers.c',
  'src/common/search.c',
)
core_deps = [sqlite]

if host == 'darwin'
  core_src += files('src/mac/sys_mac.c')
  core_deps += dependency('appleframeworks',
    modules: ['CoreFoundation', 'CoreServices', 'CoreGraphics', 'ImageIO', 'Security'])
else
  core_src += files('src/win/sys_win.c')
  core_deps += [
    cc.find_library('advapi32'),
    cc.find_library('user32'),
    cc.find_library('gdi32'),
  ]
endif

libkondo = static_library('kondo-core', core_src,
  include_directories: include_directories('include', 'src'),
  dependencies: core_deps,
)

kondo_dep = declare_dependency(
  link_with: libkondo,
  include_directories: include_directories('include'),
  dependencies: core_deps,
)
