# H5GG v15.3 —— Lua 桥接 hook 崩溃根治 + 纯 HTML 全屏窗口

本版本解决两个被反复反馈的问题：① 桥接 Lua hook 能力不稳定、甚至崩溃；② 运行 HTML 后
仍被原生返回胶囊/标题/关闭按钮/悬浮球遮挡。两处都做了**根因级**修复，不是补丁。

---

## 一、桥接 hook 崩溃：四个叠加根因

结合用户提供的 `lua-dylib.zip`（`Lua.dylib` / `lua 事件.dylib`，反汇编确认就是注入源码的编译产物）、
`光遇lua注入(0.16.2)/FloatingWindowDylib.mm`（权威源码）与截图（"函数 8/12 · 来自 offsets · Lua 5.2"、
"⚠ lua_State 类型字节异常（112 ≠ 8）"、"验证失败"）逐条定位：

### 根因 1：lua_State 结构探针把 `tt` 读在了错误偏移（+0 而非 +8）

权威 arm64 布局（`LuaStateProbe`，源码 `static_assert` 明确）：

| 偏移 | 字段 |
|---|---|
| +0 | `next`（指针） |
| **+8** | **`type`（CommonHeader.tt，LUA_TTHREAD=8）** |
| +16 | `top` |
| +24 | `global` |
| +32 | `callInfo` |
| +48 | `stackLast` |
| +56 | `stack` |
| +64 | `stackSize`（int32） |

旧 `H5GGLooksLikeLuaState` 读 `probe.tt` 在 **+0**，即把 `next` 指针的低字节当成类型。
截图中 `112 = 0x70` 正是一个堆指针低字节。于是扫描器用错偏移把**假候选**收进列表，
而验证器 `probeStateLayout` 读 +8（正确位置）当然判定 `112≠8` 失败；一旦用户跳过验证
强制执行，就把假地址当 lua_State 传给 Lua C API → `EXC_BAD_ACCESS` 崩溃。

**修复**：探针结构改为权威布局，`H5GGLooksLikeLuaState` 统一读 +8 的 `tt`，并加入
stackSize、栈指针关系、关键指针非零等结构判定。扫描器与验证器口径一致。

### 根因 2：内置 profile 偏移与游戏版本不匹配（"函数 8/12" 的真相）

旧仓库 `H5GGProfileSky79` 用的是 sky-7.9 的 `0x2CEF... / 0x1DA59D4` 系列。
光遇 0.16.2（Sky-iOS-Gold）的权威 RVA 完全不同：

| 函数 | 7.9 profile（错） | 0.16.2（正确） |
|---|---|---|
| gettop | 0x2CEF53C | **0x02BE002C** |
| settop | 0x2CEF564 | **0x02BE0054** |
| type | 0x2CEFB90 | **0x02BE0680** |
| tolstring | 0x2CF06C0 | **0x02BE11B0** |
| getglobal | 0x2CF1140 | **0x02BE1C30** |
| pcallk | 0x1DA59D4 | **0x02BE2C6C** |
| loadstring | 0x2CF4A94 | **0x02BE5584** |

这些错误偏移**仍落在大体积游戏二进制的可执行段内**，因此通过了
`H5GGIsExecutablePointer` 的"可执行"校验，被误判为"解析成功 8/12"——
但实际跳到的是完全无关的函数，一执行就崩。这正是"hook 能力不行"的直接原因。

**修复**：新增 `H5GGProfileSky162()`（0.16.2 权威 RVA）；`resolveFunctions` 的自动
探测按 **0.16.2 → 7.9** 优先级尝试，用函数序言签名校验命中后才采用整套偏移；
`useProfile` 接受 `sky-0.16.2`；`imageHeaderForIndex:-1` 返回主可执行文件。
校准后核心 7 函数（ExecuteLuaProgram 真正需要的）全部落到正确地址。

### 根因 3：在错误的线程执行宿主 Lua（最隐蔽的崩溃源）

光遇的 `lua_State` 属于游戏名为 **`MainThread`** 的 pthread，Lua API 必须在它的
`CFRunLoop` 上调用。旧代码把 `executeCode / getGlobal / callFunction / validateCurrentState`
全部 marshal 到 `dispatch_get_main_queue`（UI 线程）。在 UI 线程操作游戏主状态会与
帧逻辑抢同一个 lua_State 栈 → 栈错乱 / 卡死 / 崩溃。

**修复**：完整复刻权威做法——`H5GGFindGameRunLoop()` 通过 `task_threads` +
`pthread_from_mach_thread_np` + `pthread_getname_np` 找到 `MainThread`，经
`_CFRunLoopGet0` 取其 `CFRunLoop`，`H5GGRunOnGameSync()` 用 `CFRunLoopPerformBlock` +
`CFRunLoopWakeUp` 在该线程同步执行（带超时 + 当前线程判断防自死锁）。四个执行入口
全部改走此路径；非 0.16.2 场景自动退化为 UI 主线程，保持向后兼容。

### 根因 4：状态验证太弱，假候选侥幸通过

旧验证只看"能否读出 game 全局"，任意可读指针都可能蒙对。

**修复**：新增 `H5GGValidateSky162State()`，完整复刻 `ValidateLuaMainState`：
结构布局 → `stackLast == stack + (stackSize-5)*16` 精确等式 → global/stack/callInfo
三段内存保护 → `global->mainThread == candidate`（自引用）→
`versionAddress == header+0x3B931F8` 且 `version == 502.0`。全部吻合才认作游戏主状态。
扫描阶段优先走 game 单例直链（`header+0x55CFB50 → +0x7CF8`），精确命中即返回，
避免全内存盲扫带来的误判。

### UI 统计口径

`status` 新增 `coreResolved/coreTotal`（真正决定能否执行的 7 个核心函数），桥接页改为
显示"核心 7/7 · 函数 N/12 · profile · Lua 5.2"，不再用误导性的"8/12"。

---

## 二、运行 HTML 后被原生窗口遮挡

### 问题

`H5GGRunner.ensureContainer` 主动叠加了 `← H5GG` 返回胶囊、标题 `UILabel`、右上角
`✕` 关闭按钮，并把悬浮球重新置顶。运行 HTML 后屏幕上出现一整条原生标题栏 + 悬浮球，
与"只保留 HTML 页面"的预期相反。

### 修复（复刻原版 H5GG 逻辑）

- `ensureContainer` 移除全部原生控件（返回胶囊 / 标题 / 关闭按钮），容器即一整块全屏画布。
- `UIWebView` 铺满容器、`opaque=YES`、黑底、关闭回弹露底 —— 屏幕上只有 HTML 页面。
- 运行期间**隐藏悬浮球**（`ball.hidden=YES`），关闭 Runner 后恢复显示。
- 保留一个**不可见**的长按 2.5s 手势作为返回兜底（不占屏幕、不遮挡内容）。
- 新增 `h5gg.closeRunner()` 与页面内 `__h5gg_close()`，HTML 可自行退出（原版能力）。
- 关闭时仍彻底断开 JS→OC 强引用、清空页面、恢复悬浮球，无泄漏。

---

## 三、产物与验证

- `build_ios.sh` / `build_trollstore.sh` 均 EXIT=0。
- 独立 `H5GG.dylib`、deb 内 dylib、tipa 内 dylib 三者 MD5 完全一致。
- 版本号统一升级为 `15.3.0-studio`（version.h / control / 构建脚本 / README）。
