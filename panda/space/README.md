# Chromium 原生 Space

Chromium 148 直接负责原生工具栏、页面标签、渲染、滚动、输入和弹窗。Go/Wails 保留管理工作台、模板池、Profile、代理及本地 API。CDP 是自动化接入点，不传输人类浏览的画面，也不转发人工输入。

## 主窗口与空间总览

主窗口使用 Chromium 原生界面，页面标签绘制、关闭按钮与新建按钮均保留 Chromium 原生行为。工具栏右侧显示当前实例、出口 IP 和空间总览入口；没有常驻实例侧栏，也没有重复的实例横条。

空间总览是覆盖当前 BrowserView 的临时原生 Views 界面：模板筛选、实例/IP 搜索、原生缩略图和实例卡片。模板负责分组，实例 ID 负责独立环境；IP 只是展示信息，不能代替实例身份。卡片显示实例名称、模板、IP、标签数量及明确上报的 Agent 状态。缩略图使用原生合成器异步截取。16:9 预览框顶部保留 14 DIP 的原生微型页签/地址条，取真实活动页标题与 host，不展示 URL 查询参数；页面图在剩余区域从顶部裁切填满，不改变实际页面 viewport，也不承担日常页面呈现。总览收起时停止订阅与捕获需求，只保留上一帧缓存；再次展开立即显示缓存，再异步更新当前页面。卡片按实例 ID 复用，元信息和 Agent 状态更新不会拆掉正在处理点击的卡片。

地址栏 Space 入口、⌥S 与外部 Show 请求始终打开总览；重复触发保持当前总览，不隐式收起或恢复旧页面。选择实例会切换到其已有原生 Browser，保留该实例页面与登录态；普通实例按 Esc 或返回浏览收起总览。后台 Default Profile 是持久空宿主，只显示总览，不提供返回默认网页的入口。新建实例发送所选模板 ID 给 Go 管理工作台，由真实模板池申请界面完成操作，不自动执行业务脚本。

Agent 动效仅由显式状态上报触发；只读 CDP 连接不会开启假运行态。底部状态条高度 46 DIP，按内容确定宽度并将长标题省略，提供原生运行指示与接管按钮。点击接管向管理服务发出暂停事件。外部脚本必须在主循环检查暂停标记；绘制层不会拦截任意直连 CDP 命令。

## 实例隔离

每个实例使用真实 Chromium Profile、Browser、NetworkContext、原生页面和扩展。`pandaEnvironment.json` 在 Profile 初始化时读取，保存到该 Profile 的内存配置；导航时不重复轮询磁盘。运行中的指纹、代理和 TLS 配置保持固定，修改后重新启动实例。

Space 复用实例 UUID 作为 Chromium 内部 Profile 身份，展示名称由 PandaBrowser 提供。实例关闭并完成 Profile 卸载后，宿主移除运行登记；可复用实例的数据仍由实例池持有。新宿主启动时清除旧的 Space 登记和恢复指针，实例由池按 ID 重新打开。

- Renderer 启动参数、页面与 Worker UA，以及导航和 Client Hints 按 Profile 选择。
- NetworkContext 代理与 TLS 配置按 Profile 初始化，空的 scoped TLS 配置使用内核默认值，不能继承另一实例或进程级覆盖。
- GREASE 为每条 SSL 连接保存配置，避免共享 SSL_CTX 导致实例间污染。后续 SSL 策略更新保留 Profile 的 TLS 覆盖，不改证书验证。
- 每个实例有独立回环 CDP 端口，HTTP 目标列表、浏览器连接、target/session 操作、Storage/Browser 等域以所属 BrowserContext 限定。公共端口由 Go 返回，外部自动化可直接连接。
- 弹窗沿用 Chromium 的 opener、命名窗口和原生生命周期，不按 URL 猜环境。卸载实例先关闭其目标与端点，再异步释放所属 Profile；不能关闭其他实例或整个共享进程。

macOS 使用 AppKit 原生窗口分组，隐藏系统实例横条。Windows 通过原生 Views Widget 显示/隐藏维护当前环境，切换时保持窗口位置和最大化状态，其他环境仍保留各自真实 Profile 和标签页。普通启动展示采用非激活路径；主动选择实例才请求激活。Windows 控制通道采用当前用户专属命名管道，不转发页面画面。Windows 编译不代表原生 Space 已验收；须另行完成真实代理、隔离、弹窗和重复切换验收。

## 补丁顺序

在准确 `148.0.7778.215` 原始源码上先应用上游补丁和 Panda 001–005，再依次应用：

| 补丁 | 负责内容 |
| --- | --- |
| `006-native-space-prototype.patch` | 原生主窗口、总览和元数据控制，Profile 配置、UA/Renderer/代理路由 |
| `007-profile-tls-isolation.patch` | NetworkContext TLS、策略更新保留和 BoringSSL 每连接 GREASE |
| `008-native-profile-endpoints.patch` | 实例专属 CDP、目标/会话边界、扩展与 Profile 卸载 |
| `009-native-overview-interaction.patch` | 总览原稿布局、预览裁切与复用、增量交互、安全销毁顺序和标题拖动命中 |
| `010-native-tab-layout.patch` | 恢复 Chromium 原生页签绘制与按钮布局 |
| `011-idempotent-space-entry-agent-hud.patch` | 幂等打开总览，紧凑 Agent 状态条与接管按钮排版 |
| `012-space-entry-pointer-diagnostics.patch` | 仅观测 Control 事件来源和 macOS Host 命中路线，不修复行为 |
| `018-windows-native-space.patch` | Windows 命名管道控制、Unicode Profile 路径和原生窗口环境切换 |
| `021-native-instance-document-ready.patch` | 首个空白文档完成初始化后才交付实例，避免 CDP 在首次导航中重复绑定渲染器；跳过重复的空白页导航 |
| `022-space-profile-uuid-lifecycle.patch` | 使用实例 UUID 跳过默认名称编号；关闭后释放宿主登记，启动时清理残留登记 |
| `023-defer-native-space-profile-unload.patch` | 将卸载安排在 Profile 初始化回调返回后的非嵌套 UI 任务，取消一个实例时保留同宿主其他窗口 |
| `024-wait-for-shortcuts-database-release.patch` | 等待地址栏 Shortcuts 后台任务释放数据库后再确认关闭，避免同一 Profile 立即复用时争用 SQLite 文件 |
| `025-space-host-shutdown.patch` | 受理整宿主退出后关闭命令入口，Mac 在无交互退出前取消阻塞退出流程的下载，避免 AppController 等待下载弹窗 |
| `026-space-host-appkit-launch.patch` | Mac 的 Space 宿主等 AppKit 启动完成后再发布 hostReady 和处理命令，避免启动嵌套循环抢先执行 Profile 卸载或整宿主退出 |

按 `patches/series` 应用完整序列后再编译。`panda/space/` 保存规范 header；完整序列回放后的同名文件必须与对应规范文件一致。009 基于已发布的 006–008 增量生成，不重写之前的基线。C++/Objective-C/Mojo 保持 Chromium 命名契约，Panda JSON 字段使用 camelCase。不要将旧侧栏或 CDP 帧流宿主作为回退实现。

2026-10-26 的[补丁重放记录](patch-replay.json)在准确 148 原始源码所需文件上，将已验证的 131 个前置补丁逆向还原为准确 148 原始夹具后，对全部 137 个补丁逐个先 `git apply --check` 再顺序应用；006–011 的结果与当前 55 个受影响源码文件及 7 个规范 header 一致，比较前仅还原上游独立执行的域名替换。009 的四文件基线另行核对，与 006–008 已发布序列的回放结果一致。011 的三文件基线与已发布的 006–010 序列结果一致。此记录只证明补丁可重放，不记录编译或浏览器运行通过。

012 的[诊断说明](pointer-diagnostics.md)记录新增字段、日志上限和证据边界。它仅在诊断开关下观测，不改变命中/分发，也不代表入口问题已修复。该增量已用修改前保存的两文件基线完成 mini 回放、源码比较和反向检查；此前完整 137 补丁的验证与本轮 mini 验证分开记录，没有声称新做完整 138 补丁回放。

## 验证边界

使用 Browser 仓库的 `tools/panda/space-route/verify-parallel-cancel.mjs`，在 Mac 上确认初始化中的实例成功取消，且共享同一 Chromium PID 的其他窗口和 CDP 可用。

使用新内核运行 Browser 仓库的 `TestNativeSpaceProfileRegistrationLifetime`，验证重复打开同一 UUID、关闭后注销、启动时清理旧登记及保留实例数据。通过 `PANDA_BROWSER_TEST_CORE` 传入待测内核的绝对路径。

Browser 仓库的 `tools/panda/space-route/verify-native-overview.mjs` 和 `verify-native-chromium.mjs` 使用明确指定的新内核、受管 scratch、原生焦点探针和真实代理桥。代理凭据仅经桥的 stdin 使用，测试采用一次性 Profile 和本地合成登录夹具，不操作业务账号。具体参数见 Browser 的 `tools/panda/space-route/README.md`。

必须分别核对：真实出口和指纹/存储隔离、同进程 TLS 独立、实例端点的 target/session 边界、命名/noopener/嵌套弹窗、页面新建关闭、导航与加载反馈、原生滚动、总览筛选与缩略图、Agent 接管、卸载重建以及前台焦点。锁屏、未授权观察或外部网络失败应分别记录，不合并成通过。

补丁顺序检查、完整编译、签名及 manifest 只证明各自步骤；它们都不能替代上述运行验收。发布 receipt 应绑定本轮最终源码补丁、签名后的可执行文件和 Framework，以及实际运行报告。旧 TLS/帧流原型的历史通过记录不能代表 006–012 当前版本已验收。


### 025 退出回归

仅收到整宿主 shutdown 时取消该宿主中的下载。没有改变单个实例的关闭语义。回执与退出是两个阶段，控制通道先于 Chromium 清理关闭。Mac 的 [AppController](https://github.com/chromium/chromium/blob/148.0.7778.215/chrome/browser/app_controller_mac.mm#L1238-L1272) 会同步检查阻塞退出流程的下载，控制器断开后不能依赖对话框响应。

在 Browser 仓库设置受管 TMPDIR 与 PANDA_BROWSER_TEST_CORE，使用 `PANDA_SPACE_EXIT_TIMING=1 PANDA_NATIVE_DOWNLOAD_SHUTDOWN=1 go test -race -count=3 -v ./backend -run '^TestSpaceExitWithDownload$'`。测试保持回环下载未完成，关闭同伴 Profile 并检查原下载仍在，再直接调用 Manager.Close，检查下载断开、正常退出、同一 Profile 能重开并再次退出。在 Mac ARM64 上，单独编入 025 的三次退出耗时 144、144、151 ms。加入 026 后三次均通过。省略 PANDA_NATIVE_DOWNLOAD_SHUTDOWN 可另测应用层收尾。

### 026 启动时序回归

AppKit 在 `finishLaunching` 中能运行嵌套事件循环。原控制器提前接收开窗、卸载和退出命令，会在应用委托安装 Profile 观察器前访问这些对象，也可能让退出只结束内层循环。启动期间仅保留控制描述符与 ScopedKeepAlive，早到的消息由套接字保留。Mac 在 `[super finishLaunching]` 返回、浏览器启动处理完成后触发 OneShotEvent，再把 Start 投递到 UI 序列。hostReady、通道读取和 EOF 都经过同一个入口。非 Mac 仍同步启动。无需为每个窗口轮询系统状态。

用 `PANDA_SPACE_LAUNCH_RACE=1 go test -race -count=3 -v ./backend -run '^TestSpaceProfileLaunchOrdering$'` 验证。隔离启动器在第二次启动时引入 5 秒的 AppKit 模态循环。只含 025 的内核先记录 terminate，后返回内层循环并记录 did，最终超时 8.021 秒。加入 026 后，三轮均按 release、returned、did、terminate、exit 完成。原始历史故障缺少主线程采样，复现证明这条路径足以导致同样的挂起，无法追认当时内层循环的具体来源。
