#!/usr/bin/env bash
# Brings the translations in resources/i18n/ up to date with the source:
# lupdate adds new texts to each .ts (and drops those gone), lrelease makes
# the .qm the app loads from it. Both are committed, so building needs none
# of these tools. Run it after changing a text people see, translate what it
# reports as unfinished in the .ts (by hand or in Qt Linguist), run it again.
#
# Needs qt6-l10n-tools (apt).
set -euo pipefail

cd "$(dirname "$0")/.."
bin=$(qtpaths6 --query QT_INSTALL_BINS 2> /dev/null || echo /usr/lib/qt6/bin)
for tool in lupdate lrelease; do
    [[ -x "$bin/$tool" ]] || { echo "$bin/$tool missing: apt install qt6-l10n-tools" >&2; exit 1; }
done
for ts in resources/i18n/orbis_*.ts; do
    "$bin/lupdate" src -locations none -no-obsolete -source-language en -ts "$ts"
    "$bin/lrelease" "$ts" -qm "${ts%.ts}.qm"
done
