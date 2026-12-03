#pragma once
// 星语的设置窗口：WeaselDeployer.exe /nova，托盘菜单「设置…」打开它。
// 对应 Mac 版 sources/NovaSettings.swift，六页：输入方式（打法、辅助码）、选项、外观、插件、使用说明、高级。
//
// 输入方式和开关写进注册表（NovaOptions.h），再让 WeaselServer 下一次按键时设给所有会话。
// 换辅助码在后台线程里跑 nova_aux::Builder，窗口每 100 毫秒读一次进度；换好后进度区收起。
// 「插件」页列出、开关、导入、删除插件（NovaPluginStore.cpp）。双击 .novaplugin 运行
// WeaselDeployer.exe /importplugin "<文件>"：打开「插件」页并导入。
#include <string>

// 只有一个窗口，同时只开一个；已经开着时再打开就把它提到前面。
// import_path 非空时打开「插件」页并导入它。
int ShowNovaSettings(const std::wstring& import_path = L"");
bool ActivateNovaSettings();
// 设置窗口已经开着时，把要导入的插件交给它（WM_COPYDATA）。没有开着的窗口时返回 false。
bool ForwardImportToNovaSettings(const std::wstring& path);
