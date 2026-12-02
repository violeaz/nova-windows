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


## 云联想触发链路回归

TSF 使用正常编辑回调的有效 edit cookie 读取当前选择范围的输入类型，不在每次按键测试中强求同步锁。检查结果通过 `NOVA_ACT_CLOUD_SCOPE` 通知服务；完成检查时重新生成当前查询。切换上下文或失去焦点后清空检查状态，密码、PIN、私有输入框禁止查询，读取失败时保持禁用。

服务收到云结果后向会话登记的消息窗口投递 `WM_NOVA_CLOUD_RESULT`。TSF 消费完尚未处理的按键响应后，通过 `NOVA_ACT_REFRESH` 取最新候选并重画面板，不注入按键、不修改上屏文本。`OnNovaAction` 必须返回处理结果，否则前端无法确认检查通知成功。设置中的状态区分等待输入框类型、敏感字段禁止、读取失败及请求结果。

回归源码：

- `test/nova_cloud_scope.cpp`：有效编辑 cookie、当前选择范围、普通文本、密码/PIN/私有范围和读取失败。
- `test/nova_cloud_flow.cpp`：链接实际 `RimeWithWeasel`、`WeaselUI` 和 librime，在独立用户目录及临时注册表映射内运行。参数是安装包暂存目录和一个不存在的测试用户目录。测试截图中的 `hajiminjbwlvdz`，检查无追加按键时的搜狗结果及窗口通知、数字选云、空格选本地、松键和焦点失效。联网测试不代表所有应用中的 TSF 回调时序已实测。
- `test/nova_windows_input.py --package <暂存目录>`：五种输入布局、用户词组、混合英文和云候选行为；按输出命令再测重启后的词库持久化。

升级 TSF DLL 后，已运行的应用可能仍加载旧版 DLL。安装完成后退出并重新打开用于测试的应用；本次构建不自动结束用户应用。

### 新增候选的上下文筛选

「输入方式」页提供 `NovaAutomaticSuggestions`（HKCU，默认开）和滑动器 `NovaSuggestionDelayMs`（0～5000 毫秒，每档 100 毫秒，默认 0）。关闭自动显示通过 `nova_suggestions_manual` 限制新增 `j/n/s/e` 备选只出现在手动聚焦的词块；开启时，输入变更重置会话截止时间，`nova_suggestions_waiting` 暂停主动建议。原生候选、首选和云结果不经过这个开关。现有 50 毫秒后台轮询应用设置变化、释放到期建议，并以 `WM_NOVA_CANDIDATES_READY` 通知 TSF，不模拟按键、不提交文本。缩写分支也必须经过同一控制，不能直接追加无标记的整句候选。客户端候选刷新不依赖云联想授权；网络查询仍保留原来的输入框权限检查。`test/nova_suggestion_delay.cpp` 在隔离注册表和用户目录中验证计时边界、实时开关、手动查询和旧回调取消。

中英混输使用 `nova_windows_mixed.lua` 统一识别英文边界，双拼转换和词块显示共享结果。英文末尾的单键在内部补成完整单元，原始字母不变，避免 `fork` 的 k 吞掉后续 `yige` 的 y。中文优先保留原生词块；需要补译时复用 `nova_sentences.mixed_tree` 的分词、学习标记和聚焦候选，不能把整段中文或整句退化成一块。所有显示和选词范围使用内部编码偏移，云查询同样跳过英文单元。输入回归包含 fork/merge 两张截图、数字/点击改词、词中插入删除、原始字母上屏及英文后的云请求边界。

英文备选只替换映射到原始字母的精确范围，保留其余中文；显式选择的英文 pin 按编码范围校验，不按 ASCII 字母数当作汉字数。嵌入的四字母普通英文须在当前双拼布局下存在无效音节对，且词库表记仍为小写；保留 API 的边界，避免把后一个中文声母当作 APIs 的复数尾缀。`test/nova_windows_input.py --package <目录> --model-smoothness` 在独立数据副本注入旧的「毫克AI」候选，实际读取 GPT-2 相对于「好可爱」的分差；生产词库和用户前文不被修改。分差是语言模型分数，不是语法正确概率。

`nova_windows_alternatives.lua` 把新增整句假设缩到发生改动的词块，`nova_windows_review` 原生过滤器在 Windows Lua 之后复用同一模型和已提交上下文进行评分，只删减新增备选，不改写本地首选。最多评估 16 个新假设；邻键/顺序纠错要求比分原结果好至少 1 nat，并与最佳假设相差不超过 3 nat，同时排除未收录的两字拼接。保留最多四个纠错备选；单独简拼和手动聚焦的 UI 查询保留显式选择能力。这里的分差是工程阈值，不是语义正确率。

模型实现保存在 `nova-lm-windows.patch`；编译后必须同时更新 `rime.dll`、共享方案和预编译方案。仅复制 Lua 会绕过原生筛选。`test/nova_windows_input.py --package <暂存目录>` 包含截图场景、局部选词和继续编辑回归；加 `--model-review` 可用隔离用户目录验证 CPU → GPU → CPU 重载后的筛选。`test/nova_cloud_layout.cpp` 校验原版词块位置和编号点击。

Windows 扩展位于 `nova/lua/nova_windows*.lua`，`nova_windows_typos.lua` 负责双拼邻键和顺序纠错，`nova/windows-schema.patch` 保存共享 Lua 修改。`prepare-windows-schema.sh` 应用补丁并复制扩展；不要只修改安装包暂存目录而漏掉补丁。三个开关对应 `NovaShuangpinPartial`、`NovaShuangpinNeighbor`、`NovaShuangpinTranspose` 注册表值，默认关闭。纠错只增加备选，选中时按修正后的编码学习。

`NovaCloudEngine` 为 0 百度、1 搜狗、2 Bing。Bing 使用中文市场的搜索建议接口，不是专用拼音服务；只接收汉字且字数与请求音节数相等的结果，排除搜索建议附带的官网等尾词。`test/nova_cloud_requests.cpp` 的 `network` 参数验证三家服务。设置状态另区分已显示修正、结果相同无需修正、结果不匹配，以及当前没有完整拼音段。`test/nova_windows_input.py` 还覆盖简拼、微软/搜狗分号韵母、小写 ui 候选、大写形码保留、两个纠错开关独立工作及数字/点击采用。


### 英文原串查询与小键盘数字（custom-0.7.01）

云中文查询与英文证据查询使用同一已选服务、授权检查及过期请求保护，不跨服务回退。双拼从低词频、缺少词频或手动聚焦的词块及左右组合生成最多 3 个 4～24 字母原串；同一输入与焦点缓存这些查询片段，避免模型重新测量词频使查询来回变化。这是有漏判和误判可能的启发式，不是 LLM 的语义判定。英文请求以 `~` 区别于中文全拼；搜索建议的首个完整拉丁词必须与原串相等（忽略大小写），须有整词返回或两条不同建议作证据，后缀不会进入候选。既有中文云候选顺序保留，英文只增加带云标记的备选，空格不采用。数字或点击明确选择、且最终提交的英文才写入个人词库；取消不学习。没有新增指定品牌词条。

英文建议端点：百度 `suggestion.baidu.com/su`；搜狗移动建议 `sor.html5.qq.com/api/getsug`（Sogou JSONP，GBK 转 UTF-8 后解析）；Bing `api.bing.com/qsonhs.aspx`。服务没有返回匹配证据时不编造英文结果。测试分为真实网络、真实处理器到 UI 通知及隔离 Lua 词块/学习回归；单次通过不保证服务长期可用。

小键盘数字交给 `nova_quanpin` 的原始光标编辑路径。数字单元保留原始数字，内部使用双字节占位以兼容现有词块坐标；它没有拼音读音、没有汉字备选，也不进入云拼音。插入数字时保持当前中文词块，避免占位影响原句。主键盘数字依旧选词，无组字时小键盘仍按应用默认方式输入。

### 云候选分片刷新（custom-0.7.02）

`CloudPinyin::Poll` 以服务和拼音片段缓存结果，返回时绑定当前请求的实际坐标。各片段独立异步查询；最多三个并发请求，其中英文最多占一个，中文不用等待全部英文查询结束。每个片段完成后通过既有通知刷新客户端。查询计数现在按实际发出的片段请求累计；保留 150 ms 防抖、过期回收、隐私限制和输入变化后的结果隔离。

`nova_windows_cloud.lua` 按输入、范围和读音逐段匹配返回值；选词焦点仅改变其他英文查询时，已有的中文结果继续使用。修正按原版词块定位，只合并相邻且总长不超过四字的改动块，可带上脱离的单字组成短词。相隔的改动不通过邻词扩张合并成整句。空格仍采用本地首选，云候选仍用数字或点击选择；不增加例句或专名匹配规则。

回归覆盖无焦点概览、英文请求挂起时中文先返回、焦点查询变化与坐标重绑定、多处修正不重叠、编号选择及空格行为。真实处理器/网络回调与原生布局检查不能代替安装后在具体应用里的 TSF 显示验证。


混合输入优先保持完整音节边界。可用 `lua test/nova_mixed_boundaries.lua` 检查分词边界。

英文原词使用回车提交满三次后保留拼写。`test/nova_literal_words.py` 随输入回归验证学习门槛、词块边界、数字、隐私限制和重启召回，使用独立的合成词库。
