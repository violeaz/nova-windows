#!/bin/bash
set -euo pipefail

data=$1
schema=$data/nova.schema.yaml
here=$(cd "$(dirname "$0")" && pwd)

# Match the named components so Windows inherits unrelated upstream changes.
for component in 'lua_processor@*nova_pairs' 'lua_processor@*nova_keypad' 'lua_translator@*nova_english_tr' 'lua_filter@*nova_sentences' 'uniquifier'; do
  grep -Fxq "    - $component" "$schema" || { echo "Nova schema: missing $component" >&2; exit 1; }
done
sed -e 's/lua_processor@\*nova_keypad$/lua_processor@*nova_windows_keypad/' \
    -e 's/lua_filter@\*nova_sentences$/lua_filter@*nova_windows_base/' \
    -e '/lua_processor@\*nova_pairs$/i\
    - lua_processor@*nova_windows_events' \
    -e '/lua_translator@\*nova_english_tr$/a\
    - lua_translator@*nova_windows_translator' \
    -e '/^    - uniquifier$/i\
    - lua_filter@*nova_windows\
    - nova_windows_review' \
    "$schema" > "$schema.windows"
mv "$schema.windows" "$schema"
cp "$here"/lua/nova_windows*.lua "$data/lua/"

git apply --unsafe-paths --directory="$data" "$here/windows-schema.patch"
