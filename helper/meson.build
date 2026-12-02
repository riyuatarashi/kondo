# SPDX-License-Identifier: GPL-3.0-only
# kondo-helper : processus administrateur d'un lot (ADR-030).
if host == 'darwin'
  helper = executable('kondo-helper', 'main_mac.c',
    dependencies: kondo_dep,
    c_args: team_id_args,
    install: true,
  )
else
  helper = executable('kondo-helper', 'main_win.c',
    dependencies: kondo_dep,
    win_subsystem: 'windows',
    install: true,
  )
endif
