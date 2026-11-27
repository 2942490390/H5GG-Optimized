# H5GG WebView 卡死分析与窗口/控制台优化（gglua3）

## 1. 问题现象

用户反馈两类问题：

1. **窗口太小 + 横屏遮挡**：默认悬浮窗 300×300（源码 `initFloatMenu` 里 370×370，HTML `Index.html` 内 `width:300px`），横屏模式下窗口被内容遮挡、拖拽把手跑到屏幕外，导致"无法操作"。
2. **WebView 卡死、点不动**：在 JS 桥接调用期间或**页面长按**后，悬浮窗失去响应，点击没有任何反应。

## 2. WebView 卡死根因（逐条对照源码）

分析对象：`FloatMenu.h`（UIWebView 子类）、`Tweak.mm`（窗口/JS action 注册）、`gglua.mm`（JS 桥接）。

| # | 根因 | 源码位置（原版） | 触发条件 | 后果 |
|---|---|---|---|---|
| 1 | **JS 桥接无限期信号量等待（核心死锁）** | `gglua.mm` `evalJS:`：`dispatch_semaphore_wait(sem, DISPATCH_TIME_FOREVER)`，非主线程调用时同步等主线程执行 `stringByEvaluatingJavaScriptFromString` | Lua 脚本（在 WebThread 或子线程）调用 `gg.alert/choice/prompt`，这些方法经 `evalJS` 投到主线程；若此时主线程正被 JS 弹窗的嵌套 runloop 占用，或反向等待 JS 线程，双方互锁 | 主线程永久卡死，页面"点不动" |
| 2 | **0.1s 高频主线程刷新 layer flag** | `FloatMenu.h` `frontTimer`：每 0.1 秒通过 hook 到的私有方法刷新 `self.layer` 的 flag | 长按、滚动、JS 高强度搜索时，timer 与页面渲染/桥接争抢主线程 | 主线程持续高负载，交互延迟甚至假死；且原 timer 只跑在 NSDefaultRunLoopMode，滚动时停摆、停止后堆积 |
| 3 | **长按手势竞争** | `FloatMenu.h`：拖拽 `UIPanGestureRecognizer` 未设 delegate、`cancelsTouchesInView` 默认 YES；UIWebView 内部 `UIWebBrowserView` 的长按/文本选择/放大镜手势未禁用 | 用户在页面上长按 | 自定义拖拽手势与系统长按手势僵持、触摸被吞掉，松手后界面僵住 |
| 4 | **弹窗链主线程排队** | `FloatMenu.h` `alert/confirm/prompt`：`dispatch_async(main)` 交替 `sendSubviewToBack`/`bringSubviewToFront`，中间同步调用 JS `h5gg_alert`（页面 `alert`） | JS 桥接触发弹窗、且快速连续调用 | 视图层级操作与主队列任务穿插，弹窗叠加时页面无响应 |
| 5 | **跨线程改 frame** | `Tweak.mm` `setWindowRect`：虽用 `dispatch_async(main)` 但直接改 `floatH5.frame`，不更新布局状态，旋转后又被覆盖 | 脚本频繁 `setWindowRect`、或旋转中调用 | 窗口矩形不一致、拖拽把手丢失 |

> 说明：原版 `FloatWindow.h` / `TopShow.h` 的注释里也明确记录了"支持方向集合冲突会导致界面全部卡死"——旋转相关的 window 方向管理是此类 tweak 的传统高风险区，本次通过布局重算规避。

## 3. 修复方案（已实施）

### 3.1 JS 桥接死锁 → 有界等待 + 异常保护（`gglua.mm`）

```objc
if ([NSThread isMainThread]) {
    @try { return [web stringByEvaluatingJavaScriptFromString:js]; }
    @catch (...) { return nil; }
}
dispatch_async(main, ^{ ... signal; });
// 最多等 3 秒，超时降级 nil，绝不永久阻塞主线程
dispatch_semaphore_wait(sem, dispatch_time(DISPATCH_TIME_NOW, 3*NSEC_PER_SEC));
```

- 主线程直接同步执行（原版已是），**非主线程的无限等待改为 3 秒有界等待** —— 即使模态弹窗嵌套 runloop 发生互锁，最多卡 3 秒即返回，脚本继续、界面恢复。
- `stringByEvaluatingJavaScriptFromString` 包在 `@try/@catch`，JS 抛异常不会冒泡崩溃。

### 3.2 高频 timer → 低频 + CommonModes（`FloatMenu.h`）

- 刷新间隔 `0.1s → 0.5s`（5 倍降负）。
- 加入 `NSRunLoopCommonModes`，滚动/长按模式下不再停摆堆积。
- 仅当 `self.superview` 存在时刷新，避免无效调用。

### 3.3 长按手势竞争 → 禁用内部长按 + 允许并存（`FloatMenu.h`）

- 拖拽手势设置 `delegate = self`，实现 `shouldRecognizeSimultaneously... → YES`，`cancelsTouchesInView = NO`。
- 禁用 `UIWebBrowserView` 上的 `UILongPressGestureRecognizer`（文本选择/放大镜/Callout）——游戏工具界面无需文本选择，从根源消除长按僵持。

### 3.4 弹窗链 → 主线程统一调度（保持原语义，配合 3.1 超时兜底）

- 弹窗仍按原逻辑在主队列调度视图层级，但由于 3.1 消除了无限等待，即使弹窗嵌套 runloop 也不会永久卡死。

## 4. 窗口优化（新增 `WindowManager.h`）

### 4.1 默认尺寸：屏幕百分比（替代 370×370）

- 默认 **60% 可用区**，居中；可用区自动扣除 20pt 顶部安全区（状态栏/灵动岛）与 4pt 四周边距。
- 最小尺寸保护 160×120，保证按钮/输入框可操作。

### 4.2 新 API

| JS 调用 | 说明 |
|---|---|
| `h5gg.setWindowScale(80)` 或全局 `setWindowScale(80)` | 缩放百分比 20~100，100=铺满可用区 |
| `h5gg.setWindowFullscreen(true)` / `setWindowFullscreen(true)` | 全屏开关；关闭时恢复之前比例 |
| `h5gg.setWindowSize(w, h)` / `setWindowSize(w, h)` | 仅改尺寸，保持位置 |
| `h5gg.setWindowRect(x,y,w,h)` | 原版兼容，改走布局管理器 |
| `h5gg.getWindowRect()` / `getWindowRect()` | 返回 `{x,y,width,height,scale,fullscreen,screenWidth,screenHeight}` |
| `h5gg.resetWindow()` / `resetWindow()` | 复位到默认 60% 居中 |

### 4.3 横屏自适应

- `FloatController.onResizeCallback` 中调用 `[H5GGWindowManager relayoutForScreenSize:]`，旋转/分屏后自动重算矩形并把窗口 clamp 回可用区，拖拽把手始终在屏幕内，彻底解决"横屏被遮挡、无法操作"。
- 所有 frame 修改强制在主线程执行。

## 5. dylib 原生 Lua 调试控制台（新增 `LuaConsole.h`）

针对"dylib 也要有 lua 调试控制台、输入框输入 lua 代码即时验证"的需求：

- **形态**：dylib 内原生悬浮窗（`H5GGLuaConsoleView`，独立 `UIWindow`，windowLevel = Alert+2），可拖拽（标题栏把手）、可全屏、可关闭。
- **输入区**：`UITextView` 代码输入框，回车即执行（⇧+回车可换行思路，本版回车执行），支持历史命令上翻（内部数组）。
- **双模式**：
  - `gg.* 内嵌引擎`：调用 `h5gg.luaEngine doString:`，走内嵌 Lua 5.3.6 + 全部 gg.* API；`print` 输出通过新增的 `outputHandler` 回调实时捕获显示。
  - `宿主游戏 Lua`：调用 `luaBridgeExec`（复刻 Sky Lua Console 桥接），在游戏自己的 `lua_State` 执行 `game:*` 脚本；返回错误字符串显示。
- **输出区**：彩色区分普通输出（`›`）与错误（`✗`），自动滚动到底部。
- **异常处理**：执行包在 `@try/@catch`，语法错误/运行时错误显示为红色而非崩溃；超时与桥接错误降级为可读字符串。
- **打开方式**：
  - JS：`h5gg.showLuaConsole()` / 全局 `showLuaConsole()`；关闭 `h5gg.hideLuaConsole()`。
  - 预置示例代码：内嵌模式 `print('hello...', gg.version())`；宿主模式 Sky 事件充能脚本。

## 6. 性能收益汇总

| 项目 | 优化前 | 优化后 |
|---|---|---|
| layer 刷新频率 | 10 Hz（仅 DefaultMode） | 2 Hz（CommonModes，按需） |
| JS 桥接等待 | 无限期（可永久死锁） | ≤3s 有界 + 异常保护 |
| 长按手势 | 竞争/吞触摸 | 禁用内部长按 + 并存识别 |
| 窗口尺寸 | 固定 370×370 / HTML 300px | 屏幕百分比 + 全屏 + 横屏重排 |
| 调试方式 | 仅 HTML 页面 | dylib 原生控制台（输入+执行+输出） |

## 7. 构建与验证

- 版本升级 `7.9.0-gglua2 → 7.9.0-gglua3`。
- 交叉编译：`clang -target arm64-apple-ios13.7` + iOS 13.7 SDK + ld64.lld-18，实测通过。
- 已验证新符号 `setWindowScale/setWindowFullscreen/setWindowSize/getWindowRect/resetWindow/showLuaConsole/hideLuaConsole/luaConsoleExec` 与类 `H5GGWindowManager/H5GGLuaConsoleView` 均编入 dylib；ldid 签名有效。
