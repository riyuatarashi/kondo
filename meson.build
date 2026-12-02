# SPDX-License-Identifier: GPL-3.0-only
project('kondo', 'c',
  version: '0.1.0',
  license: 'GPL-3.0-only',
  meson_version: '>= 1.3.0',
  default_options: ['c_std=gnu11', 'warning_level=2', 'buildtype=debugoptimized'],
)

cc = meson.get_compiler('c')
host = host_machine.system()
if host not in ['darwin', 'windows']
  error('Kondo vise Windows 11 et macOS (ADR-023).')
endif

subdir('core')
subdir('helper')
subdir('tests')
if get_option('app')
  subdir('po')
  subdir('app')
  if host == 'darwin'
    subdir('packaging/mac')
  endif
endif
