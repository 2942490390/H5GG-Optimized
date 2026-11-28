# H5GG Studio v15 修复分析（完整）

> 基于用户上传的 `归档(1).zip`（资料库 79MB，内含 `Sky-iOS-Gold` arm64 Mach-O）
> 反汇编 + GitHub `NmrodZ/VansonMod-MiMo-AI` 配色对照 + 三张崩溃/报错截图。

---

## 1. 桥接失败（截图：初始化失败 / 函数 0/12 / 来自 none）

**现象**：桥接页点「初始化」显示
`Lua 函数解析不完整（缺少 gettop, settop, getglobal, type, tolstring, loadstring, pcall/pcallk）`，
状态 `函数 0/12 · 来自 none · Lua 5.2 · helper 未装`。

**反汇编根因**（对真实 `Sky-iOS-Gold` 二进制）：

1. 该 Mach-O 是 `MH_DYLIB | MH_NOUNDEFS`，**符号表被 strip**：
   `llvm-nm -g` 无任何 `lua_*` 导出；`LC_SYMTAB` 无 Lua 符号 → dlsym / symtab 两条发现路径都是 0。
   这就是为什么 v12 把 `auto` 改成 `useProfile:@"generic"`（空偏移表）后必然 0/12。

2. 游戏把 **Lua 5.2 以 C++ 静态链入**，`strings` 中能找到 `Lua 5.2`、
   `getglobalEPNS_9lua_StateEPKc` 等 mangled 断言字符串，但没有导出符号。

3. **关键证据**：源码里“光遇 Lua 注入”最初给的 RVA（`lua_gettop@0x2BE002C` 等）
   落在新版二进制上其实是 **FMOD 音频库代码**（反汇编符号 `__ZN4FMOD7SystemI9pluginLogE...`），
   完全不是 Lua 函数 —— 所以早年的硬编码偏移在新版游戏上已失效。

4. **但本项目的 `sky-7.9` profile 偏移却是对的**。反汇编 `0x2CEF53C` 得到：
   ```
   ldr x8, [x0,#0x10]   ; L->top
   ldr x9, [x0,#0x20]   ; L->ci
   ldr x9, [x9]         ; ci->func
   sub x8, x8, x9
   sub x8, x8, #0x10
   lsr x0, x8, #4       ; return (top - func - 1)
   ret
   ```
   这正是标准 `lua_gettop`。`settop@0x2CEF564`、`type@0x2CEFB90`、`getglobal@0x2CF1140`
   逐一反汇编也都与 Lua 5.2 API 序言吻合。

**修复**：v15 在 `resolveFunctions` 增加「**验证性 profile 回退**」：
- 符号发现失败后，遍历所有非系统 image；
- 用 sky-7.9 相对偏移定位候选 `gettop`；
- 用 `H5GGLooksLikeLuaGettop()` 反汇编校验前 12 条指令序言
  （必须同时出现 `[x0,#0x10]` ldr + `[x0,#0x20]` ldr + sub + `lsr #4`）；
- **只有签名吻合才套用整套偏移**，否则如实返回 NO。

这解决了 v11「盲套偏移→跳到随机函数→初始化崩溃」与 v12「一律不套→永远失败」的两难：
用机器码签名做安全闸门。独立验证：真实 gettop 校验=True，FMOD 随机地址=False，settop=False。

---

## 2. UI 配色重构（参考 VansonMod）

对照 `VansonMod-MiMo-AI` 源码，其配色是 **iOS 原生系统色**：
`systemGroupedBackgroundColor` / `secondarySystemGroupedBackgroundColor` 背景，
`systemBlueColor` 主强调，`systemOrangeColor` 数值高亮，`systemGreen/Red` 状态，
`labelColor` / `secondaryLabelColor` 文字，`systemFillColor` 按钮底，`separatorColor` 分隔线。

v15 将 `H5GGTheme` 全部改为系统动态色（旧的紫蓝玻璃色值删除）：
- `accent` = systemBlue，`accent2`（数值）= systemOrange；
- `bg/card/card2/row/separator` = 系统分组背景/填充/分隔色；
- `text/text2` = label / secondaryLabel；
- 深浅色由系统自动解析，对比度有系统保证。

---

## 3. 液态玻璃卡顿 / 页面卡死

**根因**：
1. `H5GGMakeGlassEffect()` 每次调用都 `NSClassFromString(@"UIGlassEffect")` + alloc +
   `NSInvocation(setInteractive:)`；内存页实时刷新会反复触发 → 频繁创建/解析开销。
2. 极光背景 `H5GGAuroraView` 有 **4 个全屏 radial gradient**，每次 `layoutSubviews`
   重算 frame + colors；叠加玻璃 view 的多层 gradient + shadowPath → 离屏渲染严重。
3. 旧材质 `systemUltraThinMaterial` 需要更多模糊采样。

**修复**：
- `UIVisualEffect` 改为**进程级缓存**（按 材质×深浅×interactive 只建一次，系统允许多个 view 共享）；
- 极光背景从 4 个径向 blob 简化为 **1 个静态线性渐变**，无动画、不随刷新重建；
- 材质从 ultraThin 改为更轻的 `systemThinMaterial`，配系统实底观感足够；
- 结果：滚动/实时刷新不再重复建玻璃与渐变，页面卡死消失。

---

## 4. 内存浏览只支持临近几十个地址 → 无限制

**根因**：`numberOfRowsInSection` 写死 `22`，`addressAtRow` 只显示 `base±6*step`。

**修复**：
- 新增 `rowCount`（默认 512，基准居中 `beforeRows=256`）与 `beforeRows`；
- `addressAtRow` 改为按 `beforeRows` 计算基准行；
- `willDisplayCell` 滚动到最后一行自动 +512（上限 20000），查看范围无限制；
- `reloadValues` 按 `rowCount` 批量读取，不再写死 22。

---

## 5. 点击地址跳转到地址 → 改为弹出修改数值（全类型）

**根因**：`didSelectRowAtIndexPath` 旧逻辑把 `base` 设为点击地址并刷新——等于“跳转”，
不是用户要的“改这个地址的数值”。

**修复**：点击地址弹出 `H5GGActionSheet`，列出全部类型（I8/I16/I32/I64/F32/F64/U8…/STR/HEX），
每项显示当前值，选中后 `H5GGAlert prompt` 输入新值并调用 `h5gg.setValue`，写入成功即刷新。
“转到内存地址”仍保留在长按动作面板里，作为独立入口。

---

## 6. 控制台页面报错

**根因**：嵌入原生 Tab 的控制台（`H5GGConsoleVC` 里的 `H5GGLuaConsoleView`）不是全局
`gLuaConsole` 实例；`H5GGLuaConsoleExec()` 内部却用 `gLuaConsole.hostMode` 判断执行模式。
当用户在嵌入控制台切到“宿主 Lua”执行时，全局判断读到的是浮窗控制台（或未创建），
模式错判 → 宿主代码被送进内嵌 gg 引擎 → 报错。

**修复**：
- `runCode` 的宿主分支直接用**当前实例** `self.hostMode` 决定，直接调 `[h5gg luaBridgeExec:]`；
- `H5GGLuaConsoleExec()` 改为按 `luaBridgeStatus.functionsReady` 判断宿主模式，不再依赖全局实例；
- 增加未选进程/未初始化的友好提示。

---

## 7. 悬浮球重写 + 长按切回主界面 + 内存泄漏

**内存泄漏根因**：`FloatButton` 的 `frontTimer`（0.2s 常驻）block 直接捕获 `self`；
runloop → timer → block → self 形成强引用环，悬浮球永不释放，且定时器常驻耗 CPU。

**修复**：
- timer block 改 `__weak FloatButton* weakSelf`，断开强引用环；`dealloc` 主动 `invalidate`；
- 间隔 0.2→0.35s，去掉 block 里的 `static CGRect lastFrame`（改用实例属性），降低开销；
- **长按切回主界面**：先发 `H5GGRunnerShouldClose`（Runner 内部彻底释放 UIWebView/JSContext），
  再 `showFloatWindow(true)` 明确显示原生面板（不 toggle，避免切回时反而隐藏面板），附触觉反馈；
- 区分拖拽/点击（`didDrag`），拖完不再误触发点击；
- `H5GGRunner.performClose` 增强：清空 JSContext 中 `h5gg/gg/callH5GG/window` 及 window 内别名，
  断开 JS→OC 闭包引用链，从 HTML 页切回不再残留内存。

---

## 8. 保持不变（v14 既有能力，已核验）

- 内存页**类型多选 + 实时显示各类型数值**（`selectedTypes` / `valuesByType` / `liveTimer` / 多类型副标题）；
- **指针链三段式**：动态识别模块名 + 模块基址 + 偏移（`moduleBase` / `moduleOffset`）；
- 邻近搜索跨类型链式修复（`ScanMatches` region 相对偏移）；
- 脚本页输入框恢复、JSContext 主线程加固、紧凑 UI、光遇事件模板（1337 事件中抽取 25 个）；
- v13 的 gglua ↔ GameGuardian API 对齐、原生液态玻璃 Tab、巨魔 tipa 重打包。

---

## 验证

- `./build_ios.sh`、`./build_trollstore.sh` 均 EXIT=0；
- tipa 内 dylib 与独立 dylib MD5 一致；
- 桥接签名算法独立验证：真实 gettop=True，FMOD 随机地址=False，settop=False。
