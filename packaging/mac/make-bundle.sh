#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Assemble Kondo.app pour le développement (ADR-026) et le signe avec
# l'identité locale du développeur. Les bibliothèques GTK restent celles de
# Homebrew : ce bundle n'est pas distribuable.
# Usage : make-bundle.sh <Kondo.app> <kondo> <kondo-helper> <Info.plist> <service.plist> [identité]
set -eu
bundle="$1"
rm -rf "$bundle"
mkdir -p "$bundle/Contents/MacOS" "$bundle/Contents/Library/LaunchDaemons" "$bundle/Contents/Resources"
cp "$2" "$bundle/Contents/MacOS/kondo"
cp "$3" "$bundle/Contents/MacOS/kondo-helper"
cp "$4" "$bundle/Contents/Info.plist"
cp "$5" "$bundle/Contents/Library/LaunchDaemons/io.github.riyuatarashi.Kondo.helper.plist"
identity="${6:-}"
if [ -z "$identity" ]; then
  identity="-" # signature ad hoc : SMAppService ne fonctionnera pas
fi
codesign --force --timestamp=none --identifier io.github.riyuatarashi.Kondo.helper \
  --sign "$identity" "$bundle/Contents/MacOS/kondo-helper"
codesign --force --timestamp=none --sign "$identity" "$bundle"
