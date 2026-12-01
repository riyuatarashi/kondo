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
test('core', test_core, protocol: 'exitcode', timeout: 120)
