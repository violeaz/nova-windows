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


## 本地定制版 1.0.6.2

本地版合并了 nova-ime/nova-windows 的 f11c45f，共享源码固定为 nova-ime/nova-macos 的 1fd649233ccd855f848877092db58dd09ff3b230。云联想代码仍在独立的 nova-cloudpinyin 分支。

本地 Windows 构建使用已有的 build/nova-upstream 依赖缓存、Visual Studio 2022 或更新版本的 C++ 工具链、Vulkan SDK、Git for Windows、Python 3.11 以上和 NSIS。独立的 nova-windows-plugins 仓库与本仓库并排放置。准备官方 1.0.6.2 安装包，仅用其中经 SHA-256 校验的词典、模型、原版共享方案和资源。以下命令均在仓库根目录运行。

    python -X utf8 nova/win-setup/build-local-engine.py --shared ..\nova-macos --jobs 6
    Copy-Item build/compat-engine/rime-install/include/rime*.h include/
    Copy-Item build/compat-engine/rime-install/lib/rime.lib lib64/
    .\nova\win-setup\build-local-windows.ps1 -MacRoot ..\nova-macos
    python -X utf8 nova/win-setup/package-local.py .\Nova-1.0.6.2-official.exe --makensis "D:\Program Files\NSIS\makensis.exe"

最后一步要求新的暂存目录，默认 build/package-1.0.6.2。可用 --stage 另选位置，--plugins 指定插件仓库。脚本在 archives 中生成本地未签名安装包和可单独导入的纠错插件，解包后逐文件比对有效载荷。--stage-only 只生成测试目录。

prepare-windows-schema.sh 将 windows-schema.patch、windows-hooks.patch 应用到指定版本的共享方案，同时更新源配置与预编译配置。nova-ui-windows.patch 负责 Windows 界面适配，nova-lm-windows.patch 在上游 GPU 补丁之后应用。插件构建会核对十个上游原包、清单和自有插件文件的摘要。

双拼单键、简拼混输、简拼备选、末词备选使用官方插件。sp-context-typos 在标准宿主上只提供词块备选，在本地版上通过可选接口提交最多 12 个建议，宿主校验长度、字符和标记并执行上下文评分。已选词、原始首选和个人词库仍由宿主管理。中英混合分词、可编辑数字、延迟与隐私保护同样留在宿主。

### 回归检查

运行 python -X utf8 test/nova_windows_input.py --package build/package-1.0.6.2 并按输出的 --persist 命令验证重启召回。可选 --gpu 使用 Vulkan。--upstream-plugins 验证七种双拼、末尾简拼、末词备选和五笔，--model-review 验证 CPU/Vulkan 重载和筛选，--model-smoothness 在独立副本中评分。test/nova_plugin_migration.cpp、test/nova_suggestion_delay.cpp、test/nova_input_scope.cpp、test/nova_pipe_timeout.cpp 和 test/nova_compat_panel.cpp 分别覆盖旧开关、停顿、隐私、进程通信和软件候选窗。所有用户数据测试使用合成数据和隔离目录。实际应用与游戏内的 TSF 行为需要安装后验证。
