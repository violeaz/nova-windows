#pragma once
// 插件在设置窗口里的一面：列出、开关、导入、删除。对应 Mac 版 sources/NovaPluginsView.swift 的 NovaPluginStore。
// 格式、校验见 include/NovaPlugins.h；开关、迁移存在注册表（include/NovaOptions.h）。
//
// 内置插件在 <安装目录>\data\plugins\（rime 的共享目录，lua 找不到 nova_layout_dir 时也在这里找），
// 用户插件在用户目录的 plugins\（%APPDATA%\Nova\plugins，跟着 RimeUserDir 走）。
#include <NovaPlugins.h>
#include <filesystem>
#include <string>
#include <vector>

namespace nova_store {

std::filesystem::path builtin_dir();
std::filesystem::path user_dir();

// 全部插件（内置和导入的），按设置里的顺序。
std::vector<nova_plugins::Plugin> scan();

// 能用的插件（有问题的不算），不管开关。
std::vector<nova_plugins::Plugin> usable(const std::vector<nova_plugins::Plugin>& all,
                                         const std::string& type);
const nova_plugins::Plugin* find(const std::vector<nova_plugins::Plugin>& all,
                                 const std::string& id,
                                 const std::string& type);

bool is_enabled(const nova_plugins::Plugin& p);
// 「输入方式」里列出的：能用而且开着的，外加正在用的那个。
std::vector<nova_plugins::Plugin> choices(const std::vector<nova_plugins::Plugin>& all,
                                          const std::string& type,
                                          const std::string& current);

// 现在的打法、辅助码（存着的插件没了或坏了时是自然码，和 Mac 版 NovaOptions.layout 一样）。
std::string current_layout(const std::vector<nova_plugins::Plugin>& all);
std::string current_aux(const std::vector<nova_plugins::Plugin>& all);

// 正在用的插件：打法或辅助码选的就是它（换辅助码编译中时，要换成的那个也算：building_aux）。
bool in_use(const nova_plugins::Plugin& p,
            const std::vector<nova_plugins::Plugin>& all,
            const std::string& building_aux);

struct ImportOutcome {
  bool ok = false;
  std::wstring message;  // 显示在「插件」页的状态行
  nova_plugins::Plugin plugin;
};

// 校验 .novaplugin / .zip / 文件夹（选 manifest.yaml 时用它所在的文件夹），通过后装进用户目录，
// 打开它的开关，NovaPluginsGen 加一。要读词条表算辅助码覆盖率，可能要几秒，在后台线程里调。
ImportOutcome import_plugin(const std::filesystem::path& source);

// 删除导入的插件（内置的不删）。成功时 message 是「已删除…」。
bool delete_plugin(const nova_plugins::Plugin& p, std::wstring* message);

}  // namespace nova_store
