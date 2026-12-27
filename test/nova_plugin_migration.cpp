// Compile with MSVC /std:c++17 /EHsc /utf-8 /Iinclude and advapi32.lib.
// Pass a new temporary directory. Never read or write the installed profile.
#include <NovaPluginMigration.h>
#include <NovaModelSettings.h>
#include <iostream>
#include <stdexcept>

namespace fs = std::filesystem;
namespace np = nova_plugins;

static void check(bool ok, const char* message) {
  if (!ok)
    throw std::runtime_error(message);
}

static std::map<std::wstring, bool> choices() {
  const auto all = nova::plugin_choices();
  return {all.begin(), all.end()};
}

static void reset_settings(HKEY isolated) {
  RegDeleteTreeW(isolated, WEASEL_REG_KEY);
  HKEY key = nullptr;
  check(RegCreateKeyExW(HKEY_CURRENT_USER, nova::kPluginsEnabledKey, 0, nullptr,
                        REG_OPTION_VOLATILE, KEY_ALL_ACCESS, nullptr, &key,
                        nullptr) == ERROR_SUCCESS, "isolated test settings");
  RegCloseKey(key);
}

static void run(const fs::path& profile, HKEY isolated) {
  reset_settings(isolated);
  check(fs::create_directories(profile), "need a new temporary directory");
  check(np::default_on("sp-single-letter"), "single letter default");
  for (const auto* id : {"sp-mixed", "sp-jianpin", "last-word-alts",
                         "sp-context-typos", "idle-reveal"})
    check(!np::is_enabled({}, id, true, "hook"), "optional plugin default");
  check(!np::is_enabled({{"sp-single-letter", false}}, "sp-single-letter",
                        true, "hook"), "explicit switch overrides defaults");
  nova::migrate_input_plugins(profile);
  check(choices().empty(), "fresh setup did not inherit anything");
  for (DWORD ms = 0; ms <= 5000; ms += 100) {
    nova::set_suggestion_delay_ms(ms);
    check(nova::suggestion_delay_ms() == ms, "suggestion slider precision");
  }
  nova::set_suggestion_delay_ms(5100);
  check(nova::suggestion_delay_ms() == 5000, "suggestion upper bound");
  nova::set_model_gpu(true);
  check(nova::model_gpu(), "legacy GPU selection");
  nova::set_inference_backend(L"cpu");
  check(!nova::model_gpu(), "explicit CPU selection");
  nova::set_inference_backend(L"vulkan");
  check(nova::model_gpu(), "explicit GPU selection");

  for (int scenario = 0; scenario < 4; ++scenario) {
    const auto dir = profile / std::to_string(scenario);
    reset_settings(isolated);
    nova::set_reg_dword(scenario % 2 ? L"NovaSpAbbrev" : L"NovaShuangpinPartial", 1);
    nova::set_reg_dword(L"NovaLastAlts", 1);
    nova::set_reg_dword(scenario % 2 ? L"NovaShuangpinTranspose"
                                     : L"NovaShuangpinNeighbor", 1);
    if (scenario == 2) {
      nova::set_plugin_enabled(L"sp-mixed", false);
      nova::set_plugin_enabled(L"sp-jianpin", false);
      nova::set_plugin_enabled(L"sp-context-typos", false);
      nova::set_plugin_enabled(L"last-word-alts", false);
    }
    if (scenario == 3)
      check(np::save_plugin_settings(dir, "sp-context-typos",
                                     {{"neighbor", "true"}, {"transpose", "false"}}),
            "prepare explicit settings");
    nova::migrate_input_plugins(dir);
    const auto state = choices();
    for (const auto* id : {L"sp-mixed", L"sp-context-typos", L"last-word-alts"})
      check(state.at(id) == (scenario != 2), "inheritance or explicit override");
    if (scenario % 2)
      check(!state.count(L"sp-jianpin"), "abbreviations alone do not enable jianpin");
    else
      check(state.at(L"sp-jianpin") == (scenario != 2), "jianpin migration or explicit override");
    const auto saved = np::load_plugin_settings(dir, "sp-context-typos");
    if (scenario == 2) {
      check(saved.empty(), "disabled plugin received settings");
    } else {
      check(saved.at("neighbor") == (scenario == 1 ? "false" : "true"),
            "neighbor setting");
      check(saved.at("transpose") == (scenario == 1 ? "true" : "false"),
            "transpose setting");
    }
    nova::forget_plugin(L"sp-mixed");
    const auto before = nova::plugins_gen();
    nova::migrate_input_plugins(dir);
    check(!choices().count(L"sp-mixed") && nova::plugins_gen() == before,
          "migration must run only once");
    for (size_t i = nova::kCoreToggleCount; i < std::size(nova::kToggles); ++i)
      check(!nova::toggle(nova::kToggles[i]), "legacy option still active");
  }
}

int wmain(int argc, wchar_t** argv) {
  if (argc != 2)
    return 2;
  const auto key = L"Software\\NovaMigrationTest-" + std::to_wstring(GetCurrentProcessId());
  HKEY isolated = nullptr;
  DWORD disposition = 0;
  if (RegCreateKeyExW(HKEY_CURRENT_USER, key.c_str(), 0, nullptr,
                      REG_OPTION_VOLATILE, KEY_ALL_ACCESS, nullptr, &isolated,
                      &disposition) != ERROR_SUCCESS ||
      disposition != REG_CREATED_NEW_KEY ||
      RegOverridePredefKey(HKEY_CURRENT_USER, isolated) != ERROR_SUCCESS)
    return 3;
  int result = 0;
  try {
    run(argv[1], isolated);
    std::cout << "PASS plugin defaults, migration, overrides, delay and backend\n";
  } catch (const std::exception& e) {
    std::cerr << "FAIL " << e.what() << '\n';
    result = 1;
  }
  RegOverridePredefKey(HKEY_CURRENT_USER, nullptr);
  RegCloseKey(isolated);
  RegDeleteTreeW(HKEY_CURRENT_USER, key.c_str());
  return result;
}
