# SPDX-License-Identifier: GPL-3.0-only
# Tests du cœur avec µnit (ADR-021).
munit = static_library('munit', '../third_party/munit/munit.c',
  c_args: ['-w'],
)

test_core = executable('test-core', 'test_core.c',
  dependencies: kondo_dep,
  link_with: munit,
  include_directories: include_directories('../third_party/munit', '../core/src'),
)
# Un test Meson par test µnit, pour que les IDE (CLion) les listent et les
# lancent un par un. Garder cette liste alignée sur le tableau de test_core.c.
core_tests = [
  'search/fold',
  'search/matches',
  'search/compare',
  'size/measure',
  'size/never-follows-links',
  'size/fingerprint',
  'db/roundtrip',
  'inventory/load',
  'leftovers/classify',
  'leftovers/words',
  'leftovers/safety',
  'leftovers/personal-nested',
  'leftovers/filter',
  'leftovers/real',
  'plan/build',
  'plan/roundtrip',
  'delete/never-follows',
  'delete/refuses-redirected-parent',
  'db/journal',
]
foreach name : core_tests
  test(name, test_core,
    args: ['/kondo/' + name],
    suite: 'core',
    protocol: 'exitcode',
    timeout: 300,
  )
endforeach
