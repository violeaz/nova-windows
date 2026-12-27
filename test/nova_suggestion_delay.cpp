// Actual handler + Lua + idle notifications, using a private registry/profile.
// No installed IME settings, synthetic input, or user apps.
#include <windows.h>
#include <algorithm>
#include <filesystem>
#include <string>
#include <cassert>
#include <cstdio>
#include <sstream>
#include <functional>
#include <RimeWithWeasel.h>
#include <NovaOptions.h>
#include <KeyEvent.h>
#include <WeaselConstants.h>
#include <ResponseParser.h>

static std::function<void()> notify;
static LRESULT CALLBACK WindowProc(HWND w, UINT m, WPARAM a, LPARAM b) {
  if (m == WM_NOVA_CANDIDATES_READY) { if (notify) notify(); return 0; }
  return DefWindowProcW(w, m, a, b);
}
static std::filesystem::path shared, profile;
std::filesystem::path WeaselSharedDataPath() { return shared; }
std::filesystem::path WeaselUserDataPath() { return profile; }
std::string GetCustomResource(const char*, const char*) { return {}; }

// Decode the same response as the TSF client. Nova serializes the first
// candidate as a series of word blocks, not as a continuous string.
static std::wstring candidate_tree(std::wstring response) {
  weasel::Context context;
  weasel::ResponseParser parser(nullptr, &context);
  assert(parser(response.data(), static_cast<UINT>(response.size())));
  assert(context.nova.has_tree);
  return context.nova.tree;
}

static std::wstring primary(const std::wstring& response) {
  std::wistringstream tree(candidate_tree(response));
  std::wstring row, result;
  while (std::getline(tree, row)) {
    std::wistringstream fields(row);
    std::wstring field;
    for (int column = 0; column < 5; ++column)
      assert(std::getline(fields, field, L'\t'));
    result += field.substr(0, field.find(L'\x1f'));
  }
  return result;
}

int wmain(int argc, wchar_t** argv) {
  _set_error_mode(_OUT_TO_STDERR);
  assert(argc == 3);
  shared = std::filesystem::absolute(argv[1]) / L"nova-data";
  profile = std::filesystem::absolute(argv[2]);
  assert(!std::filesystem::exists(profile));
  std::filesystem::create_directories(profile);

  const auto key = L"Software\\NovaDelayTest-" + std::to_wstring(GetCurrentProcessId());
  HKEY isolated = nullptr, settings = nullptr;
  DWORD disposition = 0;
  assert(RegCreateKeyExW(HKEY_CURRENT_USER, key.c_str(), 0, nullptr, REG_OPTION_VOLATILE,
                        KEY_ALL_ACCESS, nullptr, &isolated, &disposition) == ERROR_SUCCESS);
  assert(disposition == REG_CREATED_NEW_KEY);
  assert(RegOverridePredefKey(HKEY_CURRENT_USER, isolated) == ERROR_SUCCESS);
  assert(RegCreateKeyExW(HKEY_CURRENT_USER, nova::kPluginsEnabledKey, 0, nullptr, REG_OPTION_VOLATILE,
                        KEY_ALL_ACCESS, nullptr, &settings, nullptr) == ERROR_SUCCESS);
  RegCloseKey(settings);
  assert(nova::suggestion_delay_ms() == 0);
  assert(nova::automatic_suggestions());
  nova::set_suggestion_delay_ms(5001); assert(nova::suggestion_delay_ms() == 5000);
  nova::set_suggestion_delay_ms(0);
  DWORD enabled = 1, off = 0;
  for (auto name : {L"NovaShuangpinPartial", L"NovaShuangpinNeighbor", L"NovaShuangpinTranspose"})
    RegSetKeyValueW(HKEY_CURRENT_USER, WEASEL_REG_KEY, name, REG_DWORD, &enabled, sizeof(enabled));
  for (auto name : {L"NovaModelGpu"})
    RegSetKeyValueW(HKEY_CURRENT_USER, WEASEL_REG_KEY, name, REG_DWORD, &off, sizeof(off));
  nova::set_layout(L"flypy");
  {
    weasel::UI ui;
    RimeWithWeaselHandler handler(&ui);
    handler.Initialize();
    WNDCLASSW cls = {};
    cls.hInstance = GetModuleHandleW(nullptr); cls.lpszClassName = L"Nova.DelayTest"; cls.lpfnWndProc = WindowProc;
    assert(RegisterClassW(&cls));
    HWND window = CreateWindowExW(0, cls.lpszClassName, L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, cls.hInstance, nullptr);
    assert(window);
    wchar_t info[WEASEL_IPC_BUFFER_LENGTH] = {};
    const auto metadata = L"session.client_app=nova-delay-test.exe\nsession.notification_window=" +
        std::to_wstring(reinterpret_cast<UINT_PTR>(window)) + L"\n.\n";
    wcscpy_s(info, metadata.c_str());
    auto session = handler.AddSession(info);
    assert(session);
    std::wstring response, notified;
    unsigned notifications = 0;
    auto eat = [&](const std::wstring& line) { response += line + L"\n"; return true; };
    notify = [&] {
      ++notifications; notified.clear();
      assert(handler.NovaAction(weasel::NOVA_ACT_REFRESH, 0, session,
          [&](const std::wstring& line) { notified += line + L"\n"; return true; }));
      weasel::Context context;
      weasel::Status status;
      weasel::UIStyle style;
      weasel::ResponseParser parser(nullptr, &context, &status, nullptr, &style);
      assert(parser(notified.data(), static_cast<UINT>(notified.size())));
    };
    auto keypress = [&](int key, int mask = 0) {
      response.clear(); handler.ProcessKeyEvent(weasel::KeyEvent(key, mask), session, eat);
    };
    auto type = [&](const char* raw) { for (const char* c = raw; *c; ++c) keypress(*c); };
    auto poll = [&](unsigned ms) {
      const auto until = GetTickCount64() + ms;
      do {
        handler.PollBackgroundTasks();
        MSG message;
        while (PeekMessageW(&message, window, 0, 0, PM_REMOVE)) DispatchMessageW(&message);
        Sleep(10);
      } while (GetTickCount64() < until);
    };
    auto reset = [&](DWORD delay) {
      handler.ClearComposition(session);
      nova::set_suggestion_delay_ms(delay); handler.NovaOptionsChanged();
      notifications = 0; notified.clear(); response.clear();
    };
    auto extra = [](const std::wstring& text) {
      return text.find(L"\x1fn\x1f") != text.npos ||
             text.find(L"\x1fs\x1f") != text.npos || text.find(L"\x1f" L"e\x1f") != text.npos;
    };
    // The sp-mixed keymap owns partial syllables. Its ordinary alternatives
    // must already be visible before the spelling/acronym deadline.
    poll(500);
    reset(5000); type("jxg");
    assert(primary(response) == L"价格" && response.find(L"架构\x1f") != response.npos);
    assert(!extra(response));
    keypress(' '); assert(response.find(L"commit=价格") != response.npos);
    poll(160); assert(notifications == 0);

    const auto acronym = L"UI\x1f" L"e\x1f";
    reset(0); type("ui"); assert(response.find(acronym) != response.npos);
    poll(120); assert(notifications == 0);
    reset(100); type("ui"); assert(!extra(response));
    poll(40); assert(notifications == 0);
    poll(120); assert(notifications == 1 && notified.find(acronym) != notified.npos);

    // Each content edit restarts the idle interval; key-up does not.
    reset(1000); type("u"); poll(550); type("i");
    poll(550); assert(!extra(response) && notifications == 0);
    keypress('i', 0x4000); poll(550);
    assert(notifications == 1 && notified.find(acronym) != notified.npos);
    keypress(0xff08); assert(!extra(response)); type("i");
    poll(550); assert(notifications == 1); poll(550); assert(notifications == 2);

    // Maximum delay still shows the local first result immediately.
    reset(5000); type("ui");
    const auto first = primary(response);
    assert(!extra(response) && !first.empty() && first != L"UI");
    poll(4500); assert(notifications == 0); keypress('i', 0x4000);
    poll(650); assert(notifications == 1 && notified.find(acronym) != notified.npos);
    assert(primary(notified) == first);

    // Ordinary ambiguity in a complete sentence is never gated.
    const auto sentence = "putsuurujuzidevexphzxrykbuuzykxl";
    reset(5000); type(sentence);
    assert(primary(response) == L"普通输入句子的这些候选应不受影响");
    assert(response.find(L"手\x1f") != response.npos && !extra(response));
    keypress(' '); assert(response.find(L"commit=普通输入句子的这些候选应不受影响") != response.npos);
    poll(100); assert(notifications == 0);
    reset(100); type(sentence);
    assert(response.find(L"手\x1f") != response.npos && !extra(response));
    poll(160);
    assert(primary(notified) == L"普通输入句子的这些候选应不受影响");
    assert(notified.find(L"手\x1f") != notified.npos && !extra(notified));

    // The migrated spelling plugin supplies a delayed, selectable correction.
    reset(100); type("nich"); assert(!extra(response));
    const auto exact = primary(response);
    poll(160); assert(notifications == 1);
    const auto tree = candidate_tree(notified);
    const auto corrected = tree.find(L"你好\x1fs\x1f");
    assert(corrected != tree.npos && primary(notified) == exact);
    // This correction spans a single block. Fields after the first five
    // are the numbered alternatives displayed by the client.
    assert(tree.find(L'\n') == tree.npos);
    const int label = static_cast<int>(std::count(
        tree.begin(), tree.begin() + corrected, L'\t')) - 4;
    assert(label >= 1 && label <= 9);
    keypress('0' + label); assert(response.find(L"commit=你好") != response.npos);
    reset(100); type("ui"); handler.ClearComposition(session);
    poll(160); assert(notifications == 0);
    reset(100); nova::set_layout(L"quanpin"); handler.NovaOptionsChanged();
    type("nihao"); assert(primary(response) == L"你好");
    poll(160); assert(notifications == 0);
    nova::set_layout(L"flypy"); handler.NovaOptionsChanged();

    // Context protects Chinese prefixes. Only explicit focus may offer AI.
    reset(100); type("hckeai"); assert(primary(response) == L"好可爱");
    poll(160); assert(primary(notified) == L"好可爱");
    // Context may produce independent neighboring-key alternatives.
    assert(notified.find(L"\x1f" L"e\x1f") == notified.npos);
    assert(notified.find(L"毫克AI") == notified.npos);
    response.clear(); assert(handler.NovaAction(weasel::NOVA_ACT_CURSOR, 6, session, eat));
    assert(response.find(L"AI\x1f" L"e\x1f" L"6\x1f" L"4") != response.npos);

    // Disable during composition: remove visible extras without another key.
    reset(0); type("ui"); assert(response.find(acronym) != response.npos);
    nova::set_automatic_suggestions(false); handler.NovaOptionsChanged(); poll(80);
    assert(!nova::automatic_suggestions() && notifications == 1 && !extra(notified));
    const auto after_disable = notifications; poll(180);
    assert(notifications == after_disable);
    reset(100); type("jxg");
    assert(response.find(L"架构\x1f") != response.npos);
    reset(100); type("ui"); poll(180);
    assert(!extra(response) && notifications == 0);
    response.clear(); assert(handler.NovaAction(weasel::NOVA_ACT_CURSOR, 2, session, eat));
    assert(response.find(acronym) != response.npos);
    reset(100); type(sentence);
    assert(response.find(L"手\x1f") != response.npos);
    poll(160); assert(notifications == 0);
    // Enabling again starts the selected idle interval for the active input.
    reset(100); type("ui");
    nova::set_automatic_suggestions(true); handler.NovaOptionsChanged(); poll(40);
    assert(notifications == 1 && !extra(notified));
    poll(120); assert(notifications == 2 && notified.find(acronym) != notified.npos);

    // Focus loss and session removal cannot resurrect an old composition.
    reset(100); type("ui"); handler.FocusOut(0, session);
    poll(160); assert(notifications == 0);
    handler.FocusIn(0, session); poll(160);
    assert(notifications == 1 && notified.find(acronym) != notified.npos);
    reset(100); type("jxg"); keypress('1');
    assert(response.find(L"commit=架构") != response.npos);
    reset(100); type("ui"); handler.RemoveSession(session);
    poll(160); assert(notifications == 0);
    notify = {}; DestroyWindow(window); handler.Finalize();
    puts("PASS idle suggestions: 0/0.1/1/5s, acronyms, auto/manual toggle, immediate settings refresh, ordinary candidates, Space, typing/cancel/focus guards");
  }
  RegOverridePredefKey(HKEY_CURRENT_USER, nullptr);
  RegCloseKey(isolated);
  RegDeleteTreeW(HKEY_CURRENT_USER, key.c_str());
}
