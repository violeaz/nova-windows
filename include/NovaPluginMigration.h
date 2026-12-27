#pragma once

#include <NovaOptions.h>
#include <NovaPlugins.h>

namespace nova {

// Preserve the fork's enabled input aids only on first upgrade. An explicit
// plugin switch (including off) or existing settings file always wins.
inline void migrate_input_plugins(const std::filesystem::path& user_dir) {
  if (reg_dword(L"NovaInputPluginsMigrated", 0))
    return;
  const bool neighbor = reg_dword(L"NovaShuangpinNeighbor", 0) != 0;
  const bool transpose = reg_dword(L"NovaShuangpinTranspose", 0) != 0;
  const bool partial = reg_dword(L"NovaShuangpinPartial", 0) != 0;
  const bool mixed = partial || reg_dword(L"NovaSpAbbrev", 0);
  const bool last = reg_dword(L"NovaLastAlts", 0) != 0;
  bool changed = false;
  const auto inherit = [&](const wchar_t* id, bool enabled) {
    if (!enabled)
      return true;
    DWORD value = 0, size = sizeof(value);
    const auto status = RegGetValueW(HKEY_CURRENT_USER, kPluginsEnabledKey,
                                     id, RRF_RT_REG_DWORD, nullptr, &value, &size);
    if (status == ERROR_SUCCESS)
      return true;
    if (status != ERROR_FILE_NOT_FOUND && status != ERROR_PATH_NOT_FOUND)
      return false;
    if (wcscmp(id, L"sp-context-typos") == 0 && neighbor != transpose) {
      if (user_dir.empty())
        return false;
      std::error_code ec;
      const auto file = user_dir / L"plugin_settings" / L"sp-context-typos.tsv";
      const auto legacy = user_dir / L"nova_psettings_sp-context-typos.tsv";
      if (!std::filesystem::exists(file, ec) && !ec &&
          !std::filesystem::exists(legacy, ec) && !ec &&
          !nova_plugins::save_plugin_settings(
              user_dir, "sp-context-typos",
              {{"neighbor", neighbor ? "true" : "false"},
               {"transpose", transpose ? "true" : "false"}}))
        return false;
      if (ec)
        return false;
    }
    const DWORD on = 1;
    if (RegSetKeyValueW(HKEY_CURRENT_USER, kPluginsEnabledKey, id, REG_DWORD,
                        &on, sizeof(on)) != ERROR_SUCCESS)
      return false;
    changed = true;
    return true;
  };
  const bool complete = inherit(L"sp-mixed", mixed) &&
                        inherit(L"sp-jianpin", partial) &&
                        inherit(L"last-word-alts", last) &&
                        inherit(L"sp-context-typos", neighbor || transpose);
  if (changed)
    bump_plugins_gen();
  if (complete)
    set_reg_dword(L"NovaInputPluginsMigrated", 1);
}

}  // namespace nova
