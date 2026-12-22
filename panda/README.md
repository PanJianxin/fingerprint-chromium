# Panda Chromium 148 / TLS v1

基线是上游 tag `148.0.7778.215`，提交 `13b89eae304123f0710f2d33fd0816a2f61d7ffc`；对应 Chromium `148.0.7778.215`、BoringSSL `d8be2b4a71155bf82da092ef543176351eeb59ff`。保留上游历史、许可证和原补丁；Panda 补丁放在 `patches/extra/panda/` 并最后应用。

`origin/main` 合并了上游产品说明页与 148 源码分支的历史。构建基线由 [chromium_version.txt](../chromium_version.txt) 指定，补丁顺序见 [patches/series](../patches/series)。`upstream` 指原项目，`origin` 指 Panda 的 fork。

## TLS 配置契约

默认不添加任何 Panda TLS 参数，保留内核原生握手及原生随机行为。自定义使用 `--panda-tls-mode=custom`，并至少传入下列一个字段。普通独立进程使用命令行参数；原生 Space 在 Profile 初始化时读取该实例配置，并将 TLS 参数放入独立 NetworkContext。参数不能用于在线修改已经建立的连接，修改后重新启动实例。

| 参数 | 值和作用 |
| --- | --- |
| `--panda-tls-grease` | `0` / `1`，是否发送 GREASE；省略跟随内核 |
| `--panda-tls-permute-extensions` | `0` 固定内核扩展顺序，`1` 使用 BoringSSL 原生扩展排列随机化 |
| `--panda-tls-alpn` | `h2,http/1.1` 等不重复的协议顺序；仅支持这两个协议 |
| `--panda-tls-supported-groups` | 按顺序填写 IANA 十六进制编号：`0x11ec,0x001d,0x0017,0x0018,0x0019` 的子集；首项作为初始 key share |
| `--panda-tls-signature-algorithms` | 按顺序填写 `0x0403,0x0804,0x0401,0x0503,0x0805,0x0501,0x0806,0x0601` 的子集 |
| `--panda-tls-min-version` / `--panda-tls-max-version` | `1.2` / `1.3`；省略跟随内核 |
| `--panda-tls-cipher-preference` | `aes` / `chacha`，选择 BoringSSL 原生 AES 硬件分支，同时作用于 TLS 1.3 顺序 |
| `--panda-tls-cipher-list` | BoringSSL TLS 1.2 密码套件名称，以英文冒号分隔；TLS 1.3 密码套件不受此选项控制 |

自定义模式由 PandaBrowser 强制添加 `--disable-quic`，使网站请求统一走本版已配置的 TCP TLS；直接使用内核命令行时也必须添加该参数。TLS v1 不承诺 Safari/Firefox 模拟、任意 JA3/JA4 哈希、任意扩展序列、TLS 1.3 套件排序、HTTP/2 SETTINGS 指纹或 QUIC 定制。没有添加证书忽略、解密中间人或应用层网络代发。

补丁同时修改 `content/browser/service_host/utility_process_host.cc` 的参数传递，以及 `net/socket/ssl_client_socket_impl.cc` 中 SSL context 和每条连接的配置。只修改浏览器父进程的开关不足以让进程外 Network Service 生效。

原生 Space 的 007 补丁进一步将配置放入 `SSLContextConfig` 与 Mojo `SSLConfig`，scoped 配置为空也不能继承进程全局覆盖；后续策略更新保留所属 Profile 的参数。BoringSSL GREASE 改为每连接取值，避免共享 `SSL_CTX` 污染其他实例。未启用 Profile scope 的普通启动保留原命令行行为。证书校验保持原样。

## 生成补丁与构建

`panda/tls/panda_tls_config.h` 是应用完 Panda 全部补丁后的规范 header，补丁中的副本不得独立修改。001 保留初始 TLS v1 基线，007 增加每连接 GREASE API；修改 header 时应分别维护对应增量，不能把最终 header 直接放回 001，造成与 007 重复。

```sh
python3 panda/generate_tls_patch.py --source-root "$chromiumSource"
```

此生成器用于最初的 001 基线：仅在同步维护 007 增量时使用，不要直接对当前最终 header 执行后覆盖补丁。原生 Space 的 006–012 已加入 `patches/series`，按此顺序应用；内容与验证入口见 [原生 Space](space/README.md)。

本仓库和上游一样只保存补丁，不包含完整 Chromium 源码、平台工具链和所有依赖。完整源码与依赖需要按 `docs/building.md` 和 Chromium 平台指南准备。macOS 完整构建要求可用的 Xcode 工具链及 Chromium 所需 SDK；仅安装 Command Line Tools 时，本机 `xcodebuild -version` 失败，不能据此宣布已完成整核构建。

在完整、未打补丁的 148 构建源树中应用本仓库整个补丁集：

```sh
python3 utils/patches.py apply "$chromiumSource" patches
```

macOS ARM64 本机构建入口是 `panda/build_macos.py`，要求 Python 3.12 以上。它在已应用补丁和域名替换的准确 148 源树上，从该源树的 DEPS 获取固定版本的 Clang 及其链接工具、Rust、GN、Ninja、Node、clang-format 和 DevTools esbuild；GCS 下载检查源树锁定的 SHA-256。源码、工具缓存和产物中间态均放在受管临时目录。

```sh
python3.14 panda/build_macos.py \
  --source-root "$chromiumSource" --cache-dir "$buildCache" \
  --developer-dir /Applications/Xcode.app/Contents/Developer \
  --sdk /Library/Developer/CommandLineTools/SDKs/MacOSX26.5.sdk \
  --jobs 12
```

`--prepare-only` 只准备工具，不报告内核构建成功。`--developer-dir` 仅设置编译子进程的 Xcode 路径，不切换全局工具链。`--sdk` 可省略以使用当前 Xcode 的默认 SDK；本机 Xcode 27.1 的 SDK 27 与固定 Clang 存在头文件兼容问题，因此本次显式使用已安装的 SDK 26.5，并已对失败源文件做过两套 SDK 的编译对照。源树的 `panda-build-state.json` 记录准备状态、所选 SDK 及整核构建是否成功。Metal Toolchain 是 Xcode 26 以后的独立组件；构建器会检查并在缺失时通过官方 `xcodebuild -downloadComponent MetalToolchain` 下载。

`002-macos-test-build-conditions.patch` 修复上游关闭 Safe Browsing 后仍无条件引用其 macOS 测试目标的问题，使 GN 能生成完整构建图；不更改 TLS 或证书校验。

`003-screen-ai-sandbox-buildflag.patch` 修复上游关闭 ScreenAI 后，macOS 沙箱参数初始化仍引用 `ScreenAIInstallState` 导致最终链接失败的问题；按现有构建开关保护头文件和该分支，其他沙箱参数初始化保持原逻辑。

`004-user-agent-client-hints.patch` 处理成套指纹 UA 与原生高熵 Client Hints 的一致性：同时具有 fingerprint、platform、brand-version 且 UA 中 Chrome 版本匹配时，保留原生元数据生成路径，再由上游 Blink 指纹补丁应用平台/版本。独立的任意 `--user-agent` 仍保留 Chromium 原有处理。补丁覆盖页面首段脚本、Worker 与请求头，不通过 JavaScript 重写 UA getter，也不更改 TLS 或证书校验。Browser 从该 tag 上游维护的四个 148 声明版本按种子选取；实际二进制版本始终记录为 148.0.7778.215，不将声明版本冒充独立内核。

按平台正常 GN/Ninja 编译并完成签名后，对**最终启动程序及内核主体**生成能力描述；macOS 同时绑定 Chromium Framework，Windows 同时绑定 chrome.dll。该描述随整个内核目录分发，是构建能力声明，不代替浏览器端握手验收。

```sh
python3 panda/write_tls_manifest.py \
  --executable "$chromiumExecutable" --chromium-version 148.0.7778.215 \
  --fingerprint-config-version 2
```

macOS 能力描述保存在 `Chromium.app.panda-tls.json`，与 `Chromium.app` 同级，必须随目录一起携带；不能写入 `Contents/MacOS`，否则会被签名系统当作未签名嵌套代码。其他平台保存在可执行文件旁的 `<executable>.panda-tls.json`。PandaBrowser 只接受版本为 1、基线为 148.0.7778.215 且 SHA-256 与启动程序、内核主体均相符的描述。旧内核不会被补写描述来冒充支持。替换、重新签名或修改可执行文件后需重新生成描述。

完成整核构建后，可用以下命令生成单独的开发内核包。脚本签名并复核签名、生成外置能力描述和构建记录；不安装到正在使用的 PandaBrowser。服务端握手验收另行执行后，才进入客户端替换。

```sh
python3.14 panda/package_macos.py --build-dir "$chromiumSource/out/PandaTLS148" --output "$kernelArtifact"
```

## 验证及当前证据

### Windows x64 构建入口

Windows 发行物需要重新编译，不能复用 macOS ARM64 的二进制或验收报告。
`panda/build_windows.py` 在 macOS ARM64 上交叉编译同一份 148 源树；
Mac 构建仍使用 `out/PandaTLS148`，Windows 使用独立的 `out/PandaWindows148`。
该入口已完成依赖准备检查，完整 Windows 内核编译与运行验收仍须实际执行。

Windows 发行参数显式使用 `is_debug=false`、`dcheck_always_on=false`。
后者不能依赖默认值：开启开发断言的构建会在 Windows ARM 的 x64 仿真沙箱
初始化中把线程池等待注册失败升级为进程退出。发行包保留原有沙箱及错误处理，
不携带诊断用的禁用沙箱参数或源文件日志降级；打包器核对并绑定实际 GN 参数。

先按 Chromium 源树的 `docs/win_cross.md`，在 Windows 安装所要求的
Visual Studio C++、ATL/MFC、Windows SDK 和调试工具，再运行源树自带的
`third_party/depot_tools/win_toolchain/package_from_installed.py 2026 -w 10.0.26100.0 --noarm`。
将其产生的哈希命名 SDK ZIP 放入受管临时目录。SDK 只作为本机编译输入，
不放入发送给使用者的绿色包。Windows ARM 虚拟机的 SDK 调试工具需按
`docs/windows_build_instructions.md` 另行确认包含 x64 文件。

仅安装 Build Tools 时，上游脚本的默认 VS 探测不包含该产品。可使用
`panda/export_windows_toolchain.ps1`，显式传入 `-PythonExe`、`-DepotTools`、
`-VisualStudioRoot`、`-WindowsSdkRoot`、`-Scratch`；ARM Windows 另通过
`-DebuggersRoot` 传入微软 SDK 安装器解出的 Debuggers 目录。此适配只选择
安装路径，使用原有文件清单、环境生成和包哈希算法，不修改系统 SDK 或注册表。

```sh
python3.14 panda/build_windows.py \
  --source-root "$chromiumSource" --cache-dir "$buildCache" \
  --toolchain-archive "$toolchainArchive" \
  --developer-dir /Applications/Xcode.app/Contents/Developer \
  --host-sdk /Library/Developer/CommandLineTools/SDKs/MacOSX26.5.sdk \
  --jobs 12
python3.14 panda/package_windows.py \
  --build-dir "$chromiumSource/out/PandaWindows148" --output "$kernelArtifact"
```

`--prepare-only` 不需要 SDK ZIP，仅准备精确 DEPS 固定的工具及 Windows
目标运行库。Windows Rust 目标库与 macOS 编译器分开处理，不覆盖主机编译器。
Lite 源码包会裁掉 Windows 的二进制 MIDL/MC 输出；构建器按
`windows-generated-output.lock.json` 从 Chromium 同一版本补回这些源树文件，
逐文件核对大小与 SHA-256。它们只补齐上游接口和消息资源，不跳过 MIDL
检查，也不以空文件替代类型库；构建记录绑定此输入清单。
工具链环境仅传入子进程，不修改全局 shell 配置。
`panda-windows-build-state.json` 区分 prepared、building、built；只有 Ninja
成功并取得实际 `chrome.exe`、`chrome.dll` 后才写入完整构建成功状态。

`package_windows.py` 通过 GN 的运行依赖清单复制浏览器资源，校验 AMD64
架构、当前补丁、参数及二进制摘要，随后生成绑定这两个文件的能力描述。
初始包明确记录 TLS、指纹及原生 Space 均尚未验收。Windows 需要在真实
代理下另行运行 TLS、UA/Client Hints、Canvas/WebGL/Audio、iframe/Worker
和相同种子重启测试；不能拿 macOS 的报告改一个平台名充当 Windows 验收。
验证通过后，PandaBrowser 的 Windows 打包器才接受这份定制内核。

`014-windows-cross-build-conditions.patch` 修复 Apple Silicon 主机被当成
Windows ARM64 主机而误索要 ARM64 SDK 的构建条件，bindgen 按目标架构选
Windows 头文件；同时为上游已关闭的 RLZ 功能补上 Windows 构建依赖条件，
不重新启用 RLZ。该补丁不更改浏览器网络、指纹或证书验证行为。

`015-v8-posix-cross-snapshot.patch` 将 V8 已有的 Windows 专用栈辅助函数的
POSIX `UNREACHABLE` 实现移出排除 Darwin 的条件，使 Mac 上生成 Windows
快照的 mksnapshot 可以完成链接。Windows 的真实栈管理实现保持不变，
不使用空函数替代运行时行为；宿主侧若意外调用这些函数仍明确失败。

`016-windows-empty-safe-browsing-target.patch` 将上游隐私补丁关闭后的 Windows
空 Safe Browsing 目标改用 source_set，避免新链接器拒绝无输入的静态库；
不重新启用或修改该功能。

`017-windows-unused-pref-references.patch` 移除 Windows 策略表和首次 GCPW 导入对上游
`remove-unused-preferences-fields.patch` 已删除首选项的残留引用。
不补回未注册的首选项，不改变实际的会话凭据功能开关。

`019-space-window-controls-and-browser-return.patch` 让 Space 总览绘制和事件命中
避开 Chromium Frame 的原生窗口按钮区域，保留各平台的系统窗口操作。
返回箭头和 Esc 对普通宿主窗口及空实例总览同样生效，只隐藏总览，不修改
浏览历史；总览主页的工具栏入口不再显示无意义的出口 IP 占位文字。

`020-space-unified-caption-background.patch` 在总览打开期间统一原生标题栏与
总览标题行的背景，避免窗口按钮后面露出浏览器主题色块。返回浏览器后
恢复原生主题；按钮仍使用系统窗口动作及原有命中区域。

以下日期记录属于各次实际构建与验收时的历史快照，不代表之后新增的原生 Space 006–012 已自动通过。当前补丁重放、当前二进制、当前运行报告分别记录；新发布 receipt 不应复用旧成功标记。

2026-10-24：准确 148 源文件与上游 GREASE 前置变更上，Panda 补丁以 `fuzz=0` 应用成功；补丁中的 header 与规范源文件一致。BoringSSL 锁定提交已实际编译为静态库，以下测试经真实库输出 ClientHello 字节，再解析字段断言通过：

```sh
clang++ -std=c++17 -I "$boringSSLSource/include" \
  panda/tls/config_test.cc "$boringSSLBuild/libssl.a" \
  "$boringSSLBuild/libcrypto.a" -o "$testScratch/tls-config-test"
"$testScratch/tls-config-test" | python3 panda/tls/verify_hello.py
```

测试确认 GREASE 关闭、固定排列的字段稳定、ALPN/交换组/签名顺序、TLS 1.2 套件顺序、最高版本 1.2，以及无效配置拒绝。此为 TLS 组件的真实握手输出测试；不是完整 Chromium 链接、网络子进程运行、真实代理或服务端 JA4 验收。当时完整浏览器仍需编译后逐项验证，当时已安装的 PandaBrowser 内核未替换。

2026-10-26：完整 macOS ARM64 Chromium 已成功编译、链接并签名。PandaBrowser 的 `tools/panda/verify-tls-core.mjs` 已通过 6 个真实内核进程的服务端握手验收：直连/真实代理原生握手一致，代理 TLS 1.2 的套件、交换组、签名、ALPN 顺序及 GREASE 关闭生效；代理 TLS 1.3、GREASE 开启与扩展随机排列生效。固定扩展顺序重复一致；过期、自签名、域名不匹配证书仍拒绝。测试使用一次性 Profile 与测试钥匙串，不操作业务账号。内核包的 `build-receipt.json` 绑定最终签名后的二进制、三个 Panda 补丁和握手报告；客户端安装与其正式实例的运行验收是后续步骤。

同日完成客户端替换与正常钥匙串验收：Panda 手动完成 macOS 首次钥匙串授权后，`tools/panda/verify-installed-tls.mjs` 通过正式客户端公共 API、真实代理和 Playwright/CDP 跑通 TLS 1.2 覆盖、TLS 1.3 覆盖及保存的原生基线 3 组握手，固定 session 出口一致，保存配置未被临时参数修改。临时验收实例已删除，未操作业务账号。

## 成套图像与音频参数

005 补丁的规范 helper 位于 panda/fingerprint/panda_surface_noise.h。新的原生 Canvas/WebGL 参数分别为 `--panda-canvas-seed`、`--panda-webgl-seed`；音频、几何分别为 `--panda-audio-seed`、`--panda-client-rects-seed`。未提供独立参数时使用 fingerprint；disable-spoofing 的 canvas/webgl/audio/clientrects 分别控制对应表面。参数从浏览器传递到 Renderer 和 Worker。修复 measureText 乘数错误，不修改文字宽度；像素改动限定为读回副本的单比特 RGB，保留 alpha，像素回灌幂等；离线音频完成时处理实际样本，保留采样率、长度和各读回接口一致性。TLS 的 cipher-preference 通过 Network Service 进入 BoringSSL，不改证书校验。

fingerprintConfigVersion=2 描述绑定全部原生能力；构建和包记录额外绑定005补丁摘要。005应在004之后应用，001仍由canonical TLS header生成。真实代理验收检查不同参数的实际输出、同参数重启、iframe/Worker 一致性及导出一致性；hash值是固定检测样本结果，不伪称任意网站均返回同一个值。
