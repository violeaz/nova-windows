#include "stdafx.h"
#include "NovaSettingsWindow.h"
#include "NovaAux.h"
#include "NovaLogExport.h"
#include "NovaThemeUI.h"
#include <WeaselIPC.h>
#include <WeaselUtility.h>
#include <NovaOptions.h>
#include <NovaModelSettings.h>
#include <atlbase.h>
#include <atlhost.h>
#include <commctrl.h>
#include <windowsx.h>
#include "resource.h"
#include <shellapi.h>
#include <memory>
#include <string>
#include <thread>
#include <vector>

namespace {

constexpr wchar_t kClass[] = L"NovaSettingsWindow";
constexpr UINT_PTR kTimer = 1;
constexpr UINT_PTR kModelTimer = 2;
constexpr UINT_PTR kCloudTimer = 3;

enum : int {
  IDC_TAB = 100,
  IDC_LAYOUT = 110,   // 110…114，顺序同 nova::kLayouts
  IDC_TOGGLE = 200,   // 200…212，顺序同 nova::kToggles
  IDC_AUX = 130,      // 130…132，顺序同 nova_aux::kSchemes
  IDC_OPEN_DIR = 140,
  IDC_RELOAD = 141,
  IDC_OPEN_HELP = 142,
  IDC_EXPORT_LOGS = 143,
  IDC_HOTKEY = 150,   // 150…153，顺序同 nova::kHotkeys
  IDC_MODEL_RELOAD = 160,
  IDC_CLOUD_ENGINE = 161,
  IDC_SUGGESTION_DELAY = 162,
  IDC_AUTO_SUGGESTIONS = 163,
};

enum Page {
  kLayoutPage,
  kOptionsPage,
  kAppearancePage,
  kModelPage,
  kHelpPage,
  kAdvancedPage,
  kPageCount
};

struct Window {
  HWND hwnd = NULL;
  HWND tab = NULL;
  HFONT font = NULL, bold = NULL;
  int dpi = 96;
  std::vector<HWND> pages[kPageCount];

  HWND layouts[std::size(nova::kLayouts)] = {};
  HWND toggles[std::size(nova::kToggles)] = {};
  HWND hotkeys[std::size(nova::kHotkeys)] = {};
  HWND hotkey_status = NULL;
  HWND aux[nova_aux::kSchemeCount] = {};
  HWND progress = NULL, status = NULL;
  HWND stages[nova_aux::kStageCount] = {};
  HWND help = NULL;
  HWND reload = NULL, reload_status = NULL;
  HWND export_status = NULL;
  HWND model_device = NULL;
  HWND model_status = NULL;
  HWND cloud_status = NULL;
  HWND cloud_engine = NULL;
  HWND suggestion_delay = NULL;
  HWND automatic_suggestions = NULL;
  HWND suggestion_delay_value = NULL;

  nova_aux::Builder builder;
  std::thread worker;
  bool reloading = false;  // 正在跑的是「重新加载设置」而不是换辅助码
  bool showing_progress = false;

  int px(int dip) const { return MulDiv(dip, dpi, 96); }
};

Window* g = nullptr;

void cloud_status() {
  if (!g->cloud_status) return;
  DWORD state=0, count=0, size=sizeof(DWORD), enabled=0;
  RegGetValueW(HKEY_CURRENT_USER, WEASEL_REG_KEY, L"NovaCloudPinyin", RRF_RT_REG_DWORD, nullptr, &enabled, &size);
  RegGetValueW(HKEY_CURRENT_USER, WEASEL_REG_KEY, L"NovaCloudState", RRF_RT_REG_DWORD, nullptr, &state, &size);
  RegGetValueW(HKEY_CURRENT_USER, WEASEL_REG_KEY, L"NovaCloudRequests", RRF_RT_REG_DWORD, nullptr, &count, &size);
  const wchar_t* messages[]={L"等待完整拼音", L"正在查询", L"已收到结果（相同候选自动去重）", L"未返回可用候选", L"连接失败，稍后重试", L"等待应用提供输入框类型", L"当前输入框禁止云查询", L"无法读取输入框类型，已暂停云查询", L"云结果与本地相同，无需修正", L"已提供带云朵图标的修正备选", L"云结果与当前拼音不匹配", L"当前没有可查询的完整拼音段"};
  std::wstring text=enabled ? std::wstring(L"云联想：")+messages[state<_countof(messages) ? state : 0]+L"；本次服务已查询 "+std::to_wstring(count)+L" 次。" : L"云联想：已关闭。";
  SetWindowTextW(g->cloud_status,text.c_str());
}

void notify_server() {
  weasel::Client client;
  if (client.Connect())
    client.TrayCommand(ID_NOVA_OPTIONS_CHANGED);
}

const wchar_t* model_status_message(nova::ModelStatus status) {
  switch (status) {
    case nova::ModelStatus::Waiting: return L"等待首次输入。";
    case nova::ModelStatus::Loading: return L"正在加载模型…";
    case nova::ModelStatus::Cpu: return L"模型已加载，使用 CPU。";
    case nova::ModelStatus::Gpu: return L"模型已加载，使用 GPU。";
    case nova::ModelStatus::CpuFallback: return L"GPU 不可用，模型已用 CPU 加载。";
    case nova::ModelStatus::Failed: return L"内置模型加载失败。";
    case nova::ModelStatus::Unavailable: return L"当前输入法服务不支持模型重载。";
  }
  return L"";
}

void reload_model() {
  if (!nova::set_model_gpu(ComboBox_GetCurSel(g->model_device) == 1)) {
    SetWindowTextW(g->model_status, L"无法保存模型设置。");
    return;
  }
  weasel::Client client;
  if (!client.Connect()) {
    SetWindowTextW(g->model_status, L"设置已保存，输入法服务启动后生效。");
    return;
  }
  nova::set_model_status(nova::ModelStatus::Loading);
  client.TrayCommand(ID_NOVA_MODEL_RELOAD);
  SetWindowTextW(g->model_status, model_status_message(nova::ModelStatus::Loading));
  SetTimer(g->hwnd, kModelTimer, 250, nullptr);
}

HWND add(Page page,
         const wchar_t* cls,
         const wchar_t* text,
         DWORD style,
         int x,
         int y,
         int w,
         int h,
         int id = 0,
         bool bold = false) {
  HWND c = CreateWindowExW(0, cls, text, WS_CHILD | style, g->px(x), g->px(y),
                           g->px(w), g->px(h), g->hwnd,
                           (HMENU)(INT_PTR)id, GetModuleHandle(NULL), NULL);
  SendMessageW(c, WM_SETFONT, (WPARAM)(bold ? g->bold : g->font), TRUE);
  g->pages[page].push_back(c);
  return c;
}

HWND label(Page page, const wchar_t* text, int x, int y, int w, int h = 20,
           bool bold = false) {
  return add(page, L"STATIC", text, SS_LEFT, x, y, w, h, 0, bold);
}

void show_page(int page) {
  for (int p = 0; p < kPageCount; ++p)
    for (HWND c : g->pages[p])
      ShowWindow(c, p == page ? SW_SHOW : SW_HIDE);
  if (page == kOptionsPage && !g->showing_progress) {
    ShowWindow(g->progress, SW_HIDE);
    ShowWindow(g->status, SW_HIDE);
    for (HWND s : g->stages)
      ShowWindow(s, SW_HIDE);
  }
}

void suggestion_controls() {
  const bool enabled = Button_GetCheck(g->automatic_suggestions) == BST_CHECKED;
  EnableWindow(g->suggestion_delay, enabled);
  EnableWindow(g->suggestion_delay_value, enabled);
  wchar_t value[32];
  swprintf_s(value, L"%.1f 秒", SendMessageW(g->suggestion_delay, TBM_GETPOS, 0, 0) / 10.0);
  SetWindowTextW(g->suggestion_delay_value, value);
}

void sync_from_registry() {
  Button_SetCheck(g->automatic_suggestions, nova::automatic_suggestions() ? BST_CHECKED : BST_UNCHECKED);
  SendMessageW(g->suggestion_delay, TBM_SETPOS, TRUE, (nova::suggestion_delay_ms() + 50) / 100);
  suggestion_controls();
  const std::wstring cur = nova::layout();
  for (size_t i = 0; i < std::size(nova::kLayouts); ++i)
    Button_SetCheck(g->layouts[i],
                    cur == nova::kLayouts[i].key ? BST_CHECKED : BST_UNCHECKED);
  for (size_t i = 0; i < std::size(nova::kToggles); ++i)
    Button_SetCheck(g->toggles[i], nova::toggle(nova::kToggles[i])
                                       ? BST_CHECKED
                                       : BST_UNCHECKED);
  for (size_t i = 0; i < std::size(nova::kHotkeys); ++i)
    ComboBox_SetCurSel(g->hotkeys[i], (int)nova::hotkey(nova::kHotkeys[i]));
  const std::wstring aux = nova_aux::current();
  for (int i = 0; i < nova_aux::kSchemeCount; ++i)
    Button_SetCheck(g->aux[i], aux == nova_aux::kSchemes[i].id ? BST_CHECKED
                                                                : BST_UNCHECKED);
}

void set_busy(bool busy) {
  for (HWND b : g->aux)
    EnableWindow(b, !busy);
  EnableWindow(g->reload, !busy);
}

std::wstring seconds(double s) {
  wchar_t buf[32];
  swprintf_s(buf, L"%.0f 秒", s);
  return buf;
}

// 每 100 毫秒读一次 builder 的进度。
void tick() {
  auto& b = g->builder;
  const bool running = b.running();
  if (g->reloading) {
    if (!running) {
      KillTimer(g->hwnd, kTimer);
      if (g->worker.joinable())
        g->worker.join();
      g->reloading = false;
      set_busy(false);
      const std::wstring err = b.error();
      SetWindowTextW(g->reload_status,
                     err.empty() ? L"已重新加载。" : err.c_str());
    }
    return;
  }

  const int stage = b.stage();
  SendMessageW(g->progress, PBM_SETPOS, (WPARAM)(b.fraction() * 1000), 0);
  for (int i = 0; i < nova_aux::kStageCount; ++i) {
    std::wstring text = i < stage ? L"✓  " : (i == stage ? L"▸  " : L"    ");
    text += nova_aux::kStages[i];
    SetWindowTextW(g->stages[i], text.c_str());
  }
  if (running) {
    std::wstring s = L"正在换辅助码，已用 " + seconds(b.elapsed()) +
                     L"。期间照常打字。";
    SetWindowTextW(g->status, s.c_str());
    return;
  }

  KillTimer(g->hwnd, kTimer);
  if (g->worker.joinable())
    g->worker.join();
  set_busy(false);
  sync_from_registry();
  const std::wstring err = b.error();
  if (err.empty()) {
    // 换好了：进度区收起，只在下面留一行结果。
    g->showing_progress = false;
    ShowWindow(g->progress, SW_HIDE);
    for (HWND s : g->stages)
      ShowWindow(s, SW_HIDE);
    std::wstring s = L"已换成" + nova_aux::scheme_name(nova_aux::current()) +
                     L"，用时 " + seconds(b.elapsed()) + L"。";
    SetWindowTextW(g->status, s.c_str());
  } else {
    SetWindowTextW(g->status, (L"没换成：" + err).c_str());
  }
}

void start_aux(int index) {
  const std::wstring scheme = nova_aux::kSchemes[index].id;
  if (scheme == nova_aux::current() && !nova_aux::needs_rebuild())
    return;
  g->showing_progress = true;
  g->reloading = false;
  set_busy(true);
  SendMessageW(g->progress, PBM_SETPOS, 0, 0);
  ShowWindow(g->progress, SW_SHOW);
  ShowWindow(g->status, SW_SHOW);
  for (HWND s : g->stages)
    ShowWindow(s, SW_SHOW);
  g->worker = std::thread([scheme] { g->builder.run(scheme); });
  SetTimer(g->hwnd, kTimer, 100, NULL);
  tick();
}

void start_reload() {
  g->reloading = true;
  set_busy(true);
  SetWindowTextW(g->reload_status, L"正在重新加载…");
  g->worker = std::thread([] { g->builder.reload(); });
  SetTimer(g->hwnd, kTimer, 100, NULL);
}

std::filesystem::path help_path() {
  return WeaselSharedDataPath() / L"help.html";
}

void build() {
  RECT rc;
  GetClientRect(g->hwnd, &rc);
  g->tab = CreateWindowExW(0, WC_TABCONTROLW, L"",
                           WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS, g->px(8),
                           g->px(8), rc.right - g->px(16),
                           rc.bottom - g->px(16), g->hwnd,
                           (HMENU)(INT_PTR)IDC_TAB, GetModuleHandle(NULL), NULL);
  SendMessageW(g->tab, WM_SETFONT, (WPARAM)g->font, TRUE);
  const wchar_t* titles[kPageCount] = {L"输入方式", L"选项", L"外观",
                                       L"模型", L"使用说明", L"高级"};
  for (int i = 0; i < kPageCount; ++i) {
    TCITEMW item = {TCIF_TEXT};
    item.pszText = (LPWSTR)titles[i];
    TabCtrl_InsertItem(g->tab, i, &item);
  }

  const int x = 28, top = 48, w = 460;

  // 输入方式
  label(kLayoutPage, L"选你习惯的打法，马上生效。", x, top, w);
  const wchar_t* layout_names[] = {L"自然码双拼", L"小鹤双拼", L"微软双拼",
                                   L"搜狗双拼", L"全拼"};
  for (size_t i = 0; i < std::size(nova::kLayouts); ++i)
    g->layouts[i] =
        add(kLayoutPage, L"BUTTON", layout_names[i],
            BS_AUTORADIOBUTTON | WS_TABSTOP | (i == 0 ? WS_GROUP : 0), x + 8,
            top + 32 + (int)i * 28, 240, 24, IDC_LAYOUT + (int)i);
  label(kLayoutPage,
        L"托盘菜单「输入方式」里也能换。全拼可以只打声母，也会自动纠正常见的打错键。",
        x, top + 32 + 5 * 28 + 12, w, 40);
  g->automatic_suggestions = add(kLayoutPage, L"BUTTON", L"自动显示新增备选",
      BS_AUTOCHECKBOX | WS_TABSTOP, x, top + 234, w, 24, IDC_AUTO_SUGGESTIONS);
  label(kLayoutPage, L"停顿时间", x + 8, top + 276, 96);
  g->suggestion_delay = add(kLayoutPage, TRACKBAR_CLASSW, L"",
      TBS_HORZ | TBS_AUTOTICKS | WS_TABSTOP,
      x + 108, top + 264, 260, 40, IDC_SUGGESTION_DELAY);
  SendMessageW(g->suggestion_delay, TBM_SETRANGE, TRUE, MAKELPARAM(0, 50));
  SendMessageW(g->suggestion_delay, TBM_SETTICFREQ, 10, 0);
  SendMessageW(g->suggestion_delay, TBM_SETLINESIZE, 0, 1);
  SendMessageW(g->suggestion_delay, TBM_SETPAGESIZE, 0, 5);
  g->suggestion_delay_value = label(kLayoutPage, L"", x + 378, top + 276, 80);
  label(kLayoutPage, L"0 秒", x + 112, top + 305, 64);
  label(kLayoutPage, L"5 秒", x + 338, top + 305, 64);
  label(kLayoutPage,
        L"停下打字后显示新增的简拼、纠错及缩写备选，0 秒立即显示。"
        L"关闭自动显示后，点击词块或用 Tab 选词时才提供。"
        L"普通候选和云联想不受影响。",
        x, top + 338, w, 66);

  // 选项
  // 通用开关之后是全拼补全和模糊音。
  const wchar_t* toggle_names[] = {
      L"全角字符",
      L"中文状态下用英文标点",
      L"中英混输：英文整词、常用缩写及缩写记忆",
      L"云联想（发送未选定部分的全拼及英文原串，默认关）",
      L"双拼简拼：声母也参与整词解码",
      L"双拼邻键纠错：提供相邻键误按的备选",
      L"双拼顺序纠错：提供相邻字母颠倒的备选",
      L"全拼补全：没打完也出候选",
      L"模糊音：平翘舌（zh/z、ch/c、sh/s）",
      L"模糊音：前后鼻音（an/ang、en/eng、in/ing、ian/iang、uan/uang）",
      L"模糊音：n/l",
      L"模糊音：f/h",
      L"模糊音：r/l"};
  static_assert(std::size(toggle_names) == std::size(nova::kToggles));
  int y = top;
  for (size_t i = 0; i < std::size(nova::kToggles); ++i) {
    if (i == 7) {
      y += 6;
      label(kOptionsPage, L"全拼（只在全拼下生效，默认关）", x, y, w, 20, true);
      y += 24;
    }
    g->toggles[i] = add(kOptionsPage, L"BUTTON", toggle_names[i],
                        BS_AUTOCHECKBOX | WS_TABSTOP, x + (i >= 7 ? 8 : 0), y,
                        w - 8, 24, IDC_TOGGLE + (int)i);
    y += 24;
    if (i == 3) {
      label(kOptionsPage,L"云拼音引擎",x+8,y+4,100);
      g->cloud_engine=add(kOptionsPage,WC_COMBOBOXW,L"",CBS_DROPDOWNLIST|WS_VSCROLL|WS_TABSTOP,x+116,y,220,100,IDC_CLOUD_ENGINE);
      ComboBox_AddString(g->cloud_engine,L"百度");
      ComboBox_AddString(g->cloud_engine,L"搜狗");
      ComboBox_AddString(g->cloud_engine,L"Bing（搜索联想）");
      ComboBox_SetCurSel(g->cloud_engine,nova::cloud_engine());
      y+=30;
      g->cloud_status=label(kOptionsPage,L"",x+8,y,w-8,34);
      y+=34;
      cloud_status();
      SetTimer(g->hwnd,kCloudTimer,1000,nullptr);
    }
  }
  // 候选里的光标移动：每个动作一个下拉框，两列。两个动作不能用同一组键，选了被占着的会退回去并提示。
  y += 8;
  label(kOptionsPage, L"候选里的光标移动", x, y, w, 20, true);
  y += 24;
  for (size_t i = 0; i < std::size(nova::kHotkeys); ++i) {
    const auto& a = nova::kHotkeys[i];
    const int cx = x + (int)(i % 2) * 235, cy = y + (int)(i / 2) * 48;
    label(kOptionsPage, a.name, cx, cy, 225, 18);
    g->hotkeys[i] = add(kOptionsPage, WC_COMBOBOXW, L"",
                        CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, cx, cy + 18,
                        225, 160, IDC_HOTKEY + (int)i);
    for (size_t k = 0; k < a.preset_count; ++k)
      ComboBox_AddString(g->hotkeys[i], a.presets[k].name);
  }
  y += 2 * 48;
  g->hotkey_status = label(kOptionsPage, L"", x, y, w, 18);
  y += 20;
  y += 12;
  label(kOptionsPage, L"辅助码", x, y, w, 20, true);
  label(kOptionsPage,
        L"打完拼音后，按住 Shift 打两个大写字母，按字形筛字。"
        L"换辅助码要在本机重新编译词库，约一分钟，期间照常打字。",
        x, y + 24, w, 40);
  y += 70;
  for (int i = 0; i < nova_aux::kSchemeCount; ++i)
    g->aux[i] = add(kOptionsPage, L"BUTTON", nova_aux::kSchemes[i].name,
                    BS_AUTORADIOBUTTON | WS_TABSTOP | (i == 0 ? WS_GROUP : 0),
                    x + 8 + i * 140, y, 130, 24, IDC_AUX + i);
  y += 36;
  g->progress = add(kOptionsPage, PROGRESS_CLASSW, L"", PBS_SMOOTH, x, y, w, 14);
  SendMessageW(g->progress, PBM_SETRANGE32, 0, 1000);
  y += 22;
  for (int i = 0; i < nova_aux::kStageCount; ++i)
    g->stages[i] = label(kOptionsPage, nova_aux::kStages[i], x + 8 + (i % 3) * 150,
                         y + (i / 3) * 22, 145);
  y += 50;
  g->status = label(kOptionsPage, L"", x, y, w, 40);

  // 外观：主题选择和编辑器，见 NovaThemeUI.cpp。
  nova_theme_ui::Fonts fonts;
  fonts.normal = g->font;
  fonts.bold = g->bold;
  fonts.dpi = g->dpi;
  nova_theme_ui::BuildPage(g->hwnd, fonts, x, top, w,
                           &g->pages[kAppearancePage]);

  label(kModelPage, L"内置模型", x, top, w, 20, true);
  label(kModelPage, L"推理设备", x, top + 35, 90);
  g->model_device = add(kModelPage, WC_COMBOBOXW, L"",
                        CBS_DROPDOWNLIST | WS_TABSTOP, x + 94, top + 31,
                        220, 100);
  ComboBox_AddString(g->model_device, L"CPU");
  ComboBox_AddString(g->model_device, L"GPU（Vulkan）");
  ComboBox_SetCurSel(g->model_device, nova::model_gpu() ? 1 : 0);
  add(kModelPage, L"BUTTON", L"重载内置模型", BS_PUSHBUTTON | WS_TABSTOP,
      x, top + 72, 128, 30, IDC_MODEL_RELOAD);
  g->model_status = label(kModelPage, model_status_message(nova::model_status()),
                          x, top + 110, w, 34);

  label(kModelPage, L"自定义模型（待办）", x, top + 170, w, 20, true);
  label(kModelPage, L"模型路径列表", x, top + 200, w);
  add(kModelPage, L"LISTBOX", L"", WS_DISABLED | WS_BORDER | LBS_NOINTEGRALHEIGHT,
      x, top + 222, w, 120);
  label(kModelPage, L"GGUF 文件路径", x, top + 354, w);
  add(kModelPage, L"EDIT", L"", WS_DISABLED | WS_BORDER | ES_AUTOHSCROLL,
      x, top + 376, w - 98, 25);
  add(kModelPage, L"BUTTON", L"浏览…", WS_DISABLED | BS_PUSHBUTTON,
      x + w - 88, top + 376, 88, 25);
  add(kModelPage, L"BUTTON", L"添加", WS_DISABLED | BS_PUSHBUTTON,
      x, top + 413, 76, 28);
  add(kModelPage, L"BUTTON", L"保存修改", WS_DISABLED | BS_PUSHBUTTON,
      x + 86, top + 413, 94, 28);
  add(kModelPage, L"BUTTON", L"从列表移除", WS_DISABLED | BS_PUSHBUTTON,
      x + 190, top + 413, 112, 28);
  add(kModelPage, L"BUTTON", L"重载所选模型", WS_DISABLED | BS_PUSHBUTTON,
      x, top + 455, 128, 30);

  // 使用说明：用系统自带的网页控件显示安装目录里的 help.html。
  const std::wstring url = L"file:///" + help_path().wstring();
  g->help = add(kHelpPage, L"AtlAxWin", url.c_str(), WS_VSCROLL, 16, 40,
                MulDiv(rc.right, 96, g->dpi) - 32,
                MulDiv(rc.bottom, 96, g->dpi) - 90);
  add(kHelpPage, L"BUTTON", L"在浏览器里打开", BS_PUSHBUTTON | WS_TABSTOP,
      16, MulDiv(rc.bottom, 96, g->dpi) - 44, 140, 28, IDC_OPEN_HELP);

  // 高级
  label(kAdvancedPage,
        L"一般设置都在前两页。想细调的话，可以用编辑器打开设置文件夹里的 "
        L"nova.custom.yaml，改完点「重新加载设置」。",
        x, top, w, 40);
  add(kAdvancedPage, L"BUTTON", L"打开设置文件夹", BS_PUSHBUTTON | WS_TABSTOP,
      x, top + 52, 160, 30, IDC_OPEN_DIR);
  g->reload = add(kAdvancedPage, L"BUTTON", L"重新加载设置",
                  BS_PUSHBUTTON | WS_TABSTOP, x + 172, top + 52, 160, 30,
                  IDC_RELOAD);
  g->reload_status = label(kAdvancedPage, L"", x, top + 96, w, 40);

  // 反馈问题：导出日志（NovaLogExport.cpp）。
  label(kAdvancedPage,
        L"出了问题可以导出日志：把最近 7 天的日志和系统信息（版本、显示器、"
        L"各项设置）打成一个 zip 放到桌面，提 GitHub issue 时附上。"
        L"日志里出现的词、用户目录路径和机器名会被抹掉；用户词库和打过的字"
        L"不导出。发之前可以先解压看一遍。",
        x, top + 156, w, 64);
  add(kAdvancedPage, L"BUTTON", L"导出日志", BS_PUSHBUTTON | WS_TABSTOP, x,
      top + 228, 160, 30, IDC_EXPORT_LOGS);
  g->export_status = label(kAdvancedPage, L"", x, top + 272, w, 60);

  sync_from_registry();
  show_page(kLayoutPage);
}

LRESULT CALLBACK proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
  switch (msg) {
    case WM_NOTIFY: {
      const NMHDR* n = (const NMHDR*)lp;
      if (n->idFrom == IDC_TAB && n->code == TCN_SELCHANGE)
        show_page(TabCtrl_GetCurSel(g->tab));
      break;
    }
    case WM_COMMAND: {
      if (nova_theme_ui::OnCommand(hwnd, wp, lp))
        return 0;
      const int id = LOWORD(wp);
      if (id == IDC_AUTO_SUGGESTIONS && HIWORD(wp) == BN_CLICKED) {
        nova::set_automatic_suggestions(Button_GetCheck(g->automatic_suggestions) == BST_CHECKED);
        suggestion_controls();
        notify_server();
        return 0;
      }
      if(id==IDC_CLOUD_ENGINE && HIWORD(wp)==CBN_SELCHANGE) {
        nova::set_cloud_engine(ComboBox_GetCurSel(g->cloud_engine));
        notify_server();return 0;
      }
      if (id >= IDC_HOTKEY &&
          id < IDC_HOTKEY + (int)std::size(nova::kHotkeys)) {
        if (HIWORD(wp) != CBN_SELCHANGE)
          break;
        const auto& a = nova::kHotkeys[id - IDC_HOTKEY];
        const int sel = ComboBox_GetCurSel((HWND)lp);
        if (sel < 0)
          break;
        if (const auto* other = nova::set_hotkey(a, (size_t)sel)) {
          const std::wstring msg = std::wstring(L"「") + a.presets[sel].name +
                                   L"」已经用于「" + other->name +
                                   L"」，先给那一项换一组键。";
          SetWindowTextW(g->hotkey_status, msg.c_str());
          ComboBox_SetCurSel((HWND)lp, (int)nova::hotkey(a));
        } else {
          SetWindowTextW(g->hotkey_status, L"");
          notify_server();
        }
        return 0;
      }
      if (HIWORD(wp) != BN_CLICKED)
        break;
      if (id >= IDC_LAYOUT && id < IDC_LAYOUT + (int)std::size(nova::kLayouts)) {
        nova::set_layout(nova::kLayouts[id - IDC_LAYOUT].key);
        notify_server();
      } else if (id >= IDC_TOGGLE &&
                 id < IDC_TOGGLE + (int)std::size(nova::kToggles)) {
        const auto& t = nova::kToggles[id - IDC_TOGGLE];
        nova::set_toggle(t, Button_GetCheck((HWND)lp) == BST_CHECKED);
        notify_server();
      } else if (id >= IDC_AUX && id < IDC_AUX + nova_aux::kSchemeCount) {
        if (!g->builder.running())
          start_aux(id - IDC_AUX);
      } else if (id == IDC_OPEN_DIR) {
        ShellExecuteW(NULL, L"open", WeaselUserDataPath().c_str(), NULL, NULL,
                      SW_SHOWNORMAL);
      } else if (id == IDC_MODEL_RELOAD) {
        reload_model();
      } else if (id == IDC_RELOAD) {
        if (!g->builder.running())
          start_reload();
      } else if (id == IDC_EXPORT_LOGS) {
        // 日志一般几百 KB，直接在界面线程做，不到一秒。
        SetCursor(LoadCursor(NULL, IDC_WAIT));
        const auto r = nova_log_export::Export();
        SetWindowTextW(g->export_status, nova_log_export::Message(r).c_str());
        if (r.ok)
          nova_log_export::Reveal(r.zip);
      } else if (id == IDC_OPEN_HELP) {
        ShellExecuteW(NULL, L"open", help_path().c_str(), NULL, NULL,
                      SW_SHOWNORMAL);
      }
      return 0;
    }
    case WM_HSCROLL:
      if ((HWND)lp == g->suggestion_delay) {
        suggestion_controls();
        if (LOWORD(wp) != TB_THUMBTRACK) {
          nova::set_suggestion_delay_ms((DWORD)SendMessageW(g->suggestion_delay, TBM_GETPOS, 0, 0) * 100);
          notify_server();
        }
        return 0;
      }
      break;
    case WM_TIMER:
      if (wp == kCloudTimer) cloud_status();
      if (wp == kTimer)
        tick();
      if (wp == kModelTimer) {
        const auto status = nova::model_status();
        SetWindowTextW(g->model_status, model_status_message(status));
        if (status != nova::ModelStatus::Loading && status != nova::ModelStatus::Waiting)
          KillTimer(g->hwnd, kModelTimer);
      }
      return 0;
    case WM_CTLCOLORSTATIC:
    case WM_CTLCOLORBTN: {
      // 标签放在 Tab 控件上面，用 Tab 页的白底。
      HDC dc = (HDC)wp;
      if (!IsWindowEnabled((HWND)lp)) {
        SetTextColor(dc, GetSysColor(COLOR_GRAYTEXT));
        SetBkColor(dc, GetSysColor(COLOR_3DFACE));
        return (LRESULT)GetSysColorBrush(COLOR_3DFACE);
      }
      SetBkMode(dc, TRANSPARENT);
      return (LRESULT)GetSysColorBrush(COLOR_WINDOW);
    }
    case WM_CTLCOLORLISTBOX:
      if (!IsWindowEnabled((HWND)lp)) {
        SetBkColor((HDC)wp, GetSysColor(COLOR_3DFACE));
        return (LRESULT)GetSysColorBrush(COLOR_3DFACE);
      }
      break;
    case WM_CLOSE:
      if (g->builder.running()) {
        MessageBoxW(hwnd, L"词库还在编译，编好以后再关闭窗口。", L"Nova 星语",
                    MB_OK | MB_ICONINFORMATION);
        return 0;
      }
      DestroyWindow(hwnd);
      return 0;
    case WM_DESTROY:
      PostQuitMessage(0);
      return 0;
  }
  return DefWindowProcW(hwnd, msg, wp, lp);
}

}  // namespace

bool ActivateNovaSettings() {
  HWND w = FindWindowW(kClass, NULL);
  if (!w)
    return false;
  if (IsIconic(w))
    ShowWindow(w, SW_RESTORE);
  SetForegroundWindow(w);
  return true;
}

int ShowNovaSettings() {
  AtlAxWinInit();
  INITCOMMONCONTROLSEX icc = {sizeof(icc),
                              ICC_TAB_CLASSES | ICC_PROGRESS_CLASS | ICC_BAR_CLASSES |
                                  ICC_STANDARD_CLASSES};
  InitCommonControlsEx(&icc);

  HINSTANCE inst = GetModuleHandle(NULL);
  WNDCLASSEXW wc = {sizeof(wc)};
  wc.lpfnWndProc = proc;
  wc.hInstance = inst;
  wc.hCursor = LoadCursor(NULL, IDC_ARROW);
  wc.hbrBackground = GetSysColorBrush(COLOR_BTNFACE);
  wc.lpszClassName = kClass;
  wc.hIcon = LoadIcon(inst, MAKEINTRESOURCE(IDI_DEPLOY));
  RegisterClassExW(&wc);
  nova_theme_ui::Register(inst);

  auto window = std::make_unique<Window>();
  g = window.get();
  {
    HDC sdc = GetDC(NULL);
    g->dpi = GetDeviceCaps(sdc, LOGPIXELSY);
    ReleaseDC(NULL, sdc);
  }

  LOGFONTW lf = {};
  lf.lfHeight = -MulDiv(9, g->dpi, 72);
  lf.lfQuality = CLEARTYPE_QUALITY;
  wcscpy_s(lf.lfFaceName, L"Microsoft YaHei UI");
  g->font = CreateFontIndirectW(&lf);
  lf.lfWeight = FW_BOLD;
  g->bold = CreateFontIndirectW(&lf);

  RECT r = {0, 0, g->px(540), g->px(850)};
  const DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
  AdjustWindowRectEx(&r, style, FALSE, 0);
  g->hwnd = CreateWindowExW(0, kClass, L"Nova 星语 设置", style, CW_USEDEFAULT,
                            CW_USEDEFAULT, r.right - r.left, r.bottom - r.top,
                            NULL, NULL, inst, NULL);
  if (!g->hwnd)
    return 1;
  build();
  ShowWindow(g->hwnd, SW_SHOW);
  SetForegroundWindow(g->hwnd);

  MSG msg;
  while (GetMessageW(&msg, NULL, 0, 0) > 0) {
    if (nova_theme_ui::PreTranslate(&msg))
      continue;
    if (IsDialogMessageW(g->hwnd, &msg))
      continue;
    TranslateMessage(&msg);
    DispatchMessageW(&msg);
  }
  if (g->worker.joinable())
    g->worker.join();
  DeleteObject(g->font);
  DeleteObject(g->bold);
  g = nullptr;
  return 0;
}
