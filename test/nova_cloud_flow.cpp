// Exercise the actual server handler, Lua engine and HTTPS worker together.
// Uses a private registry subtree and fresh data directory, never the user's IME.
#include <windows.h>
#include <algorithm>
#include <filesystem>
#include <string>
#include <cassert>
#include <cstdio>
#include <RimeWithWeasel.h>
#include <KeyEvent.h>
#include <WeaselConstants.h>
#include <functional>
#include <WeaselUtility.h>
#include <sstream>
#include <vector>
static std::function<void()> notification;
static LRESULT CALLBACK NotifyWindow(HWND window, UINT message, WPARAM w, LPARAM l) {
  if (message == WM_NOVA_CLOUD_RESULT) { if (notification) notification(); return 0; }
  return DefWindowProcW(window, message, w, l);
}

static std::filesystem::path shared, profile;
std::filesystem::path WeaselSharedDataPath() { return shared; }
std::filesystem::path WeaselUserDataPath() { return profile; }
std::string GetCustomResource(const char*, const char*) { return {}; }

DWORD diagnostic(const wchar_t* name) {
  DWORD value = 0, size = sizeof(value);
  assert(RegGetValueW(HKEY_CURRENT_USER, WEASEL_REG_KEY, name,
                     RRF_RT_REG_DWORD, nullptr, &value, &size) == ERROR_SUCCESS);
  return value;
}

static std::vector<std::vector<std::wstring>> tree_rows(const std::wstring& response) {
  const std::wstring prefix=L"ctx.nova.tree=";
  auto begin=response.find(prefix);assert(begin!=std::wstring::npos);begin+=prefix.size();
  const auto tree=unescape_string(response.substr(begin,response.find(L'\n',begin)-begin));
  std::wistringstream lines(tree);std::wstring line;
  std::vector<std::vector<std::wstring>> rows;
  while(std::getline(lines,line)) {
    std::wistringstream fields(line);std::wstring field;std::vector<std::wstring> row;
    while(std::getline(fields,field,L'\t')) row.push_back(field);
    assert(row.size()>=5);rows.push_back(std::move(row));
  }
  return rows;
}

static std::wstring local_text(const std::wstring& response) {
  std::wstring result;
  for(const auto& row:tree_rows(response)) result+=row[4].substr(0,row[4].find(L'\x1f'));
  return result;
}

int wmain(int argc, wchar_t** argv) {
  assert(argc == 3 || argc == 4);
  shared = std::filesystem::absolute(argv[1]) / L"nova-data";
  profile = std::filesystem::absolute(argv[2]);
  assert(!std::filesystem::exists(profile));
  std::filesystem::create_directories(profile);
  std::filesystem::copy(shared / L"build", profile / L"build",
                        std::filesystem::copy_options::recursive);
  const auto key = L"Software\\NovaCloudTest-" + std::to_wstring(GetCurrentProcessId());
  HKEY isolated = nullptr;
  assert(RegCreateKeyExW(HKEY_CURRENT_USER, key.c_str(), 0, nullptr,
                        REG_OPTION_VOLATILE, KEY_ALL_ACCESS, nullptr, &isolated, nullptr) == ERROR_SUCCESS);
  assert(RegOverridePredefKey(HKEY_CURRENT_USER, isolated) == ERROR_SUCCESS);
  HKEY settings = nullptr;
  assert(RegCreateKeyExW(HKEY_CURRENT_USER, WEASEL_REG_KEY, 0, nullptr,
                        REG_OPTION_VOLATILE, KEY_ALL_ACCESS, nullptr, &settings, nullptr) == ERROR_SUCCESS);
  RegCloseKey(settings);
  DWORD enabled = 1, cpu = 0, engine = argc == 4 ? 2 : 1;
  RegSetKeyValueW(HKEY_CURRENT_USER, WEASEL_REG_KEY, L"NovaCloudPinyin", REG_DWORD, &enabled, sizeof(enabled));
  RegSetKeyValueW(HKEY_CURRENT_USER, WEASEL_REG_KEY, L"NovaCloudEngine", REG_DWORD, &engine, sizeof(engine));
  RegSetKeyValueW(HKEY_CURRENT_USER, WEASEL_REG_KEY, L"NovaModelGpu", REG_DWORD, &cpu, sizeof(cpu));
  const wchar_t layout[] = L"flypy";
  RegSetKeyValueW(HKEY_CURRENT_USER, WEASEL_REG_KEY, L"NovaLayout", REG_SZ, layout, sizeof(layout));
  {
    weasel::UI ui;
    RimeWithWeaselHandler handler(&ui);
    handler.Initialize();
    WNDCLASSW cls = {};
    cls.hInstance = GetModuleHandleW(nullptr); cls.lpszClassName = L"Nova.CloudTest"; cls.lpfnWndProc = NotifyWindow;
    assert(RegisterClassW(&cls));
    HWND window = CreateWindowExW(0, cls.lpszClassName, L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, cls.hInstance, nullptr);
    assert(window);
    wchar_t info[WEASEL_IPC_BUFFER_LENGTH] = {};
    const auto metadata = L"session.client_app=nova-cloud-test.exe\nsession.notification_window=" +
        std::to_wstring(reinterpret_cast<UINT_PTR>(window)) + L"\n.\n";
    wcscpy_s(info, metadata.c_str());
    const auto session = handler.AddSession(info);
    assert(session);
    std::wstring response;
    const auto eat = [&](std::wstring const& line) { response += line + L"\n"; return true; };
    std::wstring notified;
    unsigned notifications = 0;
    notification = [&] {
      ++notifications; notified.clear();
      assert(handler.NovaAction(weasel::NOVA_ACT_REFRESH, 0, session,
          [&](std::wstring const& line) { notified += line + L"\n"; return true; }));
    };
    const auto type = [&] {
      for (char c : std::string("hajiminjbwlvdz"))
        handler.ProcessKeyEvent(weasel::KeyEvent(c, 0), session, eat);
    };
    const auto poll = [&](int ticks) {
      for (int i=0; i<ticks; ++i) {
        handler.PollBackgroundTasks();
        MSG message;
        while (PeekMessageW(&message, window, 0, 0, PM_REMOVE)) DispatchMessageW(&message);
        Sleep(50);
      }
    };
    type(); poll(12);
    assert(diagnostic(L"NovaCloudRequests") == 0);
    assert(diagnostic(L"NovaCloudState") == 5);
    // All typing has finished. Only the deferred scope notification follows.
    assert(handler.NovaAction(weasel::NOVA_ACT_CLOUD_SCOPE, 8, session, eat));
    bool correction = false;
    for (int i=0; i<160 && !correction; ++i) {
      poll(1);
      if(notified.find(L"ctx.nova.tree=")!=std::wstring::npos)
        for(const auto& row:tree_rows(notified)) for(size_t j=5;j<row.size();++j)
          correction=correction || (row[j][0]>=0x3400 && row[j].find(L"\x1f" L"q\x1f")!=std::wstring::npos);
    }
    fprintf(stderr, "scope callback: requests=%lu state=%lu correction=%d\n",
           diagnostic(L"NovaCloudRequests"), diagnostic(L"NovaCloudState"), correction);
    assert(notifications >= 1);
    assert(correction && diagnostic(L"NovaCloudRequests") > 0);
    auto original=local_text(notified);
    for(const auto& row:tree_rows(notified)) {
      const auto flags=row[0].substr(0,row[0].find(L'a'));
      assert(flags.find(L'f')==std::wstring::npos); // idle overview, no word navigation
      for(size_t j=5;j<row.size();++j) if(row[j].find(L"\x1f" L"q\x1f")!=std::wstring::npos) {
        assert(flags.find(L'o')!=std::wstring::npos);
        if(row[j][0]>=0x3400) assert(row[j].find(L'\x1f')<=4); // local words, not the whole sentence
      }
    }
    handler.ProcessKeyEvent(weasel::KeyEvent('z', 0x4000 | weasel::kCloudPinyinAllowed), session, eat);
    poll(4);
    assert(notified.find(L"\x1f" L"q\x1f") != std::wstring::npos);
    assert(diagnostic(L"NovaCloudState") == 9);
    response.clear();
    handler.ProcessKeyEvent(weasel::KeyEvent(' ', weasel::kCloudPinyinAllowed), session, eat);
    assert(response.find(L"commit="+original)!=std::wstring::npos);
    notified.clear();
    type();
    assert(handler.NovaAction(weasel::NOVA_ACT_CLOUD_SCOPE, 8, session, eat));
    poll(5);
    for(int i=0;i<200 && diagnostic(L"NovaCloudState")!=9;++i) poll(1);
    assert(!notified.empty());
    int chosen_cloud=0,label_cloud=0;std::wstring chosen_word;
    for(const auto& row:tree_rows(notified)) {
      if(row[0].substr(0,row[0].find(L'a')).find(L'o')==std::wstring::npos) continue;
      for(size_t j=5;j<row.size();++j) {
        ++label_cloud;
        if(!chosen_cloud && row[j][0]>=0x3400 && row[j].find(L"\x1f" L"q\x1f")!=std::wstring::npos) {
          chosen_cloud=label_cloud;chosen_word=row[j].substr(0,row[j].find(L'\x1f'));
        }
      }
    }
    assert(chosen_cloud>0 && chosen_cloud<=9);
    response.clear();
    handler.ProcessKeyEvent(weasel::KeyEvent('0'+chosen_cloud,weasel::kCloudPinyinAllowed),session,eat);
    if(response.find(L"commit=")==std::wstring::npos) {
      const auto pinned=local_text(response);assert(pinned.find(chosen_word)!=std::wstring::npos);
      response.clear();handler.ProcessKeyEvent(weasel::KeyEvent(' ',weasel::kCloudPinyinAllowed),session,eat);
      assert(response.find(L"commit="+pinned)!=std::wstring::npos);
    } else assert(response.find(chosen_word)!=std::wstring::npos);
    puts("PASS idle overview notification, compact cloud words, local Space and numbered partial correction");
    for(char c:std::string("warudo")) handler.ProcessKeyEvent(weasel::KeyEvent(c,0),session,eat);
    assert(handler.NovaAction(weasel::NOVA_ACT_CLOUD_SCOPE,8,session,eat));
    notified.clear();
    for(int i=0;i<240 && notified.find(L"warudo\x1f" L"q")==std::wstring::npos;++i) poll(1);
    assert(notified.find(L"warudo\x1f" L"q")!=std::wstring::npos);
    const std::wstring prefix=L"ctx.nova.tree=";
    auto begin=notified.find(prefix);assert(begin!=std::wstring::npos);begin+=prefix.size();
    auto tree=unescape_string(notified.substr(begin,notified.find(L'\n',begin)-begin));
    std::wistringstream lines(tree);std::wstring line;int label=0,chosen=0;
    while(std::getline(lines,line)) {
      std::wistringstream fields(line);std::wstring field;std::vector<std::wstring> row;
      while(std::getline(fields,field,L'\t')) row.push_back(field);
      if(row.empty() || row[0].substr(0,row[0].find(L'a')).find(L'o')==std::wstring::npos) continue;
      for(size_t j=5;j<row.size();++j) {
        ++label;if(row[j].find(L"warudo\x1f" L"q")==0) chosen=label;
      }
    }
    assert(chosen>0 && chosen<=9);
    response.clear();handler.ProcessKeyEvent(weasel::KeyEvent('0'+chosen,weasel::kCloudPinyinAllowed),session,eat);
    assert(response.find(L"commit=warudo")!=std::wstring::npos);
    puts("PASS live Latin query -> exact raw word -> cloud mark -> numbered commit");
    type();
    assert(handler.NovaAction(weasel::NOVA_ACT_CLOUD_SCOPE, 8, session, eat));
    poll(5);
    for(int i=0;i<200 && diagnostic(L"NovaCloudState")<=2;++i) poll(1);
    assert(diagnostic(L"NovaCloudState")==8 || diagnostic(L"NovaCloudState")==9);
    assert(handler.NovaAction(weasel::NOVA_ACT_CLOUD_SCOPE, 6, session, eat));
    const auto requests = diagnostic(L"NovaCloudRequests");
    poll(5);
    assert(diagnostic(L"NovaCloudRequests") == requests && diagnostic(L"NovaCloudState") == 6);
    handler.FocusOut(0, session);
    assert(!handler.NovaAction(weasel::NOVA_ACT_CLOUD_SCOPE, 8, session, eat));
    poll(5);
    assert(diagnostic(L"NovaCloudRequests") == requests);
    notification = {};
    DestroyWindow(window);
    handler.RemoveSession(session);
    handler.Finalize();
    printf("PASS engine=%lu deferred scope -> full pinyin -> HTTPS -> numbered correction; display reasons, key-up, Space, private and stale focus\n",engine);
  }
  RegOverridePredefKey(HKEY_CURRENT_USER, nullptr);
  RegCloseKey(isolated);
  RegDeleteTreeW(HKEY_CURRENT_USER, key.c_str());
}
