#pragma once
// Nova 的输入方式和开关（全角、英文标点、全拼补全、模糊音）。存在 HKCU\Software\Nova 下，安装器写初值，
// 托盘菜单和语言栏菜单改它；WeaselServer 每建一个会话就把它设给 Rime（RimeWithWeasel.cpp）。
// 对应 Mac 版 sources/NovaSettings.swift 里的 NovaOptions。
//
// 输入方式是 nova.schema.yaml 里那组单选开关：zrm flypy mspy sogou quanpin，顺序一致。
#include <windows.h>
#include <cstring>
#include <iterator>
#include <string>
#include <resource.h>
#include <WeaselConstants.h>

namespace nova {

struct Layout {
  UINT menu_id;
  const char* option;
  const wchar_t* key;
};

inline const Layout kLayouts[] = {
    {ID_NOVA_LAYOUT_ZRM, "zrm", L"zrm"},
    {ID_NOVA_LAYOUT_FLYPY, "flypy", L"flypy"},
    {ID_NOVA_LAYOUT_MSPY, "mspy", L"mspy"},
    {ID_NOVA_LAYOUT_SOGOU, "sogou", L"sogou"},
    {ID_NOVA_LAYOUT_QUANPIN, "quanpin", L"quanpin"},
};

struct Toggle {
  UINT menu_id;
  const char* option;
  const wchar_t* value_name;
  // 注册表里没设过时的值。不写就是关。
  bool default_on;
};

inline const Toggle kToggles[] = {
    {ID_NOVA_FULL_SHAPE, "full_shape", L"NovaFullShape"},
    {ID_NOVA_ASCII_PUNCT, "ascii_punct", L"NovaAsciiPunct"},
    // 中英混输。默认开。
    {ID_NOVA_ENGLISH, "english", L"NovaEnglish", true},
    {ID_NOVA_CLOUD_PINYIN, "cloud_pinyin", L"NovaCloudPinyin"},
    {ID_NOVA_SHUANGPIN_PARTIAL, "shuangpin_partial", L"NovaShuangpinPartial"},
    {ID_NOVA_NEIGHBOR_CORRECTION, "shuangpin_neighbor", L"NovaShuangpinNeighbor"},
    {ID_NOVA_TRANSPOSE_CORRECTION, "shuangpin_transpose", L"NovaShuangpinTranspose"},
    // 全拼补全和模糊音只在全拼下生效，都默认关（没设过就是关）。和 Mac 版 NovaOptions.toggles 同名。
    {ID_NOVA_QUANPIN_PARTIAL, "quanpin_partial", L"NovaQuanpinPartial"},
    {ID_NOVA_FUZZY_ZCS, "fuzzy_zcs", L"NovaFuzzyZcs"},
    {ID_NOVA_FUZZY_NASAL, "fuzzy_nasal", L"NovaFuzzyNasal"},
    {ID_NOVA_FUZZY_NL, "fuzzy_nl", L"NovaFuzzyNl"},
    {ID_NOVA_FUZZY_FH, "fuzzy_fh", L"NovaFuzzyFh"},
    {ID_NOVA_FUZZY_RL, "fuzzy_rl", L"NovaFuzzyRl"},
};

inline int cloud_engine() {
  DWORD value=0,size=sizeof(value);
  RegGetValueW(HKEY_CURRENT_USER, WEASEL_REG_KEY, L"NovaCloudEngine", RRF_RT_REG_DWORD, nullptr, &value, &size);
  return value<=2 ? static_cast<int>(value) : 0;
}
inline void set_cloud_engine(int engine) {
  DWORD value=engine>=0 && engine<=2 ? engine : 0;
  RegSetKeyValueW(HKEY_CURRENT_USER, WEASEL_REG_KEY, L"NovaCloudEngine", REG_DWORD, &value, sizeof(value));
}

// Additional Windows suggestions only; ordinary word candidates stay immediate.
inline bool automatic_suggestions() {
  DWORD value = 1, size = sizeof(value);
  if (RegGetValueW(HKEY_CURRENT_USER, WEASEL_REG_KEY, L"NovaAutomaticSuggestions",
                   RRF_RT_REG_DWORD, nullptr, &value, &size) != ERROR_SUCCESS)
    return true;
  return value != 0;
}
inline void set_automatic_suggestions(bool enabled) {
  DWORD value = enabled ? 1 : 0;
  RegSetKeyValueW(HKEY_CURRENT_USER, WEASEL_REG_KEY, L"NovaAutomaticSuggestions",
                  REG_DWORD, &value, sizeof(value));
}
inline DWORD suggestion_delay_ms() {
  DWORD value = 0, size = sizeof(value);
  RegGetValueW(HKEY_CURRENT_USER, WEASEL_REG_KEY, L"NovaSuggestionDelayMs",
               RRF_RT_REG_DWORD, nullptr, &value, &size);
  return value > 5000 ? 5000 : value;
}
inline void set_suggestion_delay_ms(DWORD value) {
  value = value > 5000 ? 5000 : value;
  RegSetKeyValueW(HKEY_CURRENT_USER, WEASEL_REG_KEY, L"NovaSuggestionDelayMs",
                  REG_DWORD, &value, sizeof(value));
}

// 没设过（或值不认识）就是自然码。
inline std::wstring layout() {
  wchar_t buf[32] = {0};
  DWORD len = sizeof(buf);
  if (RegGetValueW(HKEY_CURRENT_USER, WEASEL_REG_KEY, L"NovaLayout",
                   RRF_RT_REG_SZ, NULL, buf, &len) == ERROR_SUCCESS) {
    for (const auto& l : kLayouts)
      if (buf == std::wstring(l.key))
        return buf;
  }
  return L"zrm";
}

inline void set_layout(const wchar_t* key) {
  RegSetKeyValueW(HKEY_CURRENT_USER, WEASEL_REG_KEY, L"NovaLayout", REG_SZ,
                  key, (DWORD)((wcslen(key) + 1) * sizeof(wchar_t)));
}

inline bool toggle(const Toggle& t) {
  DWORD v = 0, len = sizeof(v);
  if (RegGetValueW(HKEY_CURRENT_USER, WEASEL_REG_KEY, t.value_name,
                   RRF_RT_REG_DWORD, NULL, &v, &len) != ERROR_SUCCESS)
    return t.default_on;
  return v != 0;
}

inline void set_toggle(const Toggle& t, bool on) {
  DWORD v = on ? 1 : 0;
  RegSetKeyValueW(HKEY_CURRENT_USER, WEASEL_REG_KEY, t.value_name, REG_DWORD,
                  &v, sizeof(v));
}

// 注册表里的字符串值，没有就是空串。
inline std::wstring reg_string(const wchar_t* name) {
  wchar_t buf[256] = {0};
  DWORD len = sizeof(buf);
  if (RegGetValueW(HKEY_CURRENT_USER, WEASEL_REG_KEY, name, RRF_RT_REG_SZ,
                   NULL, buf, &len) == ERROR_SUCCESS)
    return buf;
  return L"";
}

// 空串就删掉这个值。
inline void set_reg_string(const wchar_t* name, const std::wstring& value) {
  if (value.empty()) {
    RegDeleteKeyValueW(HKEY_CURRENT_USER, WEASEL_REG_KEY, name);
    return;
  }
  RegSetKeyValueW(HKEY_CURRENT_USER, WEASEL_REG_KEY, name, REG_SZ,
                  value.c_str(), (DWORD)((value.size() + 1) * sizeof(wchar_t)));
}

// 辅助码：zrm flypy moqi，存在 NovaAux，没设过就是自然码。换辅助码要重新编译词库，
// 由设置窗口（WeaselDeployer /nova，见 WeaselDeployer/NovaAux.cpp）来做，这里只读。
inline std::wstring aux() {
  const std::wstring v = reg_string(L"NovaAux");
  return (v == L"flypy" || v == L"moqi") ? v : L"zrm";
}

// 候选里的光标移动：每个动作从几组键里选一组，存在注册表字符串值 NovaKey<动作>，
// 设给 Rime 的是 kb_<动作>_<预设>（lua/nova_hotkeys.lua），lua 认的预设全都设，选中的为真。
// 和 Mac 版 NovaOptions.hotkeyActions 对应：Mac 用 Option，Windows 用 Ctrl。
struct HotkeyPreset {
  const char* id;
  const wchar_t* name;
};

struct HotkeyAction {
  const char* id;
  const wchar_t* value_name;
  const wchar_t* name;
  const HotkeyPreset* presets;
  size_t preset_count;
  const char* fallback;
  // lua 认的全部预设（包括这里不提供的），没选的都设成假。
  const char* const* rime_presets;
  size_t rime_preset_count;
};

inline const HotkeyPreset kArrowPresets[] = {
    {"plain", L"← →"}, {"ctrl", L"Ctrl+← →"}, {"shift", L"Shift+← →"}};
inline const HotkeyPreset kFocusPresets[] = {{"tab", L"Tab / Shift+Tab"},
                                             {"plain", L"→ / ←"},
                                             {"ctrl", L"Ctrl+→ / Ctrl+←"},
                                             {"shift", L"Shift+→ / Shift+←"}};
inline const HotkeyPreset kResizePresets[] = {
    {"brackets", L"[ ]"}, {"comma", L", .（这时 , . 不翻页）"}};
inline const char* const kRimeArrow[] = {"plain", "alt", "ctrl", "shift"};
inline const char* const kRimeFocus[] = {"tab", "shift", "alt", "ctrl", "plain"};
inline const char* const kRimeResize[] = {"brackets", "comma", "shift"};

inline const HotkeyAction kHotkeys[] = {
    {"letter", L"NovaKeyLetter", L"移一个字母", kArrowPresets,
     std::size(kArrowPresets), "plain", kRimeArrow, std::size(kRimeArrow)},
    {"syllable", L"NovaKeySyllable", L"移一个音节", kArrowPresets,
     std::size(kArrowPresets), "ctrl", kRimeArrow, std::size(kRimeArrow)},
    {"focus", L"NovaKeyFocus", L"移到后一个 / 前一个词", kFocusPresets,
     std::size(kFocusPresets), "tab", kRimeFocus, std::size(kRimeFocus)},
    {"resize", L"NovaKeyResize", L"候选列中词组切分调整", kResizePresets,
     std::size(kResizePresets), "brackets", kRimeResize, std::size(kRimeResize)},
};

// 选中的预设下标；注册表没设过或值不认识就是默认。
inline size_t hotkey(const HotkeyAction& a) {
  const std::wstring v = reg_string(a.value_name);
  for (size_t i = 0; i < a.preset_count; ++i)
    if (v == std::wstring(a.presets[i].id, a.presets[i].id + strlen(a.presets[i].id)))
      return i;
  for (size_t i = 0; i < a.preset_count; ++i)
    if (strcmp(a.presets[i].id, a.fallback) == 0)
      return i;
  return 0;
}

// 被别的动作占着时返回那个动作，不改。
inline const HotkeyAction* set_hotkey(const HotkeyAction& a, size_t preset) {
  if (preset >= a.preset_count)
    return nullptr;
  const char* id = a.presets[preset].id;
  for (const auto& other : kHotkeys)
    if (&other != &a && strcmp(other.presets[hotkey(other)].id, id) == 0)
      return &other;
  set_reg_string(a.value_name, std::wstring(id, id + strlen(id)));
  return nullptr;
}

// 菜单命令是 Nova 的选项就改注册表并返回 true。
inline bool handle_menu(UINT id) {
  for (const auto& l : kLayouts)
    if (l.menu_id == id) {
      set_layout(l.key);
      return true;
    }
  for (const auto& t : kToggles)
    if (t.menu_id == id) {
      set_toggle(t, !toggle(t));
      return true;
    }
  return false;
}

// 弹出菜单前按注册表打勾。CheckMenuItem 按命令号找，子菜单里的也找得到。
inline void check_menu(HMENU menu) {
  const std::wstring cur = layout();
  UINT cur_id = ID_NOVA_LAYOUT_ZRM;
  for (const auto& l : kLayouts)
    if (cur == l.key)
      cur_id = l.menu_id;
  CheckMenuRadioItem(menu, ID_NOVA_LAYOUT_ZRM, ID_NOVA_LAYOUT_QUANPIN, cur_id,
                     MF_BYCOMMAND);
  for (const auto& t : kToggles)
    CheckMenuItem(menu, t.menu_id,
                  MF_BYCOMMAND | (toggle(t) ? MF_CHECKED : MF_UNCHECKED));
}

}  // namespace nova
