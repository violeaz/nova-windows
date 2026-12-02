# Windows 编译环境

在一台全新的 Windows（x64）上从零搭出 Nova 的编译环境。不依赖任何一台旧机器上残留的文件：换机器时照这里做一遍就能编。

所有外部依赖的版本、提交号和下载校验值都写死在 `versions.bat`。

## 1. 手动装两样

都用默认安装路径。在**管理员命令提示符**里可以静默安装：

```bat
Git-2.56.1-64-bit.exe /VERYSILENT /NORESTART /SUPPRESSMSGBOXES
vs_BuildTools.exe --quiet --wait --norestart --nocache --add Microsoft.VisualStudio.Workload.VCTools --includeRecommended --add Microsoft.VisualStudio.Component.VC.ATL --add Microsoft.VisualStudio.Component.Windows11SDK.22621
```

- Git for Windows：https://github.com/git-for-windows/git/releases/download/v2.56.1.windows.1/Git-2.56.1-64-bit.exe
- VS 2022 Build Tools：https://aka.ms/vs/17/release/vs_BuildTools.exe 。要 MSVC v143、ATL、Windows 11 SDK 10.0.22621。不用装 MFC（`inc/afxres.h` 是替身）。

那台机器下载慢、或者上不了 GitHub 时，可以借 Mac 的网络：Mac 上跑一个 HTTP 代理，再用 `ssh -N -R 7898:127.0.0.1:7898 <用户>@<机器>` 把它转过去，Windows 上就能用 `http://127.0.0.1:7898`。

## 2. 跑 setup.bat

```bat
git clone -b nova https://github.com/nova-ime/nova-windows.git C:\nova\nova-windows
set NOVA_PROXY=http://127.0.0.1:7898
C:\nova\nova-windows\nova\win-setup\setup.bat
```

`NOVA_PROXY` 不需要代理就不设。可以重复运行，做完的步骤会跳过。最后一行是 `[setup] SETUP_OK` 就成了。

需要在安装包中提供 GPU 推理时，在 Windows 构建机上安装带 `glslc` 和 SPIRV-Headers 的 [Vulkan SDK](https://vulkan.lunarg.com/sdk/home)，在当前终端设置 `VULKAN_SDK` 后运行 `setup.bat`。GPU 构建的 ggml DLL 会随安装包分发。使用者需要支持 Vulkan 的显卡驱动。

它会做这些事，全部装在 `C:\nova` 下（`NOVA_ROOT` 可改）：

- 下载 7zr、boost 1.84.0、librime 1.16.0 的预编译依赖，校验 sha256。
- 编 boost 的 x64 和 x86 静态库。
- 按提交号取 ggml、librime、librime-lua（含 thirdparty 分支）、librime-octagram。
- 克隆 nova-windows 和 nova-macos 的 nova 分支（nova-lm、nova-ui 的源码在 nova-macos）。
- 编 ggml，再调用 `build.bat` 编一遍全部程序。

## 3. 日常编译

在 Mac 上运行 `nova/package.sh`：它把 Mac 上的工作副本拷过去，调用 `build.bat`，取回程序打安装包。也可以在 Windows 上直接运行 `build.bat`，最后一行是 `[build] BUILD_OK` 就成了，日志在 `C:\nova\build-*.log`。

## 注意

- `.bat` 文件只能用 ASCII：cmd 按控制台代码页（中文系统是 GBK）解析批处理，UTF-8 的中文注释会被拆成命令执行。
- 升级依赖：改 `versions.bat`，删掉 `C:\nova` 下对应的目录，重跑 `setup.bat`。


## 本地定制版

此 `nova` 分支基于上游 1.0.5.4，版本为 `1.0.5.4-custom-0.1`。云联想版独立位于 `nova-cloudpinyin` 分支。本分支没有云请求、引擎设置或云候选界面。

保留双拼中英混输、单键字词、简拼、邻键/顺序纠错、候选自动显示与 0～5 秒延迟、小键盘数字编辑、英文词与缩写记忆、个人词库上下文分词、CPU/GPU 重载及游戏候选框和 IPC 超时修复。模型路径列表维持禁用的待办状态。

`nova_windows_tree.lua` 提供共用词块解析；`nova_windows_events.lua` 处理本地候选刷新和提交后的英文词与缩写记忆。TSF 的输入框类型检查仅保护本地记忆，失败或私有输入框中不学习；候选计时器和通知不依赖它。

共享方案修改保存在 `nova/windows-schema.patch`，UI 修改保存在 `nova-ui-windows.patch`，模型修改保存在 `nova-lm-windows.patch`。构建脚本对上游组件应用补丁，不能只替换打包目录里的 Lua。

回归入口：`python test/nova_windows_input.py --package <暂存目录>`；输出命令验证词库重启持久化。`--model-review` 检查 CPU/GPU 重载与筛选；`--model-smoothness` 使用独立数据副本评估弱缩写候选。`test/nova_suggestion_delay.cpp`、`test/nova_layout.cpp`、`test/nova_input_scope.cpp` 分别验证计时、原版布局及输入范围隐私保护。所有测试使用独立配置，安装后的实际游戏/应用显示仍需实测。


混合输入优先保持完整音节边界。可用 `lua test/nova_mixed_boundaries.lua` 检查分词边界。

英文原词使用回车提交满三次后保留拼写。`test/nova_literal_words.py` 随输入回归验证学习门槛、词块边界、数字、隐私限制和重启召回，使用独立的合成词库。
