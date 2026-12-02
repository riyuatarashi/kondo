# SPDX-License-Identifier: GPL-3.0-only
# Kondo.app de développement, signé avec l'identité locale (ADR-026).
info_conf = configuration_data()
info_conf.set('VERSION', meson.project_version())
info_plist = configure_file(input: 'Info.plist.in', output: 'Info.plist', configuration: info_conf)

custom_target('Kondo.app',
  output: 'Kondo.app',
  command: [
    files('make-bundle.sh'), '@OUTPUT@', kondo_exe, helper, info_plist,
    files('io.github.riyuatarashi.Kondo.helper.plist'), get_option('mac_signing_identity'),
  ],
  depends: [kondo_exe, helper],
  build_by_default: true,
  build_always_stale: true,
)
