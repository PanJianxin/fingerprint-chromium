# Space 入口鼠标来源诊断

`012-space-entry-pointer-diagnostics.patch` 只增加观测，不修复或改变 Space 入口的命中、焦点、显示或事件分发。它不证明当前实机问题已解决。默认关闭；只有进程带 `--panda-native-space-diagnostics` 时启用。

## Control 事件

`uiTrace` 保留原有计数和阶段，新增：

- `hasNativeEvent`：该 `ui::Event` 是否持有原生事件。
- `axDefaultAction`：当前事件是否处于该控件的 AX 默认操作调用栈。
- `localX`、`localY`、`hitTest`：有位置的事件相对控件的坐标与命中结果。
- `screenX`、`screenY`、`screenWidth`、`screenHeight`：控件的 Views 屏幕边界。
- `mouseCaptureLost`、`clickCanceled`：对应真实 override 的阶段。捕获丢失回调没有 `ui::Event`，因此不填造 `hasNativeEvent` 或 `synthesized`。

Chromium 的 AX 默认操作会直接构造 press/release `MouseEvent`，且未设置 synthesized 标记。因此仅凭 `source=mouse` 与 `synthesized=false` 不能证明事件经过 macOS 鼠标路径。验收器的 `platformPointer` 还要求 `hasNativeEvent=true` 和 `axDefaultAction=false`；这区分原生事件路径与 AX 默认操作，不判断事件一定来自真人硬件。

## macOS Host 路由

stderr 中以 `PANDA_SPACE_HOST ` 开头的 JSON 记录：

- `hitTest` 阶段的非客户区 `component`、实际 Views `targetClass`/`targetId`。
- press/release 的局部和屏幕坐标、原生事件来源。
- `spaceBounds` 的可见、绘制、启用、子树事件许可和命中状态。
- `bridgeId`、`windowNumber`、`selectedWindowNumber`、`keyWindow`，用于核对 AppKit 分组窗口。

坐标明确为 `viewsDIP`。Host 每进程最多记录 512 条 hitTest 和 512 条 press/release，单条最多 4096 字节；不记录页面正文、标题、URL、IP、代理或业务数据。达到上限后静默停止记录，不改变业务行为。

若 component 为 `HTCAPTION`，AppKit 可把点击交给窗口拖动而不送入 Control。若 Host 已命中 Control 但 Control 没有相应事件，继续核对分发与捕获；若 callback 已触发，再核对总览显示。应先依据当前实机记录区分这些阶段，不能把 AX 成功替代为鼠标验收成功。

## 本轮验证边界

012 使用修改前保存的两文件基线，完成 `git apply --check`、应用、与当前源码逐字比较及反向检查；规范 Control header 与完整源码一致。001–011 的完整 137 补丁重放记录保留，012 只有独立两文件 mini 回放，没有声称重新执行完整 138 补丁回放。

本轮未因锁屏得到完整平台指针与 UI 验收。该补丁不修改构建状态，不打包、不替换正式安装版本。
