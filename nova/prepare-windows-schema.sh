#!/bin/bash
set -euo pipefail

data=$1
schema=$data/nova.schema.yaml
here=$(cd "$(dirname "$0")" && pwd)

# Match the named components so Windows inherits unrelated upstream changes.
for component in 'lua_processor@*nova_pairs' 'lua_processor@*nova_keypad' 'lua_translator@*nova_english_tr' 'lua_filter@*nova_sentences' 'lua_filter@*nova_hooks*filter'; do
  grep -Fxq "    - $component" "$schema" || { echo "Nova schema: missing $component" >&2; exit 1; }
done
grep -Fxq '  enable_user_dict: false' "$schema" || { echo "Nova schema: expected explicit learning" >&2; exit 1; }
git apply --unsafe-paths --directory="$data" "$here/windows-schema.patch" "$here/windows-hooks.patch"
# Official releases also contain a compiled schema. Keep its expanded
# bindings and prebuilt dictionary, changing exactly the same components.
adapt_schema() {
  local schema=$1
  sed -e 's/^    - "\(lua_[^"]*\)"$/    - \1/' \
      -e 's/lua_processor@\*nova_keypad$/lua_processor@*nova_windows_keypad/' \
      -e 's/lua_filter@\*nova_sentences$/lua_filter@*nova_windows_base/' \
      -e '/lua_processor@\*nova_pairs$/i\
    - lua_processor@*nova_windows_events' \
      -e '/lua_translator@\*nova_english_tr$/a\
    - lua_translator@*nova_windows_translator' \
      -e '/lua_filter@\*nova_hooks\*filter$/a\
    - lua_filter@*nova_windows\
    - nova_windows_review' \
      "$schema" > "$schema.windows"
  # Keep automatic translator learning off. Only explicit selections and confirmed
  # spellings should reach the personal dictionary through the Lua Memory adapter.
  cat >> "$schema.windows" <<'YAML'

nova_windows_userdict:
  dictionary: nova_wx
  prism: nova
  user_dict: nova
  enable_user_dict: true
YAML
  mv "$schema.windows" "$schema"
  for component in nova_windows_events nova_windows_keypad nova_windows_translator nova_windows_base nova_windows_review; do
    grep -q "$component" "$schema" || { echo "Missing $component in $schema" >&2; exit 1; }
  done
}
adapt_schema "$schema"
if [ -f "$data/build/nova.schema.yaml" ]; then
  adapt_schema "$data/build/nova.schema.yaml"
fi
cp "$here"/lua/nova_windows*.lua "$data/lua/"
